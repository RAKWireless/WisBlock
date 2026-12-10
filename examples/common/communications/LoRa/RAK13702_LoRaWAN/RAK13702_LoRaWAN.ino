/**
 * @file RAK13702_LoRaWAN.ino
 * @author Bernd Giesecke (bernd@giesecke.tk)
 * @brief WisBlock application template for LoRaWAN using BasicModem WisBlockLoRaWAN library
 * @version 0.1
 * @date 2026-10-12
 *
 * @copyright Copyright (c) 2026
 *
 */
#include <SPI.h>
#include <WisBlockLoRaWAN.h>
#include <WisBlockLoRaAT.h>

WisBlockLoRaWAN lora;
WisBlockLoRaAT at_serial;

// RX buffer
WisBlockRxResult rx_buffered;

uint32_t UPLINK_INTERVAL_MS = 60000;  // 240000;

/** Flag for the event type */
volatile uint16_t g_task_event_type = 0;

// Forward declarations
static inline void taskEventSet(uint16_t bits);
static inline void taskEventClear(uint16_t mask);
void periodic_wakeup(TimerHandle_t unused);
void onJoined();
void onJoinFailed();
void onTxDone(const WisBlockTxResult &result);
void onRxDone(const WisBlockRxResult &result);

/** Uplink buffer in Cayenne LPP format */
uint8_t uplink_data[255];
/** Counter for packages */
uint32_t package_cnt = 0;

// Define alternate pdMS_TO_TICKS that casts uint64_t for long intervals due to limitation in nrf52840 BSP
#define mypdMS_TO_TICKS(xTimeInMs) ((TickType_t)(((uint64_t)(xTimeInMs)*configTICK_RATE_HZ) / 1000))

/** Wake up events, more events can be defined in app.h */
#define NO_EVENT 0
#define STATUS 0b0000000000000001
#define N_STATUS 0b1111111111111110
#define LORA_DATA 0b0000000000001000
#define N_LORA_DATA 0b1111111111110111
#define LORA_TX_FIN 0b0000000000010000
#define N_LORA_TX_FIN 0b1111111111101111
#define LORA_JOIN_FIN 0b0000000001000000
#define N_LORA_JOIN_FIN 0b1111111110111111

// Prepare timer and seamphore to wake up loop for frequent sending
/** Semaphore used by events to wake up loop task */
SemaphoreHandle_t g_task_sem = NULL;

/** Timer to wakeup task frequently and send message */
TimerHandle_t g_task_wakeup_timer;

/**
 * @brief Arduino setup function
 *
 * Starts the serial port and the library (RAK3401 hardware configuration if defined), registers
 * the LoRaWAN callbacks, starts the background task and auto join, saves the configuration, starts
 * the AT command interface with the custom AT commands, loads the uplink interval and creates the
 * wake-up semaphore and timer.
 */
void setup() {
	pinMode(LED_BLUE, OUTPUT);
	pinMode(LED_GREEN, OUTPUT);
	digitalWrite(LED_GREEN, HIGH);
	digitalWrite(LED_BLUE, HIGH);
	Serial.begin(115200);

	time_t serial_timeout = millis();
	// On nRF52840 the USB serial is not available immediately
	while (!Serial) {
		if ((millis() - serial_timeout) < 5000) {
			delay(100);
			digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
		} else {
			break;
		}
	}

	// Prepare seamphore to wake up loop for frequent sending
	// Create the task event semaphore
	g_task_sem = xSemaphoreCreateBinary();
	// Initialize semaphore
	xSemaphoreGive(g_task_sem);
	// Take the semaphore so the loop will go to sleep until an event happens
	xSemaphoreTake(g_task_sem, 10);

	// Start LoRaWAN engine
	lora.begin(wisblockLoRaHwConfigRAK3401_RAK13702());

	Serial.println("[Setup] set callbacks");

	lora.onJoinSuccess(onJoined);
	lora.onJoinFailed(onJoinFailed);
	lora.onLoRaWANTxFinished(onTxDone);
	lora.onLoRaWANRxFinished(onRxDone);

	if (lora.enableBackgroundTask()) {
		Serial.println("[Setup] Background task active");
	} else {
		Serial.println("[Setup] FreeRTOS unavailable");
	}

	// Start AT command interface. The AT commands run in the background task of the library (needs
	// lora.enableBackgroundTask()), loop() is not involved. Lines that are not AT commands are passed
	// to onUnhandledLine(), set before enableBackgroundRx().
	at_serial.begin(lora, Serial);
	if (!at_serial.enableBackgroundRx()) {
		Serial.println("[Setup] AT command USB RX hook failed");
	}

	// Initialize the timer for frequent sending
	g_task_wakeup_timer = xTimerCreate(NULL, mypdMS_TO_TICKS(UPLINK_INTERVAL_MS), true, NULL, periodic_wakeup);
}

