/**
   @file RAK3112_ABP.ino
 * @author Bernd Giesecke (bernd@giesecke.tk)
 * @brief Example application for RAK3112 and RAK3312 for LoRaWAN ABP with WisBlockLoRaWAN library
 * @version 0.1
 * @date 2025-06-09
 *
 * @copyright Copyright (c) 2025
 *
 */
#include <Arduino.h>
#include <WisBlockLoRaWAN.h>
#include <WisBlockLoRaAT.h>
#include <TimeLib.h>

WisBlockLoRaWAN lora;
WisBlockLoRaAT at_serial;
// Arduino-Pico (RAK11300 / RAK11310): needs FreeRTOS SMP (Arduino IDE: Tools -> Operating System -> FreeRTOS SMP,
// PlatformIO: build_flags = -DPIO_FRAMEWORK_ARDUINO_ENABLE_FREERTOS) and a flash size with a file system.
#ifndef __FREERTOS
#error "Enable FreeRTOS SMP (Tools -> Operating System, or -DPIO_FRAMEWORK_ARDUINO_ENABLE_FREERTOS)"
#endif
#include <FreeRTOS.h>
#include <semphr.h>
#include <timers.h>
#include <task.h>
#define isInISR() portCHECK_IF_IN_ISR()
// The Arduino-Pico variant of the RAK11300 does not define the LEDs. WisBlock LED1/LED2 are GPIO23/GPIO24
// on the RAK11310, check the pins of your base board.
#ifndef _VARIANT_RAK11300_
#define _VARIANT_RAK11300_
#define WB_IO1 6
#define WB_IO2 22
#define WB_IO3 7
#define WB_IO4 28
#define WB_IO5 9
#define WB_IO6 8
#define WB_A0 26
#define WB_A1 27

// LEDs
#define PIN_LED1 (23)
#define PIN_LED2 (24)

#define LED_BUILTIN PIN_LED1
#define LED_CONN PIN_LED2

#define LED_GREEN PIN_LED1
#define LED_BLUE PIN_LED2
#endif

/** Buffer for receive downlinks */
WisBlockRxResult rx_buffered;
/** Time received from LNS */
time_t last_unixTime;
/** LinkCheck results */
WisBlockLinkCheckResult last_linkCheck;
/** LinkCheck success flag */
bool last_LinkCheckSuccess = false;

/** Send buffer */
uint8_t g_solution_data[255];

/** Counter for packages */
uint32_t package_cnt = 0;

// Replace with your device's real ABP credentials.
/** ABP DevEUI */
uint8_t nodeDevEUI[8] = { 0xac, 0x1f, 0x09, 0xff, 0xfe, 0x06, 0x40, 0x80 };  // ac1f09fffe064080
/** ABP Network Session Key */
uint8_t nodeJoinEUI[8] = { 0x70, 0xb3, 0xd5, 0x7e, 0xd0, 0x02, 0x01, 0xe1 };  // 70b3d57ed00201e1
/** ABP Application Session Key */
uint8_t nodeAppKey[16] = { 0x2b, 0x84, 0xe0, 0xb0, 0x9b, 0x68, 0xe5, 0xcb, 0x42, 0x17, 0x6f, 0xe7, 0x53, 0xdc, 0xee, 0x79 };  // 2b84e0b09b68e5cb42176fe753dcee79

/** Flag for the event type */
volatile uint16_t g_task_event_type = 0;
/** Semaphore used by events to wake up loop task */
SemaphoreHandle_t g_task_sem = NULL;

// Define alternate pdMS_TO_TICKS that casts uint64_t for long intervals due to limitation in nrf52840 BSP
#define mypdMS_TO_TICKS(xTimeInMs) ((TickType_t)(((uint64_t)(xTimeInMs)*configTICK_RATE_HZ) / 1000))

/** Timer to wakeup task frequently and send message */
TimerHandle_t g_task_wakeup_timer;

