# RAK WisBlock modules in PlatformIO

To build the examples in this repository with [PlatformIO](https://platformio.org), use [**platform-rakwireless-arduino**](https://github.com/RAKWireless/platform-rakwireless-arduino). One platform covers every WisBlock Core and WisDuo module that runs Arduino:

```ini
[env:rak4631]
platform = https://github.com/RAKWireless/platform-rakwireless-arduino.git#v1.0.0
board = rak4631
framework = arduino
monitor_speed = 115200
```

There are no board files to copy into your project and nothing to patch in PlatformIO. The WisBlock pin names (`WB_IO1`, `WB_A0`, ...) are defined on every board.

## Requirements

- [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/) 6.1 or later, on its own or inside the PlatformIO IDE extension for VS Code
- [Git](https://git-scm.com/downloads), on Windows too: PlatformIO uses it to install the platform

Everything else is downloaded on the first build.

## Supported boards

| `board =` | Product |
|---|---|
| `rak4630` | RAK4630 WisDuo Module |
| `rak4631` | RAK4631 WisBlock Core (RAK4630) |
| `rak3401` | RAK3401 WisBlock Core |
| `rak11200` | RAK11200 WisBlock Core |
| `rak3112` | RAK3112 WisDuo Module |
| `rak3312` | RAK3312 WisBlock Core (RAK3112) |
| `rak11300` | RAK11300 WisDuo Module |
| `rak11310` | RAK11310 WisBlock Core (RAK11300) |

## Building an example

Most folders in [examples](../examples) and [tutorials](../tutorials) have a `platformio.ini` with the board, libraries and settings they need:

1. Open the folder of the example in the PlatformIO IDE, or go to it in a terminal.
2. Build and upload with `pio run -t upload`, or with the buttons of the PlatformIO IDE.

The examples in [examples/common](../examples/common) run on several WisBlock Cores and build for the RAK4631 by default. For another one, name its environment: `pio run -e rak3312 -t upload`. The `platformio.ini` of each example lists the ones it builds for.

The [WisBlock-TagoIO](../tutorials/WisBlock-TagoIO) tutorial is written for RUI3, so its `platformio.ini` uses [platform-rakwireless-rui3](https://github.com/RAKWireless/platform-rakwireless-rui3) instead.

For an example without a `platformio.ini`, or for your own sketch, create a project with one like the above, copy the sketch into its `src` folder and add the libraries it includes to `lib_deps`. The sketches in [examples/WisBlock-Audio](../examples/WisBlock-Audio) do not build with this platform, because RAK's audio library needs parts of RAK's Arduino IDE packages.

## Documentation

The full documentation is in the [platform-rakwireless-arduino repository](https://github.com/RAKWireless/platform-rakwireless-arduino#readme): board settings, [known limits](https://github.com/RAKWireless/platform-rakwireless-arduino#known-limits), and how to [move a project from RAK_PATCH_V2](https://github.com/RAKWireless/platform-rakwireless-arduino#moving-from-rak_patch_v2). New versions are listed on its [releases page](https://github.com/RAKWireless/platform-rakwireless-arduino/releases).

## Previous methods

Kept as a reference for existing projects. They are no longer the recommended way:

- [RAK_PATCH_V2](RAK_PATCH_V2.md): copies the board definitions into each project, in a `rakwireless` folder.
- [RAK_PATCH](RAK_PATCH.md): a Python script that adds the boards to the platforms installed in PlatformIO. It has to be run again after every platform update.
- Manual installation: copying the board files into the platforms by hand, for the [RAK4630](RAK4630/README.md), [RAK11200](RAK11200/Installation%20of%20RAK11200%20Board%20Support%20in%20PlatformIO.md), [RAK11300](RAK11300/Installation%20of%20RAK11300%20Board%20Support%20in%20PlatformIO.md).