/**
 * @brief Arduino loop function
 *
 * Sleeps on the semaphore until an event wakes it up. Handles: join finished (ADR, data rate, start
 * uplink timer, optional multicast), STATUS (send Cayenne LPP uplink), LORA_DATA (print received
 * downlink, optionally pull pending downlinks), LORA_TIME (set and print local time), USB_DATA (print a line that is no AT command).
 */
void loop() {
	// Switch off green LED to show we go to sleep
	digitalWrite(LED_GREEN, LOW);
	delay(10);

	// Wait until semaphore is released (FreeRTOS)
	xSemaphoreTake(g_task_sem, portMAX_DELAY);

	while (g_task_event_type != NO_EVENT) {
		// Switch on green LED to show we are awake
		digitalWrite(LED_GREEN, HIGH);

		// Serial.printf("[Loop] Wakeup Cause %s\n", std::bitset<16>(g_task_event_type).to_string().c_str());

		if ((g_task_event_type & LORA_JOIN_FIN) == LORA_JOIN_FIN) {
			taskEventClear(N_LORA_JOIN_FIN);

			// Start the timer for frequent sending
			if (UPLINK_INTERVAL_MS != 0) {
				if (isInISR()) {
					BaseType_t xHigherPriorityTaskWoken = pdFALSE;
					xTimerStartFromISR(g_task_wakeup_timer, &xHigherPriorityTaskWoken);
					portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
				} else {
					xTimerStart(g_task_wakeup_timer, 0);
				}
			}
			// Request to send first packet
			taskEventSet(STATUS);
		}
		if ((g_task_event_type & STATUS) == STATUS) {
			taskEventClear(N_STATUS);
			if (lora.isJoined()) {
				Serial.println("[LOOP] Send");

				// Prepare some data
				uplink_data[0] = (uint8_t)(package_cnt >> 24);
				uplink_data[1] = (uint8_t)(package_cnt >> 16);
				uplink_data[2] = (uint8_t)(package_cnt >> 8);
				uplink_data[3] = (uint8_t)(package_cnt);

				if (!lora.sendLoRaWAN(1, uplink_data, 4)) {
					Serial.println("[LOOP] Start sending failed");
				}
				package_cnt++;
			}
		}
		// RX event
		if ((g_task_event_type & LORA_DATA) == LORA_DATA) {
			taskEventClear(N_LORA_DATA);
			// Serial.printf("[LOOP] RX %u bytes on port %u, RSSI %d SNR %d\n",
			// 			  rx_buffered.length, rx_buffered.port, rx_buffered.rssi, rx_buffered.snr);
			Serial.print("[LOOP] RX: ");
			if (rx_buffered.length > 0) {
				for (int idx = 0; idx < rx_buffered.length; idx++) {
					Serial.printf("0x%X ", rx_buffered.data[idx]);
				}
				Serial.println("");
			}
		}
	}
}

/**
 * The event flags are set from several tasks (LBM task, USB event task,
 * timers) and cleared from loop(), possibly on different cores. A plain
 * "flags |= x" / "flags &= ~x" is a read-modify-write that can lose an event
 * when two of them overlap, so all updates go through these helpers.
 */
