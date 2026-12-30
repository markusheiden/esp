# LED strip version 1

[← Overview](../README.md)

[![Firmware build](https://github.com/markusheiden/esp/actions/workflows/ledstrip-firmware.yml/badge.svg)](https://github.com/markusheiden/esp/actions/workflows/ledstrip-firmware.yml)

A small battery-powered board that makes ordinary 4.5 V fairy lights (the kind that comes with a 3×AA battery box) a dimmable Matter light for Apple Home.

<img src="kicad/preview_pcb.png" width="300" alt="Both sides of the routed board">

## Features

- **Matter over Thread** with an ESP32-H2: on/off, dimming, battery level and charging state. No Wi-Fi needed.
- **Answers within about half a second** although it sleeps between radio polls to save power.
- **Rechargeable:** one protected 18650 cell, charged over USB-C at about 590 mA.
- **Silent dimming** at 23.4 kHz, with smooth fades.
- **Battery protection:** overcharge, deep discharge, overcurrent, reversed cell and charging temperature. The lights switch off at 10 % charge to keep weeks of standby in reserve.
- **Button on the board:** short press for on/off, 10 s for a factory reset.
- **Firmware updates over Matter** with automatic rollback.

Runtime with a 3500 mAh cell: more than a year in standby (calculated). With the lights on it depends on the strip and the brightness; the firmware learns the strip's current from the discharge and reports the remaining time ([details](docs/behaviour.md#battery-measurement)).

## Status

The hardware works: five boards have been built since December 2026. Pairing with Apple Home, switching, dimming and the battery reading work on real boards.

Not tested on a board yet:

- installing an update over Matter, and the rollback
- standby current
- connecting a running board directly to a USB-C charger (works at a Mac since 0.3.1, [details](docs/behaviour.md#usb))
- the optional [rework for permanent USB power](docs/permanent-usb.md)

## What you need

- A Thread border router, for example a HomePod mini or an Apple TV 4K (2nd generation or newer)
- Fairy lights for 4.5 V without built-in effects
- A **protected** 18650 Li-ion cell with button top, at most 70 mm long
- Fine-pitch SMD soldering (stencil, paste, hot air)

> [!CAUTION]
> This is an uncertified hobby project that charges a lithium-ion cell. Use protected cells only, and insert the cell with its "+" at the "+" of the holder.

## Getting started

1. **Order and assemble** the board: [Ordering and assembly](docs/ordering.md).
2. **Build and flash** the firmware: [Firmware](firmware/README.md).
3. **Create the factory data** for each board and flash it once. Without it, a board cannot be paired: [Factory data and commissioning](docs/commissioning.md).
4. **Add it to Apple Home.** The app warns about an uncertified accessory; choose *Add Anyway*.
5. **Print the case**, if you want one: [Case](case/README.md).

## Repository layout

| Folder | Content |
|---|---|
| [`firmware/`](firmware/) | ESP-IDF and esp-matter firmware |
| [`kicad/`](kicad/) | Schematic, board, bill of materials, manufacturing data |
| [`case/`](case/) | 3D-printable case |
| [`docs/`](docs/) | Detailed documentation |

## Documentation

- [Ordering and assembly](docs/ordering.md): checks before ordering, parts, costs
- [Factory data and commissioning](docs/commissioning.md): pairing codes, Apple Home, further controllers
- [Firmware behaviour](docs/behaviour.md): dimming, sleep, battery limits, USB
- [Permanent USB](docs/permanent-usb.md): optional rework for boards that stay plugged in
- [OTA updates and releases](docs/ota-and-releases.md)
- [Debugging and power measurement](docs/debugging.md)

## Help

Questions or problems? Please [open an issue](https://github.com/markusheiden/esp/issues).

## License

Firmware and scripts under Apache 2.0, board and case under CERN-OHL-P 2.0, see [License](../README.md#license).
