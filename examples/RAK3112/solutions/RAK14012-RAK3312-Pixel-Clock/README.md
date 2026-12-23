# WisBlock RAK14012 - 16x16 Matrix Wall Clock with WiFi time update  

| <center><img src="./assets/rakstar.jpg" alt="RAKstar" width=50%></center>  | <center><img src="./assets/RAK-Whirls.png" alt="RAKWireless" width=50%></center> | <center><img src="./assets/WisBlock.png" alt="WisBlock" width=50%></center> | <center><img src="./assets/Yin_yang-48x48.png" alt="BeeGee" width=50%></center>  |
| -- | -- | -- | -- |

----

Want a large wall clock that is easy to read?    
This code is for a 16x16 matrix LED wall clock. Built with the WisBlock RAK3312 Core Module (Espressif ESP32-S3) and the WisBlock RAK14012 LED Matrix Module.
A matching enclosure can be found on [MakerWorld](https://makerworld.com/en/collections/8038419-rakwireless-origins):

<center><img src="./assets/wall-1.jpg" alt="WallClock" width=50%></center>

The firmware supports as well a WisBlock RAK12013 Radar Sensor, but in the first built, I did not include it. Using both the LED Matrix module and the Radar module will require to switch the RAK19001 Base Board, as it requires two IO slots.

The time and date are retrieved from an NTP server over WiFi and displayed using the 16x16 LED matrix.

Optional a WisBlock Radar Sensor Module can be used to switch off the clock display if the room is not occupied.

_**REMARK**_
This project builds with both PlatformIO and the Arduino IDE.

_**Recoomendation**_
Use the RAK14012 with an extra 5V power supply for flicker-free results.

----

## Hardware 

The system is build with modules from the [RAKwireless WisBlock](https://docs.rakwireless.com/Product-Categories/WisBlock/) product line. 
- [WisBlock RAK19007](https://docs.rakwireless.com/Product-Categories/WisBlock/RAK19007/Overview/) Base board
- [WisBlock RAK3312](https://docs.rakwireless.com/Product-Categories/WisBlock/RAK3312/Overview/) Core module.
- [WisBlock RAK14012](https://docs.rakwireless.com/Product-Categories/WisBlock/RAK14012/Overview) 16 x 16 LED Matrix Module
- [optional WisBlock RAK12013](https://docs.rakwireless.com/Product-Categories/WisBlock/RAK12013/Overview) Radar Sensor Module

For the enclosure I designed one for 3D printing.

<center><img src="./assets/wall-2.jpg" alt="Device" width=75%></center>

The 3D files for this enclosure can be found on [MakerWorld](https://makerworld.com/en/collections/8038419-rakwireless-origins)    

----

## Software
The software on the RAK3312      

The project builds with both the Arduino IDE and PlatformIO.

### Arduino IDE

1. In _Tools > Board > Boards Manager_, search for `esp32` and install **esp32 by Espressif Systems**, version 3.3.12.
2. In _Tools > Board > esp32_, select **RAKwireless RAK3112**. This is the module on the RAK3312. Keep the default board options.
3. In _Tools > Manage Libraries_, install:
   - **ArduinoJson** by Benoit Blanchon.
   - **NimBLE-Arduino** by h2zero, version **1.4.3**. Do not update it to 2.x: the project still builds, but the WiFi setup over Bluetooth stops working.
4. Download the [CORE3 branch of NeoPixelBus](https://github.com/Makuna/NeoPixelBus/archive/refs/heads/CORE3.zip) and install it with _Sketch > Include Library > Add .ZIP Library_. The version in the Library Manager (2.8.4) does not build with this version of the ESP32 boards.
5. Open `RAK14012-RAK3312-Pixel-Clock.ino`, select the port and upload.

### PlatformIO

Open this folder and upload. PlatformIO installs the [RAKwireless platform](https://github.com/RAKWireless/platform-rakwireless-arduino) and the libraries automatically.

----

# Setting up WiFi credentials
The application uses MultiWiFi class to search for up to three WiFi networks and connect to the one with the better signal quality.
The three WiFi networks can be hard-coded in [wifi.cpp line 45](./wifi.cpp#L45).

