/**
 * @file LoRaPingPong.ino
 * @author Bernd Giesecke (bernd@giesecke.tk)
 * @brief LoRa P2P PingPong example (Master/Slave) for the LR2021 transceiver
 * @version 0.1
 * @date 2026-11-08
 *
 * @copyright Copyright (c) 2026
 *
 * @details Two or more identical nodes talk to each other with the 16 byte messages "PING" and "PONG" (followed by a
 * counter pattern). Every node decides by itself if it is Master or Slave:
 *
 *  - After boot a node listens for RX_TIMEOUT_VALUE ms (state NO_STATE).
 *  - RX timeout in NO_STATE: the node becomes MASTER and sends a PING.
 *  - PING received in NO_STATE: the node becomes SLAVE and answers with a PONG.
 *  - PONG or unknown data received in NO_STATE: the node becomes MASTER and sends a PING.
 *  - MASTER: after a PONG it waits 15 seconds and sends the next PING. A PING from another Master
 *    makes it a SLAVE. Unknown data is ignored.
 *  - SLAVE: answers every PING with a PONG. A PONG makes it a MASTER. Unknown data is ignored.
 *  - RX timeout in MASTER or SLAVE state: back to NO_STATE and listen again.
 *
 * What is different to the sub-GHz example:
 *
 *  - The band is selected by the frequency alone. 1.5 GHz and above uses the 2.4 GHz path of the LR2021
 *    (HF receiver, HF power amplifier, 2.4 GHz antenna switch). PP_FREQUENCY is 2425 MHz here, inside the
 *    2400 - 2480 MHz range of the LoRaWAN WW2G4 region.
 *  - The bandwidth is 812.5 kHz (WISBLOCK_BW_812), the one the WW2G4 region uses. The wide bandwidths
 *    WISBLOCK_BW_203, _406, _812 and _1000 are for the LR2021 only.
 *  - The TX power range of the 2.4 GHz power amplifier is -19 to +12 dBm. PP_TX_POWER is 10 dBm, the
 *    WW2G4 EIRP limit. The library limits the value to the range of the PA that is used.
 *  - The RX boosted gain setting has no effect on the LR2021 and is not used.
 *  - The RAK13702 has to be fitted with a 2.4 GHz antenna.
 *
 * Build requirements:
 *
 *  - The LR2021 support is OFF by default. Enable it first, either by removing the // in front of
 *    `#define WISBLOCK_ENABLE_LR2021` in src/wb_lbm_config.h of this library, or in PlatformIO with
 *    `build_flags = -DWISBLOCK_ENABLE_LR2021`. Without it begin() prints a message and does nothing.
 *  - Only builds for nRF52840 targets (RAK3401).
 *
 * The LoRa events wake the loop() task with a FreeRTOS semaphore. The AT command interface and the library
 * background task are enabled, so the radio settings can be read with AT commands. AT+PFREQ and AT+P2P accept
 * 2400 - 2483 MHz on the LR2021, and the AT bandwidth index 12 is the 812.5 kHz bandwidth of this example, so
 * the same settings can be made with AT+PFREQ=2425000000 and AT+PBW=12 (the indexes 10 - 13 are the wide bandwidths).
 */
#define RAK3401

#include <Arduino.h>
#include <SPI.h>
#include <WisBlockLoRaWAN.h>
#include <WisBlockLoRaAT.h>
#include <wb_lbm_config.h>

#define WISBLOCK_ENABLE_LR2021

// Uncommented ==> Using subGHz LoRa
// Commented ==> Using 2.5 GHz LoRa
// #define SUBGHZ

// Forward declarations
static inline void taskEventSet(uint16_t bits);
static inline void taskEventClear(uint16_t mask);
void onTxDone(const WisBlockTxResult &result);
void onRxDone(const WisBlockRxResult &result);
void sendPingPong(bool sendPing);

// Event flag values
#define NO_EVENT 0b0000000000000000
#define TX_FIN 0b0000000000000001
#define N_TX_FIN 0b1111111111111110
#define RX_FIN 0b0000000000000100
#define N_RX_FIN 0b1111111111111011
#define RX_ERR 0b0000000000001000
#define N_RX_ERR 0b1111111111110111

/** Flag for the event type */
volatile uint16_t g_task_event_type = NO_EVENT;