/**
 * The event flags are set from several tasks (LBM task, USB event task,
 * timers) and cleared from loop(), possibly on different cores. A plain
 * "flags |= x" / "flags &= ~x" is a read-modify-write that can lose an event
 * when two of them overlap, so all updates go through these helpers.
 */
#define EVENT_LOCK() taskENTER_CRITICAL()
#define EVENT_UNLOCK() taskEXIT_CRITICAL()

/** Wake up events */
#define NO_EVENT 0
#define STATUS 0b0000000000000001
#define N_STATUS 0b1111111111111110
#define LINK_CHECK 0b0000000000000010
#define N_LINK_CHECK 0b1111111111111101
#define LORA_JOIN_FAIL 0b0000000000000100
#define N_LORA_JOIN_FAIL 0b1111111111111011
#define LORA_DATA 0b0000000000001000
#define N_LORA_DATA 0b1111111111110111
#define LORA_TX_FIN 0b0000000000010000
#define N_LORA_TX_FIN 0b1111111111101111
#define LORA_JOIN_FIN 0b0000000000100000
#define N_LORA_JOIN_FIN 0b1111111111011111
#define LORA_TIME 0b0000000001000000
#define N_LORA_TIME 0b1111111110111111

/** Function forward declarations */
static inline void taskEventSet(uint16_t bits);
static inline void taskEventClear(uint16_t mask);
void periodic_wakeup(TimerHandle_t unused);
void onJoined(void);
void onJoinFailed(void);
void onTxDone(const WisBlockTxResult &result);
void onRxDone(const WisBlockRxResult &result);
void onTimeAnswer(bool success, const WisBlockTimeAnswer &t);
void onLinkCheck(bool success, const WisBlockLinkCheckResult &r);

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
  digitalWrite(LED_BLUE, LOW);
  Serial.begin(115200);

  time_t serial_timeout = millis();
  // Wait for USB to be ready
  while (!Serial) {
    if ((millis() - serial_timeout) < 5000) {
      delay(100);
      digitalWrite(LED_GREEN, !digitalRead(LED_GREEN));
      digitalWrite(LED_BLUE, !digitalRead(LED_BLUE));
    } else {
      break;
    }
  }
  digitalWrite(LED_GREEN, HIGH);
  digitalWrite(LED_BLUE, LOW);

  Serial.println("==========================================================");
  Serial.println("WisBlock Basics Modem LoRaWAN ABP example");
  Serial.println("==========================================================");

  // Prepare seamphore to wake up loop for frequent sending
  g_task_sem = xSemaphoreCreateBinary();
  // Initialize semaphore
  xSemaphoreGive(g_task_sem);
  // Take the semaphore so the loop will go to sleep until an event happens
  xSemaphoreTake(g_task_sem, 10);

  Serial.println("[Setup] lora.begin");
  lora.begin();

  if (lora.getWorkMode() != WISBLOCK_MODE_LORAWAN) {
    Serial.println("[LoRaWAN] Switch to LoRaWAN mode");
    lora.setWorkMode(WISBLOCK_MODE_LORAWAN);
  }

  Serial.println("[LoRaWAN] setup");
  lora.setWorkMode(WISBLOCK_MODE_LORAWAN);
  lora.setJoinMode(WISBLOCK_JOIN_OTAA);
  lora.setOTAAKeys(nodeDevEUI, nodeJoinEUI, nodeAppKey);
  lora.setRegion(WISBLOCK_RUI3_BAND_AS923_3);
  lora.setTxPower(0);

  Serial.println("[Setup] set callbacks");
  lora.onJoinSuccess(onJoined);
  lora.onJoinFailed(onJoinFailed);
  lora.onLoRaWANTxFinished(onTxDone);
  lora.onLoRaWANRxFinished(onRxDone);
  lora.onTimeRequestAnswer(onTimeAnswer);
  lora.onLinkCheckAnswer(onLinkCheck);

  // Enable background event handling
  if (lora.enableBackgroundTask()) {
    Serial.println("[Setup] Background task active");
  } else {
    Serial.println("[Setup] FreeRTOS unavailable");
  }

  // Start AT command interface. The AT commands run in the background task of the library
  at_serial.begin(lora, Serial);
  if (!at_serial.enableBackgroundRx()) {
    Serial.println("[Setup] AT command USB RX hook failed");
  }

  // Initialize the timer for frequent sending
  g_task_wakeup_timer = xTimerCreate(NULL, mypdMS_TO_TICKS(60000), true, NULL, periodic_wakeup);

  // Join LoRaWAN network
  lora.join();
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

    // Handle Netowrk Join success
    if ((g_task_event_type & LORA_JOIN_FIN) == LORA_JOIN_FIN) {
      taskEventClear(N_LORA_JOIN_FIN);
      Serial.println("LoRaWAN network join success");

      // Start the timer for frequent sending, set to 60 seconds interval
      xTimerStart(g_task_wakeup_timer, 0);

      // Request to send first packet
      taskEventSet(STATUS);
    }

    // Handle wakeup for frequent packet sending
    if ((g_task_event_type & STATUS) == STATUS) {
      taskEventClear(N_STATUS);
      if (lora.isJoined()) {
        Serial.println("[LOOP] Send");
        // Fake sensor data in Cayenne LPP format
        uint32_t buff_size = 0;
        // 0267008003670128017401a4
        g_solution_data[buff_size++] = 0x02;
        g_solution_data[buff_size++] = 0x67;
        g_solution_data[buff_size++] = 0x00;
        g_solution_data[buff_size++] = 0x80;
        g_solution_data[buff_size++] = 0x03;
        g_solution_data[buff_size++] = 0x67;
        g_solution_data[buff_size++] = 0x01;
        g_solution_data[buff_size++] = 0x28;
        g_solution_data[buff_size++] = 0x01;
        g_solution_data[buff_size++] = 0x74;
        g_solution_data[buff_size++] = 0x01;
        g_solution_data[buff_size++] = 0xa4;

        // Request a link check and network time every 10th package
        if ((package_cnt % 10) == 0) {
          lora.requestLinkCheck();
          lora.requestDeviceTime();
        }
        if (!lora.sendLoRaWAN(1, g_solution_data, buff_size)) {
          Serial.println("[LOOP] Start sending failed");
        }
        package_cnt++;
      }
    }

    // RX event
    if ((g_task_event_type & LORA_DATA) == LORA_DATA) {
      taskEventClear(N_LORA_DATA);
      Serial.printf("[LOOP] RX %u bytes on port %u, RSSI %d SNR %d\n", rx_buffered.length, rx_buffered.port, rx_buffered.rssi, rx_buffered.snr);
      Serial.print("[LOOP] RX: ");
      if (rx_buffered.length > 0) {
        for (int idx = 0; idx < rx_buffered.length; idx++) {
          Serial.printf("0x%X ", rx_buffered.data[idx]);
        }
        Serial.println("");
      }
    }

    // Server time received
    if ((g_task_event_type & LORA_TIME) == LORA_TIME) {
      taskEventClear(N_LORA_TIME);
      setTime(last_unixTime + (8 * 60 * 60));  // Philippine time
      char buf[40];
      sprintf(buf, "%02d/%02d/%4d %02d:%02d:%02d", day(), month(), year(), hour(), minute(), second());
      Serial.print("[LOOP] Local time in Philippines: ");
      Serial.println(buf);
      Serial.flush();
    }

    // LinkCheck results received
    if ((g_task_event_type & LINK_CHECK) == LINK_CHECK) {
      taskEventClear(N_LINK_CHECK);
      if (last_LinkCheckSuccess) {
        Serial.printf("Link check: margin %u dB, %u gateways\r\n", last_linkCheck.demodMargin, last_linkCheck.gatewayCount);
      } else {
        Serial.println("LinkCheck failed, no answer from LNS");
      }
    }
  }
}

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
 * @brief Callback after LoRaWAN join succeeded.
 *
 * Wakes loop with event LORA_JOIN_FIN
 *
 */
