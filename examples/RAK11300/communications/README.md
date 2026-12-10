This folder contains multiple examples for WiFi and LoRa communication.      
For LoRa/LoRaWAN there are two options available:     
- LoRa
   - Based on LoRa/LoRaWAN library SX126x-Arduino. This library is outdated (created in 2020) and is based on an older LoRaWAN stack V1.0.2. Not all LoRa and LoRaWAN functions are available with this library.    
      - FSK modulated transmissions are not supported
	  - LoRaWAN supports only Class A and Class C
	  - LoRaWAN Multicast function is not working
	  - LoRaWAN TimeReq function is not available
	  - LoRaWAN Relay function is not available
	  - LoRaWAN FUOTA function is not available
	  - LoRaWAN DeviceLinkCheck function is not availabe
	  - Supports only RAK4631, RAK11200, RAK3312 with Semtech SX1262 LoRa transceiver
	  - Supports only RAK3401 with RAK13300 and RAK13302 Semtech SX1262 LoRa transceiver IO modules
	  - AT command interface and device settings storage in internal NVRAM are not included

- LoRa-V2
   - Based on a new LoRa/LoRaWAN library WisBlockLoRaWAN. This library is based on a newer LoRaWAN stack V1.0.4. Suppports most of the LoRa and LoRaWAN functions.
      - FSK modulation is available
	  - Supports subGHz (SX1262 and LR2021) and 2.4GHz LoRa (LR2021) bands
	  - Supports LoRaWAN Class A, B and C
	  - Supports LoRaWAN Multicast
	  - Supports LoRaWAN TimeReq function
	  - Supports LoRaWAN DeviceLinkCheck function
	  - Supports LoRaWAN regions US915, AU915, KR920, AS923 (1-4), LA915, EU868, IN865, RU864, EU433, CN470 and _**ISM2400**_
	  - Supports RAK4631, RAK11310, RAK3312 with Semtech SX1262 LoRa transceiver
	  - Supports RAK3401 with RAK13300 and RAK13302 Semtech SX1262 LoRa _**and**_ RAK13702 Semtech LR2021 transceiver IO modules
	  - Supports AT command interface and storage of device settings in internal NVRAM
	  - LoRaWAN Relay function is not available
	  - LoRaWAN FUOTA function is not available

For WiFi, it supports only the RAK11200 which is no longer available, as the MCU ESP32-Wrover is EOL.

## IMPORTANT

Use the following settings in Arduino IDE or Arduino-CLI for the RAK11300/RAK11310

| Setting          | Selection                      |
| ---------------- | ------------------------------ |
| Flash Size       | 2MB (Sketch 1536KB, FS: 512KB) |
| CPU Speed        | 133MHz                         |
| Operating System | FreeRTOS SMP                   |
| USB Stack        | Pico SDK                       |