// LoRa driver instance
WisBlockLoRaWAN lora;
WisBlockLoRaAT at_serial;

// Define LoRa parameters
#ifdef SUBGHZ
#define PP_FREQUENCY 918000000UL // SubGHz band, the frequency decides which RF path of the LR2021 is used
#define PP_SPREADING_FACTOR 7
#define PP_BANDWIDTH WISBLOCK_BW_125 // 812.5 kHz, LR2021 only
#define PP_CODING_RATE WISBLOCK_CR_4_5
#define PP_PREAMBLE_LENGTH 8
#define PP_TX_POWER 22 // dBm, range of the subGHz PA is 0 to +22
#define PP_IQ_INVERSION false
#define PP_SYNC_WORD 0x1424 // 0x1424 private (default), 0x3444 public (LoRaWAN)
#else
#define PP_FREQUENCY 2425000000UL // 2.4 GHz band, the frequency decides which RF path of the LR2021 is used
#define PP_SPREADING_FACTOR 7
#define PP_BANDWIDTH WISBLOCK_BW_812 // 812.5 kHz, LR2021 only
#define PP_CODING_RATE WISBLOCK_CR_4_5
#define PP_PREAMBLE_LENGTH 8
#define PP_TX_POWER 12 // dBm, range of the 2.4 GHz PA is -19 to +12
#define PP_IQ_INVERSION false
#define PP_SYNC_WORD 0x1424 // 0x1424 private (default), 0x3444 public (LoRaWAN)
#endif
#define RX_TIMEOUT_VALUE 30000

#define BUFFER_SIZE 16 // Define the payload size here

uint16_t BufferSize = BUFFER_SIZE;
volatile int8_t TxdBuffer[BUFFER_SIZE];
const uint8_t PingMsg[] = "PING";
const uint8_t PongMsg[] = "PONG";

#define NO_STATE 0
#define MASTER 1
#define SLAVE 2
volatile uint8_t current_state = NO_STATE;

/** Flag if OLED was found */
bool has_oled = false;

/** Buffer for OLED line */
char disp_txt[256];

/** Semaphore used by events to wake up loop task */
SemaphoreHandle_t g_task_sem = NULL;

// RX data
int16_t rx_rssi;
int8_t rx_snr;
uint8_t rx_from;
int16_t last_tx_rssi;

/**
 * @brief Arduino setup function
 *
 * Starts the serial port, starts the library with the RAK3401 + RAK13702 (LR2021) hardware configuration,
 * sets all LoRa P2P radio parameters for the 2.4 GHz band, registers the callbacks, starts the library
 * background task and the AT command interface, creates the wake-up semaphore and starts the first
 * receive window.
 */
void setup()
{
	pinMode(LED_BUILTIN, OUTPUT);
	digitalWrite(LED_BUILTIN, LOW);

	// Initialize Serial for debug output
	Serial.begin(115200);

	time_t serial_timeout = millis();
	// On nRF52840 the USB serial is not available immediately
	while (!Serial)
	{
		if ((millis() - serial_timeout) < 5000)
		{
			delay(100);
			digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
		}
		else
		{
			break;
		}
	}

	Serial.println("=====================================");
#ifdef SUBGHZ
	Serial.println("WisBlock PingPong test subGHz (LR2021)");
#else
	Serial.println("WisBlock PingPong test 2.4 GHz (LR2021)");
#endif
	Serial.println("=====================================");

	// Initialize the LoRa chip. The only board specific line: SPI and the radio GPIOs of the RAK3401 with
	// the RAK13702 (LR2021) module instead of the compile-time RAK4631 default.
	Serial.println("Starting lora_hardware_init");

	lora.begin(wisblockLoRaHwConfigRAK3401_RAK13702());
	lora.setWorkMode(WISBLOCK_MODE_LORA_P2P);
	lora.setP2PFrequency(PP_FREQUENCY);
	lora.setP2PSpreadingFactor(PP_SPREADING_FACTOR);
	lora.setP2PBandwidth(PP_BANDWIDTH);
	lora.setP2PCodingRate(PP_CODING_RATE);
	lora.setP2PPreambleLength(PP_PREAMBLE_LENGTH);
	lora.setP2PTxPower(PP_TX_POWER);
	lora.setP2PIqInversion(PP_IQ_INVERSION);
	lora.setP2PSyncWord(PP_SYNC_WORD);
	lora.setP2PCad(false);

	// Initialize the Radio callbacks
	lora.onP2PTxFinished(onTxDone);
	lora.onP2PRxFinished(onRxDone);

	// Start LoRa background task
	lora.enableBackgroundTask();

	// Start AT command handling
	at_serial.begin(lora, Serial);
	if (!at_serial.enableBackgroundRx())
	{
		Serial.println("[Setup] AT command USB RX hook failed");
	}

	// Create the task event semaphore
	g_task_sem = xSemaphoreCreateBinary();
	// Initialize semaphore
	xSemaphoreGive(g_task_sem);

	// Take the semaphore so the loop will go to sleep until an event happens
	xSemaphoreTake(g_task_sem, 10);

	// Start LoRa
	Serial.printf("Starting Radio.Rx on %lu Hz\n", (unsigned long)PP_FREQUENCY);
	lora.startP2PReceive(RX_TIMEOUT_VALUE);
}

