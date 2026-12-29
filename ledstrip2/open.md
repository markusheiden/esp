# Open issues of LED strip version 2

As of 2026-12-20, from the review of the routed board (23 × 99.0 mm since 2026-12-20, J1 and J3 on the bottom side), the firmware and the datasheets. The board is a
first prototype: nothing is built and the firmware has never run on hardware. The order-related list in
`kicad/README.md`, *Before ordering*, stays valid; this file holds what the review added. Figures marked "estimate"
are not measured or simulated. Fixed items are removed from this file; the four documentation errors
found in the review were corrected on 2026-12-19.

## Board, after the routing run of 2026-12-19

The board was routed again with the new circuit (no TUSB320, 1 A output, thermistors under the holder, both
holder holes): DRC 0 errors, 0 unconnected, schematic parity 0. 2 of 21 router runs with both holes were
complete, so routing stays fragile; whatever is changed below is best done by hand in KiCad.
Measured values: `kicad/README.md`, *Supply paths* and *Distances*.

Done in this run (removed from the list): charger capacitors at the PMID pin (C2 1.2 mm, C15 2.9 mm), thermistors
on the bottom side, wide VSYS feed to the LED converter (25 mΩ, at least 0.4 mm; was 62 mΩ), wide VLED to the
bridge (7–11 mΩ, at least 0.4 mm), neck in the cell minus path (now 0.6 mm and wider), ground vias 1.0 mm beside
C4/C5/C12, fuel gauge sense pins on own tracks to the pads of RS1, holder mounting holes, CC circuit on the board;
by script after routing: bridge ground of Q6 at least 0.6 mm (was a 0.2 mm neck on F.Cu, not In2.Cu as noted
before; now 14 mΩ), strip output legs widened (see 2), feed of U5 shortened (see 3).

| # | Issue | Evidence | Proposed change |
| --- | --- | --- | --- |
| 1 | **USB data lines: socket end** (owner requirement 2026-12-19) | Socket on the bottom side since 2026-12-20: one via per line to F.Cu and through U6 (flow-through), 3 vias each, D+ 94.0 mm, D− 91.1 mm, 2.8 mm apart in length; side by side for 83 % (85 % before the move), apart at the socket pads, for about 4 mm on F.Cu between the socket and U6 and at the module | Accept (full-speed USB, 12 Mbit/s) |
| 2 | **Strip output legs at the review's target only with 35 µm inner copper** | Widened by script 2026-12-19, end at J3 redone 2026-12-20 (J3 on the bottom, mirrored): OUT_A 28.7/28.8 mΩ, OUT_B 27.0/25.6 mΩ (were 39.9–44.6 mΩ before widening, same method with via barrels); with 18 µm inner copper OUT_A 32.0/32.1, OUT_B 27.7/26.4 mΩ. Part of the copper is on In2.Cu. Loss over both legs about 56 mW at 1 A | Confirm AISLER's inner copper (35 µm according to their community forum; not read on their own stack-up page) |
| 3 | **Feed of the 3.3 V regulator** | Replaced by script 2026-12-19: 0.4 mm F.Cu link of 5.3 mm between U5's piece of the In2.Cu VSYS pour and the main one; 41 mΩ with the pours counted as zero (their necks are 0.4–0.6 mm wide). Left: 0.2 mm for 2.3 mm at U5's own pins (0.5 mm pitch, 0.3 mm does not clear the ground pins). 4 mV at 0.1 A | Accept |
| 4 | **Strip sense amplifier** | U10's input shares 0.85 mm of track with the bridge current (under 1 % error); C25 is 4.5 mm from U10 (was 11 mm) | Accept |
| 5 | **Other capacitors far from their pins** | C21 (U8) 4.3 mm, C24 (U9) 3.3 mm, C22 (U8) 2.7 mm | Closer |
| 6 | **Pin exits of the charger** | 0.25 mm for 1.5–2.8 mm at the QFN pins (pin width) on VBUS, SW, PMID and BAT; largest loss 177 mW at 3 A on charger → RS1 (20 mΩ) | Accept (pin pitch), or copper areas instead of tracks by hand |
| 7 | **Thermistor positions along the board** | 7 mm beside the cell axis confirmed by the owner; TH1 at 70 mm and TH2 at 76 mm from the top edge are not confirmed, and MPD's drawing does not show the floor openings | Check on a holder before ordering |
| 8 | **Holder screws** | Copper that is not ground starts 1.9 mm (plus end: VBUS via and track) and 2.0 mm (minus end: VSYS via) from the hole centres, under solder mask | Nylon screws or insulating washers; or no screws (the holder is held by its pins) |
| 9 | **Reference texts** | 50 of 106 references are shown on the silkscreen; the rest are hidden (J1, J3 and the five charge LED parts on purpose since they moved, 2026-12-20) | Assemble from the position file or the board view |
| 10 | **J1 and J3 on the bottom side, next to the holder** (2026-12-20) | J3's signal pads start 0.45 mm from the end wall of the holder (MPD drawing, body 77.7 mm), the courtyards clear by 0.1 mm after trimming both; J3's height (about 5.5 mm) is from a distributor listing; the buttons are now 0.75 mm off the middle of the long edges | Check on a real holder and J3 that both sit flat; solder J1 and J3 before the holder; confirm the button offset is fine for the enclosure |
| 11 | **Audible noise** (owner requirement 2026-12-28, `requirements.md`, *Technical*) | (a) The H-bridge chops at 500 Hz below 10 % brightness and alternates at 500 Hz at every brightness with anti-parallel strips. It cannot simply run above 20 kHz: the P-MOSFET gates are switched off by 10 kΩ (R25, R26) against 2.5 nF, 28 nC at 4.5 V (DMP1005UFDF datasheet), 25–60 µs (estimate) with a period of at most 50 µs; `LK_STRIP_PWM_HZ` also ends at 2000. (b) U4's MODE pin is on GND: burst frequency below 20 kHz at less than about 20 mA (TPS63802 datasheet, figure 10-4), e.g. a 100 mA strip at 10–20 % current | (a) Faster gate drive for Q4/Q5, then above 20 kHz; current measurement in `light_driver.cpp` (8 samples spread over one period) to be adapted. (b) MODE to LED_EN instead of GND, no extra GPIO; costs efficiency at low current (at 10 mA about 60 % instead of 91 %, figures 10-5 and 10-6, 3.6 V in, 3.3 V out). Both change the board: before ordering |

### Notes on the changes of 2026-12-19

- **TUSB320 replaced by resistors and the ESP's ADC**: schematic, board, BOM, order list and firmware (`usbc.cpp`)
  agree. U7 (two TVS diodes ESDA5V3L on the CC lines) and R1/R2 sit at the socket.
- **Strip output for 1 A.** R9 23.7 kΩ and R23 470 kΩ (droop 0.48 V/A instead of 1.03 V/A: 4.5 V at 1 A),
  firmware constants and `LK_STRIP_LIMIT_MA` default 1000 follow the schematic.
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
