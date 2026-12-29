# esp

ESP32 hardware and firmware projects.

## LED strip

A battery-powered [Matter](https://csa-iot.org/all-solutions/matter/) driver for ordinary LED fairy lights. It replaces the battery box, so the lights can be switched and dimmed from Apple Home over Thread. Board, firmware and case are all in this repository.

| | Status | |
|---|---|---|
| **[Version 1](ledstrip/)** | ✅ Built and running | 4.5 V fairy lights, 18650 cell, USB-C charging |
| **[Version 2](ledstrip2/)** | 🚧 **Work in progress**, never built | Current-regulated output, faster charging, fuel gauge, four buttons, NFC |

## License

| Part | License |
|---|---|
| Software: `ledstrip/firmware/`, `ledstrip/kicad/generator/` and all other code | [Apache License 2.0](LICENSE-APACHE) (`Apache-2.0`) |
| Hardware: KiCad schematic, PCB, symbols, footprints, BOM and fabrication outputs in `ledstrip/kicad/` | [CERN Open Hardware Licence v2 – Permissive](LICENSE-CERN-OHL-P) (`CERN-OHL-P-2.0`) |

Copyright 2026 Markus Heiden.

Source location: https://github.com/markusheiden/esp

Third-party components (ESP-IDF, components in `managed_components/`, KiCad library parts)
keep their own licenses.
