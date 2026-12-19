# Open issues of LED strip version 2

As of 2026-12-19, from the review of the routed board (23 × 97.5 mm), the firmware and the datasheets. The board is a
first prototype: nothing is built and the firmware has never run on hardware. The order-related list in
`kicad/README.md`, *Before ordering*, stays valid; this file holds what the review added. Figures marked "estimate"
are not measured or simulated. Fixed items are removed from this file; the four documentation errors
found in the review were corrected on 2026-12-19.

## Next routing run (deferred until the owner asks for it)

Routing is fragile (1 of 12 and 1 of 16 runs complete), so these belong into one run.

| # | Issue | Evidence | Proposed change |
| --- | --- | --- | --- |
| 1 | **USB data lines are not a pair** (owner requirement 2026-12-19) | D+ 103.6 mm on F.Cu/In2.Cu, D− 99.1 mm on F.Cu/B.Cu, spacing 0.16–4.35 mm. Works at full speed (mismatch about 30 ps), but is not what `requirements.md` asks for | Route D+ and D− next to each other on the same layers, with the same vias and constant spacing, before the other nets |
| 2 | **Charger input capacitors too far from U2** | C2 is 4.8 mm and C15 9.6 mm from the PMID pin; their connections contain 1.6 mm and 7.2 mm of 0.2 mm track; ground return 8.9–10.9 mm. They carry about 1.2 A RMS ripple at 3 A input (estimate). TI's first layout rule: directly at the PMID and GND pins | Place both at the pins, wide copper, ground vias beside them |
| 3 | **Thermistors read the board, not the cell** | TH1/TH2 sit on the top side 8 mm from the charger; the cell is on the bottom. While charging at 1.75 A the charger dissipates about 0.7 W, so the reading is 10–15 K above the cell (estimate) and charging will pause at 30–35 °C ambient. The 0 °C start check is right; a charge already running while the cell cools below 0 °C slips through | Owner 2026-12-19: on the bottom side in the holder's floor openings. In `gen_pcb.py` (TH1 right, TH2 left, 7 mm beside the cell axis), **positions assumed: the openings have to be measured on a holder first** |
| 4 | **Thin feed to the LED converter** | VSYS U2 → U4: 62 mΩ, 0.2 mm for 26.6 mm on B.Cu. Not covered by the 4 A fuse or the 6 A protection; only the firmware limit protects it. About +40 K at 1.5 A (rule of thumb). **Mandatory for 1 A** (up to 1.7 A here) | Net class width (0.6 mm) along the whole path |
| 5 | **Thin strip output legs** | OUT_A 70/108 mΩ (0.2 mm for 18–28 mm, partly on In2.Cu), OUT_B 85/84 mΩ. Reason for the 500 mA limit of this board; loss about 1 % at 100 mA, 7 % at 0.5 A. **Mandatory for 1 A** (owner 2026-12-19; schematic and firmware default are 1 A already) | At least 0.5 mm along each leg, target below 30 mΩ per leg |
| 6 | **Neck in the cell minus path** | BAT_N: 0.2 mm for 1.9 mm at (112.1, 115.0), 5.0 mΩ in total | Widen |
| 7 | **Fuel gauge sense tap** | CSPH taps 1.4 mm down the power track behind RS1 instead of at its pad: about 0.45 mΩ extra, current reads 4–5 % high. Percentage is unaffected | Own track from the RS1 pad |
| 8 | **Strip sense amplifier ground reference** | U10 IN− references ground 7 mm from RS2; error of a few percent at most. Its supply capacitor C25 is 11 mm away | Kelvin connection to the RS2 pad, C25 at U10 |
| 9 | **Ground vias of the LED converter** | Nearest ground via to U4 pin 8, C4, C5 and C12 is 7.2–7.9 mm away; they connect through the top pour only | Vias beside the capacitors' ground pads |
| 10 | **Other capacitors far from their pins** | C21 (U8) 5.3 mm | Closer |
| 11 | **Holder mounting holes back** (owner 2026-12-19, "if possible") | `gen_pcb.py` places both (`LS_HOLES=both`, fuse and FET right of the plus-end hole); all variants place without overlaps, none is routed. With both holes and the detector chip the board did not route on 2026-12-17 | Try `both`, then `minus`, then `none` |

### Decided 2026-12-19, waiting for the routing run

12. **TUSB320 replaced by resistors and the ESP's ADC.** Done in the schematic, `design.py`, BOM, order list and
    firmware (`usbc.cpp`); the routed board still has the old circuit and fails schematic parity for U7, R1–R3,
    R31, C13, C14 and Q10. The new placement in `gen_pcb.py` generates without overlaps but is not routed. U7
    (two TVS diodes ESDA5V3L on the CC lines) and R1/R2 belong close to the socket, C13/C14 close to the module.
