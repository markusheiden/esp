# LED strip firmware, version 2 (work in progress)

> [!WARNING]
> **Work in progress: nothing has run on hardware yet**, because the [version 2 board](../README.md) does not exist. Everything that talks to the new chips (charger, fuel gauge, CC lines, DAC, H-bridge, current regulation) is written from the datasheets and must be brought up step by step, see [Bring-up](../docs/bring-up.md).

Matter over Thread firmware for the version 2 board (ESP32-H2). The device is a **Dimmable Light** or, as a build option, a **Colour Temperature Light** (`LK_COLOR_TEMPERATURE_LIGHT=y`), each with a **Power Source** cluster (rechargeable battery). It runs as a Matter ICD, i.e. a sleepy end device.

Version 0.3.11 builds with esp-matter `main` @ `3e14318` (Matter 1.7) and ESP-IDF **v6.0.3**, in both variants (1.73 MB, 88 % of the OTA partition).

## Setup, build & flash
As in [version 1](../../ledstrip/firmware/README.md), but run `idf.py` in `ledstrip2/firmware`.

Differences from version 1: product ID **0x8002**, serial numbers `LK2-001…`, OTA image `build/ledstrip2-ota.bin`, hardware version 2. Generate the factory partitions with `factory/gen_factory.sh` in this folder (for the Colour Temperature Light: `DEVICE_TYPE=0x010C factory/gen_factory.sh`). `factory/out/` is git-ignored (passcodes, keys).

**Log:** only over USB since 0.3.11. On battery USB does not work; for a log there, build with `sdkconfig.tp1`, which sends it to test pad TP1 (115200 baud) too:

```
idf.py -B build-tp1 -D SDKCONFIG=build-tp1/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.tp1" build flash
```

Only for bring-up: the Matter task then waits for every character, which makes dimming less smooth. A `sdkconfig` left over from an older version keeps the old console: delete it before building.

## Pin assignment
Changeable via `idf.py menuconfig` → *Fairy light driver (version 2)*.

| GPIO | Function |
|---|---|
| 9 | Button on/off (BOOT): press = on/off at once, hold 10 s = factory reset |
| 10 | Button +: brighter, hold = keeps stepping; switches the strip on |
| 11 | Button −: darker, hold = keeps stepping |
| 12 | Button mode: short = next mode, hold 3 s = charge to 100 % once |
| 8 | INT_N: interrupt of charger and fuel gauge (open drain, 10k pull-up) |
| 2 / 3 | CC1_SENSE / CC2_SENSE (ADC): the USB-C CC lines behind 47 kΩ, Rd 5.1 kΩ on the board |
| 22 / 23 | I2C SDA / SCL, 400 kHz (charger 100 kHz): BQ25628E 0x6A, MAX17260 0x36, MCP4725A1 0x62, NT3H2111 0x55 |
| 13 | NFC_VCC: supply of the NFC tag, high only while `nfc.cpp` writes it at start-up, otherwise high impedance |
| 14 | LED_EN: LED converter TPS63802 (and its forced PWM mode), current-sense amplifier INA190, supply of the H-bridge DRV8837 |
| 5 / 0 | HB_A / HB_B: H-bridge direction A (OUT_A → OUT_B) / direction B |
| 1 | LED_ISENSE (ADC): strip current, 1.25 V/A |
| 4 | VLED_SENSE (ADC): strip voltage × 470/1470 |
| 24 | UART0 TX (test pad TP1): boot messages of the chip, the log only with `sdkconfig.tp1` (see below); UART RX is not connected (GPIO23 is the I2C clock) |

## Documentation
- [Firmware behaviour](../docs/behaviour.md): current regulation, strip detection, charging, battery
- [Supported strips](../docs/supported-strips.md)
- [Bring-up](../docs/bring-up.md)
- From version 1: [commissioning](../../ledstrip/docs/commissioning.md), [OTA updates](../../ledstrip/docs/ota-and-releases.md), [debugging](../../ledstrip/docs/debugging.md)

## Files
- `main/app_main.cpp`: Matter node, light endpoint (Dimmable or Colour Temperature), attribute and identify callbacks
- `main/light_driver.cpp`: strip task (converter, DAC, current regulation, H-bridge, polarity test, fades), brightness cap, identify effects
- `main/battery.cpp`: measurement task, charging rules, Power Source cluster, brightness cap and deep-discharge protection
- `main/charger.cpp`, `main/gauge.cpp`, `main/usbc.cpp`, `main/i2c_bus.cpp`: BQ25628E, MAX17260, CC lines on the ADC, I2C bus
- `main/button.cpp`: four buttons
- `main/ota.cpp`, `main/diag.cpp`: as in version 1
- `sim/`: runs the polarity test and the regulation on a computer against a simple strip model (usage in `gen.py`)
- `sdkconfig.defaults`: as version 1 (0.2.0), plus product ID 0x8002; `sdkconfig.tp1`: adds the log on test pad TP1
