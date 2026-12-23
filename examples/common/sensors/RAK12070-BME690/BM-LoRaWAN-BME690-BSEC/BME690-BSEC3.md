# BME690 with Bosch BSEC3 in the LoRaWAN application

All environments (`rak4630`, `rak3112`, `rak11300`) use BSEC3 through the shared `[bsec3]` section of
`platformio.ini`. Every environment needs the build flags of that section and the `extra_scripts` line
`post:scripts/bsec_link.py`, the BME690 is only supported through BSEC3.

## Setup (once)

`python scripts/install_bsec.py <path>/bsec_v3-3-0-1.zip` installs, into the folder `bsec/`
(Bosch content):

| What | Same for all MCUs? |
|---|---|
| SDK headers `bsec/inc`, the 8 BME690 IAQ config blobs `bsec/config/bme690` | yes |
| `libalgobsec.a`, one per CPU, in `bsec/lib/<mcu>/` | **no** |

| `<mcu>` (= board `build.mcu`) | Boards | Archive taken from the SDK |
|---|---|---|
| `nrf52840` | RAK4630, RAK3400 | `release_bin/IAQ/bin/gcc/Cortex_M4F/libalgobsec.a` (hard-float) |
| `esp32s3` | RAK3112 | `release_bin/IAQ/bin/esp/esp32_s3/libalgobsec.a` |
| `rp2040` | RAK11300 | `release_bin/IAQ/bin/gcc/Cortex_M0+/libalgobsec.a` (soft-float) |

`--mcu <mcu>` installs a single one, `--list` shows everything in the SDK, `--lib-entry` overrides the path.
`scripts/bsec_link.py` links the archive that belongs to the board of the environment being built.
Then `pio run -e rak4630` (or `rak3400`, `rak3112`, `rak11300`).

BSEC header, config blob and `libalgobsec.a` must be the same release.

## Platform differences (`src/bme690_platform.h`)

| | nRF52840 | ESP32-S3 | RP2040 |
|---|---|---|---|
| unit of the `xTaskCreate` stack depth | words | **bytes** | words |
| default stack of the sensor task | 8 KB | 12 KB | 8 KB |
| task priority | `TASK_PRIO_LOW` | `tskIDLE_PRIORITY + 1` | `tskIDLE_PRIORITY + 1` |
| lock for the latest values | `taskENTER_CRITICAL()` | `portENTER_CRITICAL(&mux)` | `taskENTER_CRITICAL()` |

The stack is configured in bytes for every MCU: `-D BME690_TASK_STACK_BYTES=...`. With `BME690_DEBUG` the task prints
the minimum free stack once a minute, check it on each MCU.
Sleeping with `delay()` lets the nRF52840 sleep deeply (tickless idle). ESP32-S3 and RP2040 do not go to
low power just because of that, expect different power numbers there.

## How it works

```
setup()                     i2cGateInit();  Wire.begin();  init_rak12070()  -> starts task "bme690"

task "bme690" (own stack, background)
   bsec_sensor_control -> start forced measurement -> sleep until it is done
   -> read BME690 -> bsec_do_steps -> store LATEST VALUES (under a short critical section)
   -> sleep until BSEC's next_call (3 s in LP mode, 300 s in ULP mode)

loop()   event STATUS      read_rak12070()  copies the latest values into g_solution_data
                           (no sensor access, no I2C) -> battery -> lora.sendLoRaWAN()
```

`read_rak12070()` adds these channels:

| Channel | Content |
|---|---|
| `LPP_CHANNEL_HUMID_2` | heat compensated relative humidity, % |
| `LPP_CHANNEL_TEMP_2` | heat compensated temperature, degC |
| `LPP_CHANNEL_PRESS_2` | pressure, hPa |
| `LPP_CHANNEL_VOC` | BSEC IAQ index 0..500 (lower is better) |
| `LPP_DIGITAL_INPUT` | IAQ accuracy 0..3 (sent even when the IAQ value itself is held back by `BME690_MIN_IAQ_ACCURACY`) |

Values older than `2 x sample period + 10 s` are not added (sensor task stuck or sensor removed).
If the sensor is missing at boot the task retries every 30 s. After 5 consecutive errors it initializes sensor and BSEC again.

## I2C gate (`i2c_gate.h`)

A FreeRTOS mutex that serializes all I2C transfers. The BME690 task takes it around every single `Wire`
transfer (not across sleeps), so other code can use the bus in between. **Any other sensor** read from
`loop()` or another task must do the same:

```cpp
bool read_my_sensor()
{
    I2cGuard gate;                      // waits up to I2C_GATE_TIMEOUT_MS (200 ms)
    if (!gate) { MYLOG("SENS", "I2C busy"); return false; }
    Wire.beginTransmission(0x44);
    ...
    Wire.endTransmission();
}                                       // released here
```

Hold it only for the transfer itself (never across `delay()`), do not nest it, never use it from an ISR.
If a holder keeps the gate longer than 200 ms, the BME690 transfer fails and counts as an error.

## Options (`platformio.ini`, rak4630 `build_flags`)

`BSEC3_SAMPLE_PERIOD_S` 3 (LP) or 300 (ULP, lowest power), `BSEC3_SUPPLY_MV`, `BSEC3_HISTORY_DAYS`,
`BME690_I2C_ADDR` (default auto 0x76/0x77), `BME690_TEMP_OFFSET_C`, `BME690_MIN_IAQ_ACCURACY` (only send IAQ
once BSEC reports this accuracy 0..3), `BME690_STATE_SAVE_INTERVAL_H`, `BME690_STATE_MIN_ACCURACY` (see below), `BME690_DEBUG=0` (silence the sensor task, it prints every result and the stack headroom
every minute), `BME690_TASK_STACK_BYTES`, `BME690_MAX_AGE_MS`.

## BSEC state in flash (survives reboot and power cycle)

BSEC learns the air quality baseline over hours. Without its state every reboot starts from scratch (IAQ accuracy 0).
The sensor task therefore keeps the state in the flash store of the WisBlock LoRaWAN library
(`WisBlockLoRaFlash`, key `wb_bme690`: raw flash store on nRF52, NVS on ESP32, LittleFS on RP2040):

- **Restore:** at start, after `bsec_init()` and the configuration, before subscribing. The saved block carries the BSEC
  version, supply voltage, sample period and history days. A state that does not match (for example after a BSEC
  update, or after changing `BSEC3_SAMPLE_PERIOD_S`) is ignored. If `bsec_set_state()` fails, the bad block is erased and BSEC
  is initialized again from scratch.
- **Save:** every `BME690_STATE_SAVE_INTERVAL_H` hours (default 6). After a restore the first save is due 6 h after boot.
  Without a restored state (new device) the first save happens as soon as the IAQ accuracy allows it, so
  a device that reboots early does not lose everything. A save that is due waits until the IAQ accuracy is at least
  `BME690_STATE_MIN_ACCURACY` (default 1, Bosch's example uses 3), is skipped while a measurement is pending and is retried
  after 10 minutes if the flash write fails.
- The block is 211 bytes. The flash library serializes access between the sensor task, the LoRaWAN task and loop().
- `-D BME690_STATE_SAVE_INTERVAL_H=0` switches both saving and restoring off.
- A reset between two saves loses at most the learning of the last interval.
