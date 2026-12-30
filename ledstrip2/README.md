# LED strip version 2 (work in progress)

[← Overview](../README.md)

> [!WARNING]
> **Work in progress: please do not build this yet.** No board has been made, the firmware has never run on hardware, and nobody has reviewed the board layout. For a working device, use [version 1](../ledstrip/README.md).

The planned successor to [version 1](../ledstrip/README.md): a battery-powered Matter driver for almost any two-wire LED fairy lights, with regulated current, faster charging and a real fuel gauge.

<img src="kicad/preview_pcb.png" width="300" alt="Top and bottom of the routed version 2 board">

## What changes from version 1

| | [Version 1](../ledstrip/README.md) | Version 2 (planned) |
|---|---|---|
| Output | fixed 4.5 V, dimmed by PWM | regulated current, up to 1 A and about 5 V |
| Lights | 4.5 V, correct polarity | two-wire strings, either way round, also anti-parallel with two colour groups |
| Charging | 590 mA, linear | up to 1.75 A, switching, lights run from USB while charging |
| Battery level | estimated from the voltage | fuel gauge |
| Buttons | on/off | on/off, brighter, darker, mode |
| NFC | – | tag with the pairing code |
| Board | 2 layers, 23 × 97.5 mm | 4 layers, 23 × 99.0 mm |

Which lights should work: [Supported strips](docs/supported-strips.md).

## Status

| Part | State |
|---|---|
| Requirements | [written](requirements.md) |
| Schematic and board | drawn and routed, KiCad's checks pass; **not reviewed, not ordered** |
| Firmware | version 0.3.4 builds; **never run on hardware** |
| Case | designed; **not printed** |

Next steps: work through [Before ordering](docs/before-ordering.md) and the [open issues](open.md), order a first board, then follow the [bring-up](docs/bring-up.md) list.

## Repository layout

| Folder | Content |
|---|---|
| [`firmware/`](firmware/) | ESP-IDF and esp-matter firmware |
| [`kicad/`](kicad/) | Schematic, board, bill of materials |
| [`case/`](case/) | 3D-printable case |
| [`docs/`](docs/) | Detailed documentation |

## Documentation

- [Requirements and design decisions](requirements.md)
- [Open issues](open.md)
- [Before ordering](docs/before-ordering.md): open checks and parts
- [Board design](docs/board-design.md): layout, copper paths, history
- [Firmware behaviour](docs/behaviour.md): current regulation, strip detection, charging, battery
- [Supported strips](docs/supported-strips.md)
- [Bring-up](docs/bring-up.md): first steps with a real board

## Help

Questions or problems? Please [open an issue](https://github.com/markusheiden/esp/issues).

## License

Firmware and scripts under Apache 2.0, board and case under CERN-OHL-P 2.0, see [License](../README.md#license).
