/**
 * @file custom_at.cpp
 * @brief Implementation of the custom AT commands ATC+SENDINT and ATC+STATUS
 *
 * @details Implements the API declared in custom_at.h: the settings struct persisted in flash,
 * the ATC+SENDINT handler (also restarts the periodic wake-up timer of LowPowerLoRaWAN.ino) and the
 * ATC+STATUS handler (prints all relevant device settings).
 *
 * @version 0.1
 * @date 2026-09-22
 *
 * @copyright Copyright (c) 2026
 */
#include <Arduino.h>
#include "main.h"

extern WisBlockLoRaWAN lora;

namespace
{
	// Bump this whenever CustomAtSettings gains or changes a field -
	// loadCustomAtSettings() below rejects (falls back to defaults for) any
	// saved blob whose own `version` doesn't match this.
	const uint16_t CUSTOM_AT_SETTINGS_VERSION = 1; // must match CustomAtSettings::version's default in custom_at.h
	const char *CUSTOM_AT_FLASH_KEY = "wb_custom";

	CustomAtSettings g_customSettings;

	/**
	 * @brief Save the custom settings to flash
	 *
	 * Writes g_customSettings to the flash key "wb_custom".
	 *
	 * @return true if the flash write succeeded
	 */
	bool saveCustomAtSettings()
	{
		g_customSettings.version = CUSTOM_AT_SETTINGS_VERSION; // keep in sync in case the two ever drift
		return WisBlockLoRaFlash::write(CUSTOM_AT_FLASH_KEY,
										(const uint8_t *)&g_customSettings,
										sizeof(g_customSettings));
	}

	/**
	 * @brief Load the custom settings from flash
	 *
	 * Reads the flash key "wb_custom". The data is only used if it has the size and the version of the
	 * compiled-in struct, otherwise the defaults stay active.
	 */
	void loadCustomAtSettings()
	{
		CustomAtSettings loaded;
		if (WisBlockLoRaFlash::read(CUSTOM_AT_FLASH_KEY, (uint8_t *)&loaded, sizeof(loaded)) &&
			loaded.version == CUSTOM_AT_SETTINGS_VERSION)
		{
			g_customSettings = loaded;
		}
		// else: nothing saved yet (fresh board), the saved blob is a
		// different size than sizeof(CustomAtSettings) (WisBlockLoRaFlash::
		// read() already returns false for that on its own), or it's the
		// right size but an older/different `version` - e.g. a field got
		// added or repurposed since that blob was saved. Any of those
		// cases just keeps the compiled-in defaults from CustomAtSettings's
		// own member initializers (version = 2, sendIntervalS = 0) rather
		// than risk misreading a differently-laid-out struct - see
		// custom_at.h's EXTENDING THIS STRUCT note.
	}

	/**
	 * @brief Handler for ATC+SENDINT
	 *
	 * ATC+SENDINT=? prints the send interval in seconds. ATC+SENDINT=`<seconds>` stores the new
	 * interval in flash and restarts the periodic wake-up timer with it (0 stops the timer).
	 *
	 * @param port Stream the AT command was received on, used for the reply
	 * @param cmd Command name (unused, only one name is registered for this handler)
	 * @param args Text after the "=", or null / "?" for a query
	 * @return WISBLOCK_AT_OK, WISBLOCK_AT_PARAM_ERROR for a bad value or WISBLOCK_AT_ERROR if the flash write failed
	 */
	WisBlockAtStatus handleSendInt(Stream &port, const char *cmd, char *args)
	{
		(void)cmd; // only one name is registered for this handler - see registerCustomATCommands() below

		// No args at all (bare "ATC+SENDINT") or an explicit query
		// ("ATC+SENDINT=?") both just report the current value - there's
		// no action tied to invoking this command bare, so doubling it up
		// as a query is more useful than an error.
		if (!args || strcmp(args, "?") == 0)
		{
			port.print("ATC+SENDINT=");
			port.println(g_customSettings.sendIntervalS);
			return WISBLOCK_AT_OK;
		}

		// Write: reject anything that isn't a plain non-negative decimal
		// number outright (a leading '-', trailing garbage after the
		// digits, or no digits at all) rather than silently truncating it
		// via atoi()-style parsing.
		if (args[0] == '-')
		{
			return WISBLOCK_AT_PARAM_ERROR;
		}
		char *end = nullptr;
		unsigned long seconds = strtoul(args, &end, 10);
		if (end == args || *end != '\0')
		{
			return WISBLOCK_AT_PARAM_ERROR;
		}

		g_customSettings.sendIntervalS = (uint32_t)seconds;

		// Saved immediately on every set, unlike the library's own
		// AT+<setting>= commands (which stage changes in RAM until an
		// explicit AT+SAVE - see WisBlockLoRaAT.h's addCustomATCommand()
		// doc comment for why custom commands don't have to follow that
		// same convention). The new value is already live in RAM
		// (g_customSettings, read via getCustomAtSettings()) regardless of
		// whether the flash write below succeeds - a failed save here
		// means the value won't survive a reboot, not that it failed to
		// take effect right now.
		if (!saveCustomAtSettings())
		{
			return WISBLOCK_AT_ERROR; // flash write failed - see WisBlockLoRaFlash.h
		}

		// Stop timer if it already exists
		if (g_task_wakeup_timer != NULL)
		{
			if (isInISR())
			{
				BaseType_t xHigherPriorityTaskWoken = pdFALSE;
				xTimerStopFromISR(g_task_wakeup_timer, &xHigherPriorityTaskWoken);
				portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
			}
			else
			{
				xTimerStop(g_task_wakeup_timer, 0);
			}
		}
		if (g_customSettings.sendIntervalS != 0)
		{
			if (isInISR())
			{
				BaseType_t xHigherPriorityTaskWoken = pdFALSE;
				xTimerChangePeriodFromISR(g_task_wakeup_timer, mypdMS_TO_TICKS(g_customSettings.sendIntervalS * 1000), &xHigherPriorityTaskWoken);
				portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
			}
			else
			{
				xTimerChangePeriod(g_task_wakeup_timer, mypdMS_TO_TICKS(g_customSettings.sendIntervalS * 1000), 0);
			}
		}

		return WISBLOCK_AT_OK;
	}