void onJoined(void) {
  if (g_task_sem != NULL) {
    taskEventSet(LORA_JOIN_FIN);
    // Wake up task
    xSemaphoreGive(g_task_sem);
  }
}

/**
 * @brief Callback after LoRaWAN join failed.
 *
 * Called after each join fail.
 * Wakes up loop with event LORA_JOIN_FAIL if all retries are used up.
 *
 */
void onJoinFailed(void) {
  if (lora.joinState() == WISBLOCK_JOIN_GAVE_UP) {
    if (g_task_sem != NULL) {
      taskEventSet(LORA_JOIN_FAIL);
      // Wake up task
      xSemaphoreGive(g_task_sem);
    }
  }
}

/**
 * @brief Callback after LoRaWAN transmission has finished
 *
 * Wakes up loop with event LORA_TX_FIN
 *
 * @param result WisBlockTxResult structure with result details
 */
void onTxDone(const WisBlockTxResult &result) {
  if (g_task_sem != NULL) {
    taskEventSet(LORA_TX_FIN);
    // Wake up task
    xSemaphoreGive(g_task_sem);
  }
}

/**
 * @brief Callback after downlink packet was received
 *
 * Wakes up loop with event LORA_DATA
 * WisBlockRxResult content is backed up into structure rx_buffered
 *
 * @param result WisBlockRxResult structure with received data and details
 */