/**
 * @brief Arduino loop function
 *
 * Sleeps on the semaphore until a LoRa event wakes it up. Handles the events TX finished (start
 * receiving), RX timeout and RX done (Master/Slave state machine, see file description).
 */
void loop()
{
	// Wait until semaphore is released (FreeRTOS)
	xSemaphoreTake(g_task_sem, portMAX_DELAY);

	// Handle event
	while (g_task_event_type != NO_EVENT)
	{
		if ((g_task_event_type & TX_FIN) == TX_FIN)
		{
			taskEventClear(N_TX_FIN);
			Serial.println("OnTxDone");
			lora.startP2PReceive(RX_TIMEOUT_VALUE);
		}
		if ((g_task_event_type & RX_ERR) == RX_ERR)
		{
			taskEventClear(N_RX_ERR);
			Serial.println("OnRxTimeout");

			digitalWrite(LED_BUILTIN, LOW);

			if (current_state == NO_STATE)
			{
				Serial.println("Switch NO_STATE ==> MASTER");
				current_state = MASTER;
				sendPingPong(true);
			}
			else
			{
				Serial.println("Reset status to NO_STATE");
				current_state = NO_STATE;
				lora.startP2PReceive(RX_TIMEOUT_VALUE);
			}
		}
		if ((g_task_event_type & RX_FIN) == RX_FIN)
		{
			taskEventClear(N_RX_FIN);
			Serial.println("OnRxDone");
			Serial.printf("RssiValue=%d dBm, SnrValue=%d\n", rx_rssi, rx_snr);

			digitalWrite(LED_BUILTIN, HIGH);

			if (current_state == NO_STATE)
			{
				if (rx_from == MASTER)
				{
					Serial.println("Switch NO_STATE ==> SLAVE");
					current_state = SLAVE;
					sendPingPong(false);
				}
				else
				{
					Serial.println("Switch NO_STATE ==> MASTER");
					current_state = MASTER;
					sendPingPong(true);
				}
			}
			else if (current_state == MASTER)
			{
				if (rx_from == SLAVE)
				{
					Serial.println("I am MASTER");
					current_state = MASTER;
					delay(15000);
					sendPingPong(true);
				}
				else if (rx_from == MASTER)
				{
					Serial.println("Switch MASTER ==> SLAVE");
					current_state = SLAVE;
					sendPingPong(false);
				}
				else
				{
					Serial.println("Unknown package, ignore");
					lora.startP2PReceive(RX_TIMEOUT_VALUE);
				}
			}
			else // SLAVE
			{
				if (rx_from == MASTER)
				{
					Serial.println("I am SLAVE");
					current_state = SLAVE;
					sendPingPong(false);
				}
				else if (rx_from == SLAVE)
				{
					Serial.println("Switch SLAVE ==> MASTER");
					current_state = MASTER;
					sendPingPong(true);
				}
				else
				{
					Serial.println("Unknown package, ignore and go to RX");
					lora.startP2PReceive(RX_TIMEOUT_VALUE);
				}
			}
		}
	}
}

/**
 * @brief Send a PING or a PONG
 *
 * Fills the transmit buffer with "PING" or "PONG" followed by a counter pattern and sends it.
 *
 * @param sendPing true: send a PING, false: send a PONG
 */
