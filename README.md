# esp

[![LED strip firmware](https://github.com/markusheiden/esp/actions/workflows/ledstrip-firmware.yml/badge.svg)](https://github.com/markusheiden/esp/actions/workflows/ledstrip-firmware.yml)

Open hardware and firmware projects with the ESP32. At the moment there is one: a rechargeable [Matter](https://csa-iot.org/all-solutions/matter/) driver that puts ordinary LED fairy lights into Apple Home.

## LED strip

Battery-powered fairy lights usually come with a box for three AA cells and a switch you have to reach. This board replaces the box:

- **Switch and dim from Apple Home**, over Thread, without Wi-Fi or a cloud service
- **Rechargeable** over USB-C, with an 18650 cell instead of disposable batteries
- **Made for standby:** the board sleeps between radio polls and still answers within about half a second
- **Complete:** board, firmware and a 3D-printable case are all in this repository

There are two versions. **To build one, use version 1.**

| | [Version 1](ledstrip/README.md) | [Version 2](ledstrip2/README.md) |
|---|---|---|
| **Status** | ✅ Built and running | 🚧 **Work in progress**, never built |
| **Lights** | 4.5 V fairy lights | almost any two-wire LED fairy lights |
| **Output** | fixed 4.5 V, dimmed by PWM | regulated current, up to 1 A |
| **Charging** | about 590 mA | up to 1.75 A, lights run from USB meanwhile |
| **Extras** | one button | four buttons, fuel gauge, NFC tag for pairing |
| **Board** | <a href="ledstrip/README.md"><img src="ledstrip/kicad/preview_pcb.png" height="360" alt="Version 1 board, both sides"></a> | <a href="ledstrip2/README.md"><img src="ledstrip2/kicad/preview_pcb.png" height="360" alt="Version 2 board, top and bottom"></a> |

## Getting started

You need a Thread border router (for example a HomePod mini), a protected 18650 cell and some practice in soldering fine-pitch SMD parts. The [version 1 README](ledstrip/README.md#what-you-need) has the full list and leads through the steps:

1. [Order and assemble the board](ledstrip/docs/ordering.md)
2. [Build and flash the firmware](ledstrip/firmware/README.md)
3. [Create the pairing code and add the board to Apple Home](ledstrip/docs/commissioning.md)
4. [Print the case](ledstrip/case/README.md) (optional)

> [!CAUTION]
> This is an uncertified hobby project that charges a lithium-ion cell. Build and use it at your own risk.

## Repository layout

| Folder | Content |
|---|---|
| [`ledstrip/`](ledstrip/) | Version 1 |
| [`ledstrip2/`](ledstrip2/) | Version 2, work in progress |

Both are organised the same way: `firmware/` (ESP-IDF and esp-matter), `kicad/` (schematic, board, parts), `case/` (3D-printable case) and `docs/` (details).

## Help

Questions, problems or ideas? Please [open an issue](https://github.com/markusheiden/esp/issues). The project is maintained by [Markus Heiden](https://github.com/markusheiden).

## License

| Part | License |
|---|---|
| **Software:** all code and scripts, i.e. `firmware/`, the scripts in `kicad/generator/` and `case/case.py` of both versions, and everything else that is not hardware, such as the documentation | [Apache License 2.0](LICENSE-APACHE) (`Apache-2.0`) |
| **Hardware:** the board designs in `kicad/` of both versions (all KiCad files, parts lists, board images and manufacturing data) and the case designs in `case/` (STL files and images) | [CERN Open Hardware Licence v2 – Permissive](LICENSE-CERN-OHL-P) (`CERN-OHL-P-2.0`) |

Copyright 2026 Markus Heiden.

Source location: https://github.com/markusheiden/esp

Third-party components keep their own licenses: ESP-IDF, esp-matter and the components they download, and the
symbols and footprints taken from the [KiCad](https://www.kicad.org/libraries/license/) and
[Espressif](https://github.com/espressif/kicad-libraries/blob/main/LICENSE.md) libraries (CC-BY-SA 4.0 with an exception for designs that use them).
