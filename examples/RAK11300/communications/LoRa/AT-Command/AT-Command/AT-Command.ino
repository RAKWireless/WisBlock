#include "main.h"

/** Task that runs loop() */
TaskHandle_t loop_thread = NULL;

/**
 * @brief Wake up loop() with signals, once it runs
 * 
 * @param signals SIGNAL_... bits to set
 */
void notify_loop(uint32_t signals)
{
	if (loop_thread != NULL)
	{
		xTaskNotify(loop_thread, signals, eSetBits);
	}
}

/** Timer for periodic sending */
TimerEvent_t app_timer;

/**
 * @brief Timer callback to request new packet sending
 * 
 */
void trigger_sending(void)
{
	notify_loop(SIGNAL_SEND);
}

/**
 * @brief Arduino setup
 * 
 */
void setup(void)
{
	delay(500);
	Serial.begin(115200);
	time_t timeout = millis();
	while (!Serial)
	{
		if ((millis() - timeout) < 5000)
		{
			delay(100);
		}
		else
		{
			break;
		}
	}

	// Get default credentials
	init_flash();

#if defined(_VARIANT_RAK4630_) || defined(_VARIANT_RAK11200_) || defined(_VARIANT_RAK11300_)
	Serial1.begin(115200);
#else
	Serial1.begin(115200, SERIAL_8N1, RX, TX); // Serial1.begin(9600, SERIAL_8N1, RX, TX);
#endif
	// Initialize the battery readings
	init_batt();
	
	DualSerial("============================\n");
	DualSerial("RAK11300 AT Command Firmware\n");
	DualSerial("SW Version %d.%d.%d\n", g_sw_ver_1, g_sw_ver_2, g_sw_ver_3);
	DualSerial("LoRa(R) is a registered trademark or service mark of Semtech Corporation or its affiliates.LoRaWAN(R) is a licensed mark.\n");
	DualSerial("============================\n");
	log_settings();
	DualSerial("============================\n");

	init_serial_task();

	if (g_lorawan_settings.auto_join)
	{
		init_lora();
	}
}

void loop()
{
	loop_thread = xTaskGetCurrentTaskHandle();

	// This code part is power saving and sleeps as long as possible
	uint32_t signals = 0;
	BaseType_t notified = xTaskNotifyWait(0, 0xFFFFFFFF, &signals, portMAX_DELAY);

	digitalWrite(LED_BUILTIN, HIGH);
	if (notified == pdTRUE)
	{
		// Serial.printf("Signal %02X", signals);
		if ((signals & SIGNAL_JOIN) == SIGNAL_JOIN)
		{
			APP_LOG("APP", "Start Join");
			init_lora();
			digitalWrite(LED_BLUE, HIGH);
		}
		if ((signals & SIGNAL_JOIN_SUCCESS) == SIGNAL_JOIN_SUCCESS)
		{
			DualSerial("AT+JOIN=SUCCESS\n");
			digitalWrite(LED_BLUE, LOW);
		}
		if ((signals & SIGNAL_JOIN_FAIL) == SIGNAL_JOIN_FAIL)
		{
			DualSerial("AT+JOIN=FAIL\n");
			digitalWrite(LED_BLUE, LOW);
		}
		if ((signals & SIGNAL_UNCONF_TX) == SIGNAL_UNCONF_TX)
		{
			DualSerial("AT+SEND=SUCCESS\n");
			digitalWrite(LED_BLUE, LOW);
		}
		if ((signals & SIGNAL_CONF_TX_ACK) == SIGNAL_CONF_TX_ACK)
		{
			DualSerial("AT+SEND=SUCCESS\n");
			digitalWrite(LED_BLUE, LOW);
		}
		if ((signals & SIGNAL_CONF_TX_NAK) == SIGNAL_CONF_TX_NAK)
		{
			DualSerial("AT+SEND=FAIL\n");
			digitalWrite(LED_BLUE, LOW);
		}
		if ((signals & SIGNAL_RX) == SIGNAL_RX)
		{
			APP_LOG("APP", "RX finished %d bytes, RSSI %d, SNR %d\n", g_rx_data_len, g_last_rssi, g_last_snr);
			DualSerial("RX:%d:%d:%d:%d:", g_last_fport, g_rx_data_len, g_last_rssi, g_last_snr);
			for (int idx = 0; idx < g_rx_data_len; idx++)
			{
				DualSerial("%02X", g_rx_lora_data[idx]);
			}
			DualSerial("\nOK\n");
			digitalWrite(LED_BLUE, LOW);
		}
		if ((signals & SIGNAL_SEND) == SIGNAL_SEND)
		{
			digitalWrite(LED_BLUE, HIGH);

			uint8_t m_lora_app_data[4] = {0};

			lmh_error_status result = send_lora_packet(m_lora_app_data, 4);
			switch (result)
			{
			case LMH_SUCCESS:
				APP_LOG("APP", "Packet queued successful");
				break;
			case LMH_BUSY:
				APP_LOG("APP", "LoRa transceiver is busy, retry in next cycle!");
				break;
			case LMH_ERROR:
				APP_LOG("APP", "Packet error, too big to send with current DR");
				lmh_datarate_set(DR_5, false);
				APP_LOG("APP", "Trigger resending the packet with DR 5");
				notify_loop(SIGNAL_SEND);
				break;
			}
		}
		digitalWrite(LED_BUILTIN, LOW);
	}
	yield();
}