#define EVENT_LOCK() taskENTER_CRITICAL()
#define EVENT_UNLOCK() taskEXIT_CRITICAL()

/**
 * @brief Set event flags
 *
 * The event flags are set from several tasks (LBM task, USB event task, timers) and cleared from
 * loop(), possibly on different cores. A plain `flags |= x` is a read-modify-write that can lose an
 * event when two of them overlap, so all updates run in a critical section.
 *
 * @param bits Event flag bits to set, e.g. STATUS
 */
static inline void taskEventSet(uint16_t bits) {
	EVENT_LOCK();
	g_task_event_type |= bits;
	EVENT_UNLOCK();
}

/**
 * @brief Clear event flags
 *
 * Counterpart of taskEventSet(), runs in a critical section as well.
 *
 * @param mask Inverted event mask, e.g. N_USB_DATA (all bits set except the one to clear)
 */
static inline void taskEventClear(uint16_t mask) {
	EVENT_LOCK();
	g_task_event_type &= mask;
	EVENT_UNLOCK();
}

/**
 * @brief Timer event that wakes up the loop task frequently
 *
 * @param unused
 */
void periodic_wakeup(TimerHandle_t unused) {
	if (g_task_sem != NULL) {
		// Switch on LED to show we are awake
		digitalWrite(LED_GREEN, HIGH);
		taskEventSet(STATUS);
		// Wake up task to send initial packet
		xSemaphoreGive(g_task_sem);
	}
}

/**
 * @brief LoRaWAN join success callback
 *
 * Switches the blue LED off, sets the LORA_JOIN_FIN event and wakes up the loop() task, which then
 * configures ADR, data rate and the uplink timer.
 */
void onJoined() {
	Serial.println("[LoRaWAN] Join succeeded");
	digitalWrite(LED_BLUE, LOW);
	taskEventSet(LORA_JOIN_FIN);
	if (g_task_sem != NULL) {
		// Wake up task to send initial packet
		xSemaphoreGive(g_task_sem);
	}
	Serial.flush();
}

/**
 * @brief LoRaWAN join failed callback
 *
 * The library retries the join by itself, so no new join is started here. Only a final give-up
 * (configured maximum number of attempts reached) is reported.
 */
void onJoinFailed() {
	if (lora.joinState() == WISBLOCK_JOIN_GAVE_UP) {
		Serial.println("[LoRaWAN] Join failed - reached AT+JOIN's configured max attempts, giving up");
	} else {
		Serial.println("[LoRaWAN] Join attempt failed, retrying automatically...");
	}
	Serial.flush();
}

/**
 * @brief LoRaWAN TX finished callback
 *
 * Prints the result and the airtime of the uplink.
 *
 * @param result TX result with success flag and airtime in ms
 */
void onTxDone(const WisBlockTxResult &result) {
	Serial.printf("[LoRaWAN] TX %s, airtime %lu ms\n", result.success ? "OK" : "FAILED", result.airtimeMs);
	Serial.flush();
}

/**
 * @brief LoRaWAN downlink received callback
 *
 * Prints the downlink (unicast or multicast). A downlink with data is copied into rx_buffered, the
 * LORA_DATA event is set and the loop() task is woken up to process it.
 *
 * @param result RX result with payload, length, port, RSSI, SNR, frame pending flag and multicast information
 */
void onRxDone(const WisBlockRxResult &result) {
	if (result.length > 0) {
		taskEventSet(LORA_DATA);
		if (g_task_sem != NULL) {
			rx_buffered.port = result.port;
			rx_buffered.length = result.length;
			rx_buffered.rssi = result.rssi;
			rx_buffered.snr = result.snr;
			for (int idx = 0; idx < result.length; idx++) {
				rx_buffered.data[idx] = result.data[idx];
			}
			rx_buffered.fpending = result.fpending;
			rx_buffered.isMulticast = result.isMulticast;
			rx_buffered.multicastGroupId = result.multicastGroupId;
			// Wake up task to check received data
			xSemaphoreGive(g_task_sem);
		}
	}
	Serial.flush();
}