13. **Strip output for 1 A.** R9 23.7 kΩ and R23 470 kΩ (droop 0.48 V/A instead of 1.03 V/A: 4.5 V at 1 A),
    firmware constants and `LK_STRIP_LIMIT_MA` default 1000 follow the schematic. On the board routed before,
    build with `LK_STRIP_LIMIT_MA=500` and, if R9/R23 are populated with the old values, the old constants.
    Checked on paper only: converter current limit 4 A min. in boost mode against about 2.2 A peak, RS2 50 mW,
    a short at the 1.8 V probe step now draws about 2.6 A for a few milliseconds. L2's saturation current was
    not looked up again.

## Firmware

Fixed on 2026-12-19 (builds, never run): lowest strip voltage 1.8 V instead of 1.72 V; the converter stays off if
the DAC does not accept its setting; the NFC tag's supply is switched on with the I2C bus locked for 3 ms (NXP
errata: no traffic and ignore pulses for 1 ms). Still open:

1. **ESP stays awake while the strip is lit.** The power-management lock and the fixed CPU frequency cost 6–13 mA
   (module datasheet; the firmware assumes 15 mA), 7–15 % of the draw at 100 mA strip current: the largest
   avoidable loss. `LK_CPU_MIN_FREQ_MHZ=32` lets the clock drop to 32 MHz (3–7 mA idle) and moves the H-bridge
   timer to the crystal clock. It is **off by default**: Thread timing, ADC and I2C at the changing clock are not
   tried. Switch it on at bring-up and measure. Light sleep between regulation ticks would save more and is not
   written.
2. **DAC after power-on.** The MCP4725 starts from its EEPROM, factory value mid-scale and not powered down
   (datasheet table 5-3): about 0.2 mA until the firmware's first write. If that write fails, it stays. Writing
   "power-down" into the EEPROM once would remove this; not done.

## Needs a part or a built board

1. **Side buttons (PTS845):** the lead assignment is confirmed by the data sheet's circuit diagram (revision
   07/24/26: outer leads common, centre lead the contact, as on the board). Left for a part in hand: body outline
   and stem position, which were taken from the Alps drawing of the same land pattern.
2. **Two-colour anti-parallel strips.** One output voltage serves both halves; with 0.2 V difference in forward
   voltage the lower half takes most of the current. The firmware regulates the average only.
3. **Regulation loop.** Stable on paper (gain 0.25–0.5 per step; integrator gain halved together with the
   droop on 2026-12-19), never run. Nothing was run at 1 A.
4. **ESP current** while lit and in standby. Standby without the ESP: 41 µA typical, 73 µA at datasheet maximums.
   Thread polling adds an estimated 0.2–0.6 mA and dominates; the version 1 measurement is still missing.
5. **NFC:** coil tuning (C28/R30), the length of the start-up pulse on the bus (3 ms lock assumed), bus loading of
   the unpowered tag (the datasheet is silent; an NXP forum reply says it draws nothing), and whether Apple Home
   pairs from the tag.
6. **Thermistors under the holder** (issue 3): where the floor openings are, whether the holder sits flat over
   the parts, and how far the reading lags the cell; then the charger's behaviour at the hot threshold.
7. **CC readout:** thresholds with a default, a 1.5 A and a 3 A source, behaviour with a Power Delivery charger
   (message bursts on CC), and an empty cell.
8. **Antenna range** with the cell 10 mm below the module's keep-out. Espressif's layout guide gives no distance
   for the base board (the figure with the keep-out has no numbers in the text); it asks for the antenna outside
   the board (done), 15 mm free space in the enclosure in all directions, and a range test of the finished product.

## Not checked

- The USB-C voltage bands of the CC readout against the specification itself (tables 4-23 to 4-25). A secondary
  source gives the same bands, and TI's detector thresholds (0.15–0.25 V, 0.61–0.70 V, 1.16–1.31 V) lie in the
  gaps between them.

## Alternatives looked at (DigiKey US, quantity 1, 2026-12-19)

| Part | Price, stock | Result |
| --- | --- | --- |
| TPS631000DRLR instead of TPS63802 | $2.20, 13,976 | Saves about €1; same 0.5 V feedback, 1.5 A, 0.5 µA off. Worth a look in the next revision |
| BQ25622RYKR instead of BQ25895 | $3.26, none (restock February 2027) | Only gain is about 30 µA standby. Dropped |
| DRV8212DRLR instead of the discrete bridge | $1.04, 5,590 | Saves about €1.50 and 9 parts, costs 1–4 % efficiency (280 mΩ). Not recommended |
