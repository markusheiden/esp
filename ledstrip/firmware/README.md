# LED strip firmware

[![Firmware build](https://github.com/markusheiden/esp/actions/workflows/ledstrip-firmware.yml/badge.svg)](https://github.com/markusheiden/esp/actions/workflows/ledstrip-firmware.yml)

Matter over Thread firmware for the [version 1 board](../README.md) (ESP32-H2). The device is a **Dimmable Light** with a **Power Source** cluster (rechargeable battery) and runs as a Matter ICD, i.e. a sleepy end device.

Built with esp-matter `main` @ `3e14318` (2026-12-29, Matter 1.7) and ESP-IDF **v6.0.3**.

## Setup (one-time)
Locally under `~/esp` (next to a possibly existing ESP-IDF 5.5.x):
```bash
cd ~/esp
git clone --depth 1 --branch v6.0.3 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git esp-idf-v6.0.3
cd esp-idf-v6.0.3 && ./install.sh esp32h2 && cd ..

git clone https://github.com/espressif/esp-matter.git && cd esp-matter
git checkout 3e14318            # or newer; then check the required IDF version in the README
git submodule update --init --depth 1
cd connectedhomeip/connectedhomeip && ./scripts/checkout_submodules.py --platform esp32 linux --shallow && cd ../..
./install.sh
```
`install.sh` also builds the host tools chip-tool and chip-cert into `connectedhomeip/connectedhomeip/out/host`. The firmware itself does not need them; skip them with `./install.sh --no-host-tool`.

## Build & flash
```bash
. ~/esp/esp-idf-v6.0.3/export.sh && . ~/esp/esp-matter/export.sh
# put gn from esp-matter before a gn possibly installed via Homebrew (Homebrew gn is x86_64; without Rosetta the CMake configuration fails otherwise)
export PATH="$ESP_MATTER_PATH/connectedhomeip/connectedhomeip/.environment/cipd/packages/pigweed:$PATH"
cd ledstrip/firmware
idf.py set-target esp32h2      # first time only
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor     # USB-C directly (USB-Serial-JTAG of the H2)
```
If the chip does not enter download mode: hold BOOT, press RESET briefly, release BOOT.

The app is about 1.72 MB, which is 88 % of the OTA partition (1.875 MB) at log level INFO.

> [!IMPORTANT]
> Each board also needs its own factory partition with the pairing code, flashed once. Without it, the board cannot be paired. See [Factory data and commissioning](../docs/commissioning.md).

## Pin assignment
Changeable via `idf.py menuconfig` → *Fairy light driver*.

| GPIO | Function |
|---|---|
| 10 | LED_PWM → gate Q2 (AO3400), 23.4 kHz, 10 bit plus 4 bit dithering, quadratic brightness curve, capped at `LK_MAX_DUTY_PCT` |
| 11 | BOOST_EN → TPS61023 EN |
| 1 | VBAT_SENSE (Vbat/2, ADC1) |
| 4 | VBUS_SENSE (Vbus/2, ADC1) → USB present |
| 12 | CHG_STAT ← MCP73833 STAT1 via Schottky (low = charging), pull-up only while USB is present |
| 5 | DONE_STAT ← MCP73833 STAT2 via Schottky (low = full); both high with USB = standby or temperature/timer fault. With the rework for permanent USB: → THERM (low = charging paused) |
| 9 | Button: press = on/off, hold 10 s = factory reset |

## Documentation
- [Firmware behaviour](../docs/behaviour.md): dimming, sleep, battery limits, USB
- [Factory data and commissioning](../docs/commissioning.md)
- [OTA updates and releases](../docs/ota-and-releases.md)
- [Debugging and power measurement](../docs/debugging.md)
- [Permanent USB](../docs/permanent-usb.md): optional rework

## Files
- `main/app_main.cpp`: Matter node, Dimmable Light endpoint, attribute and identify callbacks
- `main/light_driver.cpp`: boost and PWM with switch-on sequence, fades, PWM in light sleep, brightness cap, identify effects
- `main/battery.cpp`: ADC, Power Source cluster, remaining runtime, brightness cap and deep-discharge protection
- `main/battery_model.h`: current model, learning of the chain and base current from the discharge
- `sim/`: runs the real `battery.cpp` and `light_driver.cpp` on a computer against a simulated board (cell, charger, strip, user, restarts) and checks what they learn and report (runtime, charge level) and when they dim or switch off. `sim/run.sh`, about 40 s; run it after every change to these files (the CI does it too)
- `main/ota.cpp`: confirmation or rollback after an OTA update
- `main/button.cpp`: button (on/off, factory reset)
- `main/diag.cpp`: reset reasons, Thread detaches and previous uptime in RTC memory, printed at startup
- `sdkconfig.defaults`: H2, Thread MTD, light sleep, ICD parameters, VID/PID, OTA image, rollback
- `factory/gen_factory.sh`: creates the factory partitions
