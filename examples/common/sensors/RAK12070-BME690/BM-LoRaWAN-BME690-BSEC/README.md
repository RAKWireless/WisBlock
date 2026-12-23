# RAK12070 LoRaWAN Environmental Monitoring Solution

This solution shows how to create an environmental data sensor node. The sensor node measures air temperature, air humidity, barometric pressure, and gas levels. Then it uses the Bosch BSEC algorithm to calculate the indoor air quality index (IAQ). After the node joins to server successfully, it then transmits this data periodically to a LoRaWAN server.

### IMPORTANT
_**(1)**_ This example is created as a PlatformIO project and not for ArduinoIDE.      
_**(2)**_ This example requires the Bosch BSEC software. Bosch does not allow to share this software. You have to register on the Bosch website to be able to download the Bosch BSEC software, You can find the Bosch BSEC software on [Download API and Bosch Sensortec Environmental Cluster (BSEC) Software](https://www.bosch-sensortec.com/en/software-tools/software/bme688-and-bme690-software)       
_**(3)**_ After you downloaded the Bosch BSEC software you have to use a Python script to extract the required software parts for the RAK4631, RAK3312 and RAK11310 WisBlock Core modules.       
_**(4)**_ Only after downloading and extracting the required files from the Bosch BSEC software package the code will compile successfully.       


## Prerequisite

Prepare hardware and software before configuring the solution:

- 1 x [WisBlock Base board](https://store.rakwireless.com/collections/wisblock-base)
- 1 x [RAK4631 WisBlock Core or RAK3312 WisBlock Core or RAK11310 WisBlock Core](https://store.rakwireless.com/collections/wisblock-core)
- 1 x [RAK12070](https://store.rakwireless.com/collections/wisblock-sensor) WisBlock Environmental Sensor Bosch BME690
- 1 x [LoRaWAN gateway](https://store.rakwireless.com/collections/wisgate-lorawan-gateways)
- [PlatformIO ](https://platformio.org/install)
- [Bosch BSEC software V3.3.0.1](https://www.bosch-sensortec.com/en/software-tools/software/bme688-and-bme690-software)
- Other required libraries will be automatically installed by the PlatformIO project

### NOTE
This guide uses the **RAK4631 WisBlock Core** to demonstrate the configuration process. To build the solution with the **RAK11310 WisBlock Core** or the **RAK3312 WisBlock Core**, select the core version in PlatformIO. The remaining hardware and software requirements are unchanged.


## Install Visual Studio Code, the PlatformIO extension and the project

Follow the guide from [PlatformIO](https://platformio.org/install) to install VSC and the Platform.
Download the project from our WisBlock repo [BM-LoRaWAN-BM690-BSEC](https://github.com/RAKWireless/WisBlock/tree/master/examples/common/sensors/RAK12070-BME690). The PIO project can be downloaded as ZIP file from [BM-LoRaWAN-BM690-BSEC.zip](https://github.com/RAKWireless/WisBlock/tree/master/examples/common/sensors/RAK12070-BME690/BM-LoRaWAN-BM690-BSEC.zip).     
Unzip the archive to a folder of your choice and open the folder with PlatformIO/VSC.    

## Install Bosch BSEC software

Download the Bosch BSEC software after registration with Bosch from [Bosch BSEC software V3.3.0.1](https://www.bosch-sensortec.com/en/software-tools/software/bme688-and-bme690-software). The example is based on the Bosch BSEC software version V3.3.0.1.     
Copy the downloaded ZIP file into the folder _**scripts**_ inside the project.     

<img src="https://images.docs.rakwireless.com/wisblock/rak12070/scripts_folder.png" alt="Save bsec_v3-3-0-1.zip into 'scripts' folder">

Open a new terminal in PlatformIO and enter the command _**`python scripts/install_bsec.py scripts/bsec_v3-3-0-1.zip`**_ to extract the required pre-compiled files required for the RAK4631, RAK3312 and RAK11310 WisBlock Core modules.     

<img src="https://images.docs.rakwireless.com/wisblock/rak12070/get-bsec-files.png" alt="Extract required files from bsec_v3-3-0-1.zip">

## Select the WisBlock Core module
While the project is open in VSC, select the core module you want to use by clicking on the _**Default (BM-LoRaWASN-BME690-BSEC)*_ at the bottom of the window.
A selection box will open at the top of the window. Select your WisBlock Core from there.     
| Compile environment | Used WisBlock Core module |
| ------------------- | ------------------------- |
| env:4630            | WisBlock Core RAK4631     |
| env:3112            | WisBlock Core RAK3312     |
| env:11300           | WisBlock Core RAK11310    |

<img src="https://images.docs.rakwireless.com/wisblock/rak12070/select_board.png" alt="Selecting WisBlock Core">

## Flash the application
Connect the WisBlock Base Boards USB to your computer and flash the application code from PlatformIO using the _**Upload**_ button.

After flashing, open the Serial Monitor in PlatformIO to see the debug output and to setup the device to connect to a LoRaWAN server.

## Configuring LoRaWAN

The application uses [WisBlockLoRaWAN](https://github.com/beegee-tokyo/WisBlockLoRaWAN) for the LoRa drivers and LoRaWAN stack.      
**WisBlockLoRaWAN** provides an AT command interface over the USB port of the WisBlock Base Boards to setup the device to be able to connect to the LoRaWAN server.     

First get the current status of the device with the AT command _**`ATC+STATUS=?`**_. The output will look similar to
```log
> atc+status=?
Device Status:
Module: RAK4630
Version: BM690-Env-Sensor
Send interval: 300 s
Network mode LoRaWAN
Network joined
Region: 10 - AS923-3
OTAA mode
DevEUI=AC1F09FFFExxxxxx
AppEUI=70B3D57ED00201E1
AppKey=2B84E0B09B68E5CB42176FE753DCEE79
OK
```

Refer to the [AT command manual](https://github.com/beegee-tokyo/WisBlockLoRaWAN/wiki/AT-Commands) for details.     
The minimum required setup for a device using LoRaWAN region EU868, OTAA network join mode, device Class A is
```
AT+NWM=1
AT+BAND=4
AT+NJM=1
AT+CLASS=A
ATC+SENDINT=300
AT+JOIN=1:1:10:10
AT+SAVE
```

The device might comes with preset OTAA credentials, the DevEUI, the JoinEUI (former AppEUI) and the AppKey. You can retrieve these credentials with AT commands as well:     
```
AT+DEVUI=?
AT+APPEUI=?
AT+APPKEY=?
```
Use the returned values to setup the device on a LoRaWAN server.     

### NOTE
If the device does not have preset OTAA credentials, you can create the credentials in the LoRaWAN server and then use the AT commands to set them and save them in the devices flash memory.
```
AT+DEVUI=xxxxxxxxxxxxxxxx
AT+APPEUI=yyyyyyyyyyyyyyyy
AT+APPKEY=wwwwwwwwwwwwwwwwwwwwwwwwwwwwwwww
AT+SAVE
```

Once the device is setup, save the configuration using _**ATY+SAVE**_ which stores the settings in the flash of the device.     
After setup of the device on the LoRaWAN server, reset the device either with the reset button on the Base Board or using the command _**ATZ**_

## Data Format in the LoRaWAN server
After the device restarted, it will join the network and you will see the join procedure and a first uplink packet in the log of the LNS (here Chirpstack).      

<img src="https://images.docs.rakwireless.com/wisblock/rak12070/network-join.png" alt="Device data in the LoRaWAN server log">

The uplink packet is encoded in CayenneLPP format. RAkwireless has payload decoders available for TheThingsNetwork, Chirpstack, Helium and other servers in the [RAKwireless_Standardized_Payload](https://github.com/RAKWireless/RAKwireless_Standardized_Payload/tree/main) Github repo.

The decoded payload contains the following data

| Item          | Content             | Value        | 
| ------------- | ------------------- | ------------ |
| temperature_7 | temperature         | 29.7 Celsius |
| barometer_8   | barometric pressure | 1010.4 mBar  |
| voc_16        | IAQ score           | 0...500      |
| voltage_1     | battery voltage     | 4.04V        |
| humidity_6    | relative humidity   | 45.5 %RH     |
| digital_in_0  | IAQ score accuracy  | 0..3         |

### Attention
The Bosch BME6980 sensor and the Bosch BSEC algorithm needs many measurements before its IAQ score is reliable. it can take 24 to 48 hours before the values are stable. The accuracy level of the IAQ value is given in the _**digital_in_0**_ data.     

Accuracy Levels (0–3)  ([Source Bosch BSEQ](https://www.bosch-sensortec.com/en/software-tools/software/bme680-software-bsec))

| Accuracy | Meaning                                    |
| -------- | ------------------------------------------ |
| 0        | Stabilizing / Unreliable: The sensor just powered up and is warming/stabilizing (typically ~5 minutes in LP mode or ~20 minutes in ULP mode), or BSEC hit a timing/call error. Don't trigger automations off these values. |      
| 1        | Uncertain / Low: Background history isn't clear enough yet—often because the air has been too steady for BSEC to lock in clean/dirty references. |
| 2        | Calibrating / Medium: BSEC found new reference data and is actively updating its baseline. |
| 3        | Calibrated / High: Baseline calibration is solid and the outputs are reliable. |

The IAQ score itself is a value from 0 to 500, showing the different pollution levels ([Source Bosch BSEQ](https://www.bosch-sensortec.com/en/software-tools/software/bme680-software-bsec)):


| IAQ Score	| Air Quality Level   | What It Means & Typical Action
| --------- | ------------------- | ----------------------------------------------------------------------------------------------------- |  
| 0 – 50	| Excellent           | Pure, clean air; optimal for well-being.                                                              |  
| 51 – 100	| Good	              | No irritation or impact on well-being; normal indoor baseline.                                        |
| 101 – 150	| Lightly polluted    | Slight drop in comfort; consider ventilating the room.                                                |
| 151 – 200	| Moderately polluted | Noticeable odor or stuffiness; open a window or run an air purifier.                                  |
| 201 – 300	| Heavily polluted    | Potential irritation; actively ventilate and find the VOC source (e.g., cooking, cleaning chemicals). |
| 301 – 500	| Severely polluted   | High concentration of VOCs; maximize ventilation immediately.                                         |

----

Not covered by this tutorial, but the retrieved data can be visualized easily with e.g. Grafana:

<img src="https://images.docs.rakwireless.com/wisblock/rak12070/visualization.png" alt="Bosch BME690 sensor visualization">