void sendPingPong(bool sendPing)
{
	last_tx_rssi = rx_rssi;
	if (sendPing)
	{
		Serial.println("Sending a PING");
		TxdBuffer[0] = 'P';
		TxdBuffer[1] = 'I';
		TxdBuffer[2] = 'N';
		TxdBuffer[3] = 'G';
		TxdBuffer[4] = (int8_t)last_tx_rssi >> 8;
		TxdBuffer[5] = (int8_t)last_tx_rssi;
		Serial.printf("PING - last_tx_rssi %d\n", last_tx_rssi);
	}
	else
	{
		Serial.println("Sending a PONG");
		TxdBuffer[0] = 'P';
		TxdBuffer[1] = 'O';
		TxdBuffer[2] = 'N';
		TxdBuffer[3] = 'G';
		TxdBuffer[4] = (int8_t)last_tx_rssi >> 8;
		TxdBuffer[5] = (int8_t)last_tx_rssi;
		Serial.printf("PONG - last_tx_rssi %d\n", last_tx_rssi);
	}

	// We fill the buffer with numbers for the payload
	for (int i = 6; i < BufferSize; i++)
	{
		TxdBuffer[i] = 0;
	}

	lora.sendP2P((uint8_t *)TxdBuffer, (uint8_t)BufferSize);
}

/**
 * @brief LoRa P2P TX finished callback
 *
 * Sets the TX_FIN event and wakes up the loop() task.
 *
 * @param result TX result, result.success is true if the packet was sent
 */
void onTxDone(const WisBlockTxResult &result)
{
	Serial.println("OnTxDone CB");
	taskEventSet(TX_FIN);
	// Wake up task to start the receive window
	xSemaphoreGive(g_task_sem);
}

/**
 * @brief LoRa P2P RX finished callback
 *
 * A packet with data: stores RSSI and SNR, checks if it is a PING or a PONG, sets the RX_FIN event
 * and wakes up the loop() task. An empty result is an RX timeout: sets the RX_ERR event instead.
 *
 * @param result RX result with payload, length, RSSI and SNR (length 0 on RX timeout)
 */
void onRxDone(const WisBlockRxResult &result)
{
	if (result.length > 0)
	{
		Serial.println("OnRxDone CB:");
		rx_rssi = result.rssi;
		rx_snr = result.snr;

		if (strncmp((const char *)result.data, (const char *)PingMsg, 4) == 0)
		{
			Serial.println("RX PING");
			rx_from = MASTER;
			last_tx_rssi = (result.data[4] << 8) + result.data[5];
			Serial.printf("RX - last_tx_rssi %d\n", last_tx_rssi);
		}
		else if (strncmp((const char *)result.data, (const char *)PongMsg, 4) == 0)
		{
			Serial.println("RX PONG");
			rx_from = SLAVE;
			last_tx_rssi = (result.data[4] << 8) + result.data[5];
			Serial.printf("RX - last_tx_rssi %d\n", last_tx_rssi);
		}
		else
		{
			Serial.println("RX unknown");
			rx_from = NO_STATE;
		}
		// Wake up task to answer the packet
		taskEventSet(RX_FIN);
		xSemaphoreGive(g_task_sem);
	}
	else // RX timeout
	{
		Serial.println("OnRxError CB");
		taskEventSet(RX_ERR);
		// Wake up task to handle the timeout
		xSemaphoreGive(g_task_sem);
	}
}

// Set and clear event flags
#define EVENT_LOCK() taskENTER_CRITICAL()
#define EVENT_UNLOCK() taskEXIT_CRITICAL()

/**
 * @brief Set event flags
 *
 * The update runs in a critical section, so no event is lost when two tasks set flags at the same time.
 *
 * @param bits Event flag bits to set, e.g. TX_FIN
 */
static inline void taskEventSet(uint16_t bits)
{
	EVENT_LOCK();
	g_task_event_type |= bits;
	EVENT_UNLOCK();
}

/**
 * @brief Clear event flags
 *
 * Counterpart of taskEventSet(), runs in a critical section as well.
 *
 * @param mask Inverted event mask, e.g. N_TX_FIN (all bits set except the one to clear)
 */
static inline void taskEventClear(uint16_t mask)
{
	EVENT_LOCK();
	g_task_event_type &= mask;
	EVENT_UNLOCK();
}