void onRxDone(const WisBlockRxResult &result) {
  if (result.length > 0) {
    if (g_task_sem != NULL) {
      rx_buffered.port = result.port;
      rx_buffered.length = result.length;
      rx_buffered.rssi = result.rssi;
      rx_buffered.snr = result.snr;

      memcpy(rx_buffered.data, result.data, result.length);
      // or
      for (int idx = 0; idx < result.length; idx++) {
        rx_buffered.data[idx] = result.data[idx];
      }
      rx_buffered.fpending = result.fpending;
      rx_buffered.isMulticast = result.isMulticast;
      rx_buffered.multicastGroupId = result.multicastGroupId;

      taskEventSet(LORA_DATA);
      // Wake up task to check received data
      xSemaphoreGive(g_task_sem);
    }
  }
}

/**
 * @brief Callback for Server Time Request result
 *
 * Wakes up loop with event LORA_TIME with UTC UNIX time in unixTime, only if time request was successful
 *
 * @param success true if LNS responded to the request
 * @param t WisBlockTimeAnswer structure with the results if success is true
 */
void onTimeAnswer(bool success, const WisBlockTimeAnswer &t) {
  if (success) {
    last_unixTime = t.gpsEpochSeconds;
    // Make it PH time
    last_unixTime = last_unixTime + 315964800 - 18;  // Convert GPS Epoch Seconds to UTC
    if (g_task_sem != NULL) {
      taskEventSet(LORA_TIME);
      // Wake up task to handle time request response
      xSemaphoreGive(g_task_sem);
    }
  }
}

/**
 * @brief Callback for Linkcheck request
 *
 * Wakes up loop with event LINK_CHECK, results are in last_linkCheck structure and last_LinkCheckSuccess
 *
 * @param success true if LNS responded to the request
 * @param r WisBlockLinkCheckResult structure with the results if success is true
 */
void onLinkCheck(bool success, const WisBlockLinkCheckResult &r) {
  last_linkCheck.demodMargin = r.demodMargin;
  last_linkCheck.gatewayCount = r.gatewayCount;
  last_LinkCheckSuccess = success;
  if (g_task_sem != NULL) {
    taskEventSet(LINK_CHECK);
    // Wake up task to handle link check request
    xSemaphoreGive(g_task_sem);
  }
}