	/** Regions as text array */
	char *regions_list[15] = {(char *)"EU433", (char *)"CN470", (char *)"RU864", (char *)"IN865", (char *)"EU868", (char *)"US915", (char *)"AU915", (char *)"KR920", (char *)"AS923", (char *)"AS923-2", (char *)"AS923-3", (char *)"AS923-4", (char *)"LA915", (char *)"ISM2400", (char *)"Unknown"};
	/** Network modes as text array*/
	char *nwm_list[3] = {(char *)"P2P", (char *)"LoRaWAN", (char *)"FSK"};

	/**
	 * @brief Handler for ATC+STATUS
	 *
	 * ATC+STATUS=? prints the module, firmware version, send interval, network mode and the settings
	 * of the active mode (region, join mode and keys for LoRaWAN, radio parameters for LoRa P2P
	 * and FSK P2P). More
	 * comprehensive than the built-in AT+STATUS.
	 *
	 * @param port Stream the AT command was received on
	 * @param cmd Command name (unused)
	 * @param args Text after the "=", must be null or "?"
	 * @return WISBLOCK_AT_OK or WISBLOCK_AT_PARAM_ERROR for any other argument
	 */
	WisBlockAtStatus status_handler(Stream &port, const char *cmd, char *args)
	{
		String value_str = "";
		int nw_mode = 0;
		int region_set = 0;
		uint8_t key_eui[16] = {0}; // efadff29c77b4829acf71e1a6e76f713

		if (!args || strcmp(args, "?") == 0)
		{
			Serial.println("Device Status:");
#ifdef NRF52_SERIES
			Serial.println("Module: RAK4630");
#elif defined(ARDUINO_ARCH_ESP32)
			Serial.println("Module: RAK3112");
#elif defined(ARDUINO_ARCH_RP2040)
			Serial.println("Module: RAK11310");
#endif
			Serial.printf("Version: %s\r\n", lora.getFirmwareVer());
			Serial.printf("Send interval: %d s\r\n", g_customSettings.sendIntervalS);
			// Same numbering as AT+NWM: 0 = P2P (LoRa), 1 = LoRaWAN, 2 = FSK P2P
			WisBlockWorkMode work_mode = lora.getWorkMode();
			nw_mode = work_mode == WISBLOCK_MODE_LORAWAN ? 1 : (work_mode == WISBLOCK_MODE_FSK_P2P ? 2 : 0);
			Serial.printf("Network mode %s\r\n", nwm_list[nw_mode]);
			if (nw_mode == 1)
			{
				Serial.printf("Network %s\r\n", lora.isJoined() ? "joined" : "not joined");
				region_set = lora.getRegion();
				Serial.printf("Region: %d - %s\r\n", region_set, regions_list[region_set]);

				if (lora.getConfig().lorawan.joinMode == WISBLOCK_JOIN_OTAA)
				{
					Serial.printf("OTAA mode\r\n");
					memcpy(key_eui, lora.getConfig().lorawan.otaa.devEui, 8);
					Serial.printf("DevEUI=%02X%02X%02X%02X%02X%02X%02X%02X\r\n",
								  key_eui[0], key_eui[1], key_eui[2], key_eui[3],
								  key_eui[4], key_eui[5], key_eui[6], key_eui[7]);
					memcpy(key_eui, lora.getConfig().lorawan.otaa.joinEui, 8);
					Serial.printf("AppEUI=%02X%02X%02X%02X%02X%02X%02X%02X\r\n",
								  key_eui[0], key_eui[1], key_eui[2], key_eui[3],
								  key_eui[4], key_eui[5], key_eui[6], key_eui[7]);
					memcpy(key_eui, lora.getConfig().lorawan.otaa.appKey, 16);
					Serial.printf("AppKey=%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X\r\n",
								  key_eui[0], key_eui[1], key_eui[2], key_eui[3],
								  key_eui[4], key_eui[5], key_eui[6], key_eui[7],
								  key_eui[8], key_eui[9], key_eui[10], key_eui[11],
								  key_eui[12], key_eui[13], key_eui[14], key_eui[15]);
				}
				else
				{
					Serial.printf("ABP mode");
					memcpy(key_eui, lora.getConfig().lorawan.abp.appSKey, 16);
					Serial.printf("AppsKey=%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X\r\n",
								  key_eui[0], key_eui[1], key_eui[2], key_eui[3],
								  key_eui[4], key_eui[5], key_eui[6], key_eui[7],
								  key_eui[8], key_eui[9], key_eui[10], key_eui[11],
								  key_eui[12], key_eui[13], key_eui[14], key_eui[15]);
					memcpy(key_eui, lora.getConfig().lorawan.abp.nwkSKey, 16);
					Serial.printf("NwsKey=%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X\r\n",
								  key_eui[0], key_eui[1], key_eui[2], key_eui[3],
								  key_eui[4], key_eui[5], key_eui[6], key_eui[7],
								  key_eui[8], key_eui[9], key_eui[10], key_eui[11],
								  key_eui[12], key_eui[13], key_eui[14], key_eui[15]);
					uint32_t addr = lora.getConfig().lorawan.abp.devAddr;
					uint8_t bytes[4] = {(uint8_t)(addr >> 24), (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr};
					Serial.printf("DevAddr=%02X%02X%02X%02X\r\n",
								  bytes[0], bytes[1], bytes[2], bytes[3]);
				}
			}
			else if (nw_mode == 0)
			{
				const WisBlockP2PSettings &s = lora.getP2PSettings();
				Serial.printf("Frequency = %d\r\n", s.frequencyHz);
				Serial.printf("SF = %d\r\n", s.spreadingFactor);
				Serial.printf("BW = %d\r\n", (int)s.bandwidth);
				Serial.printf("CR = %d\r\n", (int)s.codingRate);
				Serial.printf("Preamble length = %d\r\n", s.preambleLength);
				Serial.printf("TX power = %d\r\n", s.txPowerDbm);
			}
			else if (nw_mode == 2)
			{
				const WisBlockP2PSettings &s = lora.getP2PSettings();
				Serial.printf("Frequency = %lu\r\n", (unsigned long)s.frequencyHz);
				Serial.printf("Bit rate = %lu\r\n", (unsigned long)s.fskBitrate);
				Serial.printf("Frequency deviation = %lu\r\n", (unsigned long)s.fskFreqDevHz);
				Serial.printf("RX bandwidth = %lu\r\n", (unsigned long)s.fskBandwidthHz);
				Serial.printf("Preamble length = %d bytes\r\n", s.preambleLength);
				Serial.printf("TX power = %d\r\n", s.txPowerDbm);
				Serial.print("Sync word = ");
				for (uint8_t i = 0; i < s.fskSyncWordLen && i < WISBLOCK_FSK_SYNCWORD_MAX_LEN; i++)
				{
					Serial.printf("%02X", s.fskSyncWord[i]);
				}
				Serial.println("\r");
			}
		}
		else
		{
			return WISBLOCK_AT_PARAM_ERROR;
		}
		return WISBLOCK_AT_OK;
	}
} // namespace

void registerCustomATCommands(WisBlockLoRaAT &atParser)
{
	loadCustomAtSettings();

	// Registers as ATC+SENDINT (the "SENDINT" here is the bare command
	// name - no "ATC+", no "="; addCustomATCommand() adds the "ATC+"
	// prefix itself - see WisBlockLoRaAT.h). Add more
	// atParser.addCustomATCommand(...) calls here as more custom AT
	// commands get added alongside ATC+SENDINT.
	if (!atParser.addCustomATCommand("SENDINT", "get/set the periodic send interval in seconds (0 = disabled)", handleSendInt))
	{
		Serial.println("[CustomAT] Failed to register ATC+SENDINT - table full or already registered?");
	}

	// Register as ATC+STATUS to show all relevant settings at once. More comprehensive than the built-in AT+STATUS
	if (!atParser.addCustomATCommand("STATUS", "Get device information", status_handler))
	{
		Serial.println("[CustomAT] Failed to register ATC+STATUS - table full or already registered?");
	}

	// // Register as ATC+STATUS to show all relevant settings at once. More comprehensive than the built-in AT+STATUS
	// if (!atParser.addCustomATCommand("FR", "Reset file system", remove_config))
	// {
	// 	Serial.println("[CustomAT] Failed to register ATC+FR - table full or already registered?");
	// }
}

const CustomAtSettings &getCustomAtSettings()
{
	return g_customSettings;
}
