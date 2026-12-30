# LED strip board, version 2 (work in progress)

> [!WARNING]
> **Work in progress: not ready to order.** The board passes KiCad's checks, but nothing has been built or measured, and nobody has reviewed the automatic placement and routing. Manufacturing data is left out on purpose. See [Before ordering](../docs/before-ordering.md).

KiCad 10 project of the [version 2 board](../README.md): ESP32-H2, one 18650 cell, USB-C charging and a current-regulated LED output. 4 layers, 23 × 99.0 mm, 99 parts.

<img src="preview_schematic.png" width="800" alt="Schematic">

## Contents
- `ledstrip2.kicad_pro / .kicad_sch / .kicad_pcb`: project. The design rules are in `ledstrip2.kicad_pro`, so keep it next to every copy of the board
- `Ledstrip2.kicad_sym`, `Ledstrip2.pretty/`: project libraries
- `BOM.csv`: bill of materials
- `order_list.csv`: DigiKey order codes
- `generator/`: scripts that create the schematic, the board and the BOM
- `generator/fab.sh` writes the manufacturing data once the review is done; a test run produced Gerber files for all 4 layers, drill files and positions
- `preview_pcb.png`, `preview_schematic.png`

## Circuit
| Block | Parts |
|---|---|
| MCU | ESP32-H2-MINI-1-H4S (U1), antenna over the top edge |
| USB-C | GCT USB4105 (J1), ESD protection U6 and U7, 5 V / 3 A without Power Delivery |
| Charger and power path | TI BQ25628E (U2) |
| Fuel gauge | ADI MAX17260 (U8) |
| Cell | protected 18650 in an MPD BH-18650-PC holder, 4 A fuse, reverse-polarity FET, ABLIC S-8261 protection |
| 3.3 V | TI TPS62840 (U5) |
| LED supply | TI TPS63802 buck-boost (U4), set by an MCP4725 DAC (U9), current sensed by an INA190A2 (U10) |
| Output | TI DRV8837 H-bridge (U12), strip connector J3 |
| NFC | NXP NT3H2111 tag (U11) with a stick-on coil |
| Controls | on/off, +, −, mode on the left edge, reset button, two charge LEDs |

The GPIOs are listed in the [firmware README](../firmware/README.md#pin-assignment).

## Documentation
- [Board design](../docs/board-design.md): parts in detail, layout, copper paths, history
- [Before ordering](../docs/before-ordering.md): open checks and parts
- [Open issues](../open.md)
- [Requirements and design decisions](../requirements.md)

## Regenerating
`generator/design.py` is the single source of truth. Tools as in version 1 (kiutils in a venv, KiCad's footprint
library, Espressif symbols via `$LEDSTRIP_ESP_SYM`, Freerouting 2.6.0 with Java 21+):

```
python gen_sch.py <dir>/ledstrip2.kicad_sch
python gen_pcb.py <dir> [check]
python verify.py <dir>
python gen_bom.py ../BOM.csv
```

Then follow the routing steps in `route/dsn_ses.py` (route first, place the references afterwards) and run
`route/current_paths.py ledstrip2.kicad_pcb` with KiCad's Python. Generate into a test directory, check, then copy. **The routing
exists only in `ledstrip2.kicad_pcb`**; regenerating the board discards it, and Freerouting is not deterministic.
Run DRC with `--schematic-parity` in a folder that holds the schematic under the same name as the board,
otherwise the parity check silently compares against nothing.
