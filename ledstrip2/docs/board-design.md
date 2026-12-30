# Board design

[← LED strip version 2](../README.md)

> [!WARNING]
> **Work in progress.** Nothing described here has been built or has run on hardware yet.

Placement, routing, measured copper paths and the history of the board in [`../kicad/`](../kicad/). File names are relative to `kicad/`.

## Changes
**Routed again on 2026-12-19 (evening):** board and schematic agree again. Since the board before: no TUSB320
(pull-downs on the CC lines read by the ESP's ADC, U7 is a two-diode TVS ESDA5V3L), strip output for 1 A
(R9 23.7 kΩ, R23 470 kΩ, wide output tracks), thermistors on the bottom side under the holder, both mounting
holes of the holder back, charger capacitors at the charger's pins, USB data lines side by side. What the
run did not reach is listed in `../open.md`.

**2026-12-20 (owner request): USB-C socket J1 and strip connector J3 on the bottom side, board 1.5 mm longer
(23 × 99.0 mm).** Done by script on the routed board, not by a new routing run; details in *Layout*.

**2026-12-29: board changes for silent operation and the USB-C port, by script on the routed board:** the
discrete H-bridge is replaced by a DRV8837 (U12), the LED converter runs in forced PWM while the strip is on,
the USB ESD array no longer connects to VBUS, and four capacitors sit at their pins. Details in *Layout*.

**2026-12-30: charger BQ25628E, smaller sense resistor, by script on the routed board:** less loss in standby and
at full load. Details in *Layout*.

## Parts by function
| Block | Parts |
| --- | --- |
| MCU | ESP32-H2-MINI-1-H4S (U1), antenna overhangs the top edge |
| USB-C in | GCT USB4105 (J1), USBLC6-2SC6 on the data lines (U6, its VBUS pin 5 open since 2026-12-29, see *Layout*), two TVS diodes ESDA5V3L on the CC lines (U7), Rd 5.1 kΩ on CC1/CC2 (R1, R2), each CC line through 47 kΩ/10 nF (R3/C13, R31/C14) to an ADC pin (GPIO2, GPIO3) |
| Charger / power path | BQ25628E (U2, I2C 0x6A; BQ25895 until 2026-12-30), L1 1 µH, input limit set by firmware from the CC voltage, 2.69 A hardware limit (R4 931 Ω; 2.98 A at most) |
| Charge LEDs | top side at the socket end, 2 mm from the edge, symmetric to the board's centre line (owner request 2026-12-20; on the button edge before): red D2 (left, x 107.8, seen from the top with the socket end down) = charging, green D3 (right, x 115.2) = USB present and charging finished (Q11 inverts the charger's STAT pin); both fed from the charger's REGN, so dark and without drain on battery; alternating at 1 Hz = charger fault |
| Fuel gauge | MAX17260 (U8, I2C 0x36), 10 mΩ high-side sense RS1 |
| Cell | protected 18650 in MPD BH-18650-PC (BT1, bottom side), fuse F1 4 A, reverse-polarity FET Q3, S-8261 + 2 × DMN1019USN (trip ≈ 6 A) |
| 3.3 V | TPS62840 (U5) |
| LED supply | TPS63802 buck-boost (U4), set by MCP4725 DAC (U9, 0x62) and INA190A2 current sense (U10, gain 50, RS2 25 mΩ): VLED = 4.99 V − V(DAC) − 0.383 · V(ISENSE); forced PWM while on (MODE = LED_EN) |
| Output | H-bridge DRV8837 (U12, 1.8 A, 0.28 Ω, supplied from LED_EN so that it draws nothing while the strip is off), strip connector J3 at the bottom edge left of the USB-C socket (owner request 2026-12-18), both on the bottom side since 2026-12-20 |
| NFC | NT3H2111 tag (U11, I2C 0x55) holding the Matter pairing code, supplied from GPIO13 only while the firmware writes it; read by a phone from the field alone. Stick-on coil soldered to the pads TP8/TP9 (2 × 2 mm, right edge at mid-length), tuning parts C28/R30 |
| Controls | on/off (SW1, also BOOT), + (SW3), − (SW4), mode (SW5) on the left edge, 12 mm apart and symmetric to the middle of that edge: C&K PTS845 with pegs, PTS845VM20PSMTR41M (owner request 2026-12-18: sturdier than version 1's Panasonic EVQ-P7C; 4.5 × 3.4 × 3.3 mm, a metal bracket soldered to two pads with two pegs in unplated 0.9 mm holes takes the push force, 2 mm round stem 1.7 mm above the board, 1 million cycles, −40…+90 °C; the stem ends 0.1 mm outside the board edge). Reset SW2 centred between the long edges |

## Layout
- **23 × 99.0 mm** (version 1: 97.5 mm; 1.5 mm added at the socket end on 2026-12-20). 4 layers: F.Cu signals + GND pour, In1.Cu solid GND plane, In2.Cu
  VSYS pour + signals, B.Cu supply tracks, signals and GND pour. All parts on top except the cell holder, the
  two thermistors, the USB-C socket J1 and the strip connector J3. Only
  the USB-C socket, the strip connector, the socket's ESD protection and the CC protection U7 sit beyond the
  holder's plus pin; charger, fuse, reverse-polarity FET and fuel gauge are on the top side "behind" the holder.
- **The USB-C socket is not centred any more:** it sits 5.8 mm right of the middle of the bottom edge, the strip
  connector J3 left of it (2.4 mm between the courtyards; both together need 19.8 of the 23 mm). The enclosure
  needs two openings in that end face, beside the holder (both connectors are on the holder's side). The centred variant (J3 on the right long edge, LEDs beside the socket) exists
  only as the routed board and schematic of commit 48e148c (there with the detector's ADDR pin on 3.3 V = 0x67,
  no NFC); the generator of that commit is already this layout.
- **The holder's two 3.2 mm mounting holes are back** (owner 2026-12-19): `gen_pcb.py` places both by default
  (`LS_HOLES=both|minus|plus|none`); fuse and reverse-polarity FET sit right of the hole near the plus pin. The
  board routed with both (2 of 21 router runs with both holes were complete). Copper that is not ground starts
  1.9 mm (plus-end hole, a VBUS via and track) and 2.1 mm (minus-end hole) from the hole centres: a screw head
  or nut wider than 3.5 mm needs an insulating washer, or use nylon screws.
  MPD's drawing (rev. G, 2024-08-21) shows the holes as optional, for 2-56 screws or eyelets; nothing but the two
  pins protrudes below the base, and it names adhesive or double-sided tape as an alternative.
- **Thermistors on the bottom side** (owner 2026-12-19: the holder's floor is open at the left and right):
  `gen_pcb.py` puts TH1 and TH2 on the bottom, 7 mm beside the cell axis (`TH_SIDE`, `TH1_Y`, `TH2_Y`). The owner
  confirmed the 7 mm on 2026-12-19; the positions along the board are not confirmed and MPD's drawing does not
  show the openings: check on a holder that it sits flat over the parts before ordering. The parts are
  0.8 mm high and must be soldered before the holder; they read the air beside the cell unless a gap filler
  couples them to it.
- Made for **AISLER** 4-layer (35 µm, ENIG; rules read 2026-12-17: track and spacing ≥ 0.125 mm, via drill
  0.25–0.45 mm with ≥ 0.1 mm ring, copper to edge ≥ 0.3 mm, unplated hole to copper ≥ 0.25 mm, plated slots
  ≥ 0.7 mm, silkscreen ≥ 0.15 mm lines and 0.8 mm text). Board rules (`ledstrip2.kicad_pro`): clearance
  0.15 mm, track ≥ 0.2 mm, net class Power 0.6 mm, vias 0.6/0.3 mm (supply vias 1.0/0.45 mm), copper to edge
  0.45 mm.
- **Why not 0.2 mm clearance:** tried on this board. The fuel gauge (U8) has 0.4 mm pin pitch, as had the
  USB-C detector (TUSB320, U7 until 2026-12-19); a 0.2 mm track cannot leave a pin with 0.2 mm to its neighbours, so the router left 38
  connections open. With 0.15 mm pin exits it routed, but then drew 199 track segments at 0.15 mm, which is the
  worse trade. The current sense amplifier's own pads (U10) are 0.15 mm apart in any case.
- Tracks defined by hand and locked before routing (`power_routes` in `generator/route/dsn_ses.py`): on B.Cu
  VBUS socket → charger, charger → sense resistor, sense resistor → reverse-polarity FET, VSYS charger → LED
  converter (1.0 mm), both strip outputs from the bridge to J3 (1.0 mm, 0.7 mm below the last button) and the
  USB data lines (0.2 mm, 0.2 mm apart, along the right edge); on F.Cu the charger's switch node, bootstrap,
  REGN and PMID capacitors, the LED converter's inductor tracks, VLED from the output capacitor to both
  high-side FETs of the former bridge and the cell minus. Everything else by Freerouting 2.6.0 in one pass: 2089 track segments,
  188 vias. After routing, by script: (a) the 3.3 V regulator's VSYS feed, which the router had counted as
  connected through a cut-off piece of the In2.Cu pour, joined with a 0.2 mm track over three layers (33 mm
  long, 0.1 A; replaced later, see the next point); (b) the fuel gauge's sense pin on the charger side taken straight to the pad of RS1 instead of
  to the supply via 0.8 mm before it; (c) two dangling ground stubs on In2.Cu removed.
- **Edited by script after routing, 2026-12-19 (not reproduced by the generator; scripts in the session
  scratchpad only):** (a) Q6's leg of the bridge ground (a 0.2 mm neck on F.Cu at 108.9, 143.5) replaced by
  0.7 mm on F.Cu and 0.8 mm on B.Cu through one via; (b) both strip outputs widened: wider B.Cu runs and jogs
  (0.78–1.8 mm), a 2.0 mm OUT_B strip on In2.Cu between y 146.8 and 161, OUT_A on In2.Cu (1.4–2.3 mm) beside
  the last buttons down to J3, extra vias beside the bridge FETs and two more at each J3 pin; (c) 42 ground
  tracks on In2.Cu removed (x 104.4–104.7 between y 145 and 171, and in y 100–140); the In1.Cu plane and the
  outer pours carry ground there, DRC still finds every ground pad connected; (d) the 33 mm 0.2 mm feed of U5
  replaced by a 0.4 mm F.Cu link of 5.3 mm with two vias between U5's piece of the In2.Cu VSYS pour and the
  main one; CC1_SENSE rerouted around it at 0.2 mm (its new via is off the pad of C13). Every added item was
  checked to keep its net after reload; no footprint moved.
- **J1 and J3 on the bottom side, 2026-12-20 (owner request; by script on the routed board, not reproduced by the
  generator):** both connectors flipped to the bottom and moved 1.5 mm towards the edge, the board edge and the
  four pours 1.5 mm longer. Why: J3 (JST PH, side entry, about 5.5 mm high according to a distributor listing,
  not read in JST's drawing) was the tallest part on top; on the bottom both connectors and their plugs lie
  within the height of the cell holder (about 20 mm), so the top side is now limited by the side buttons
  (3.3 mm) and the enclosure's end wall needs no extra height for the plugs. Without the 1.5 mm J3's pads would
  reach 1.05 mm under the holder's end wall. Copper: VBUS from the 1 mm B.Cu track straight down to both VBUS
  pad pairs on B.Cu (the former F.Cu stubs and one via gone), GND pads to the shield pins on B.Cu, OUT_B straight
  into pin 2 on B.Cu, OUT_A (pin 1, now 2 mm further right because the connector is mirrored) on In2.Cu at
  2.0 mm and five vias into the pad; D+ and D− each with one via inside the VBUS loop to F.Cu and from there into
  U6's lower pins, so the lines now pass through the ESD array (in at pins 1/3, out at 6/4) instead of having it
  as a stub; their former risers on B.Cu/In2.Cu removed; CC1 on In2.Cu, CC2 on F.Cu straight to U7, U6's
  ground with its own via, U6's VBUS reference on In2.Cu at 0.4 mm (removed 2026-12-29). Footprints in the project library (and on
  the board alike): the holder's courtyard ends 0.15 mm beyond its body at the plus end (was 0.75 mm), its
  silkscreen 0.1 mm, its "+" is 1.5 mm high between the two connectors; J3's courtyard ends 0.25 mm behind its
  signal pads (was 0.5 mm). The courtyards then clear by 0.1 mm; **J3's pads start 0.45 mm from the holder's end
  wall**, so J1 and J3 must be soldered before the holder and cannot be reworked with the holder in place.
  References of J1 and J3 hidden. `gen_pcb.py` still describes the 97.5 mm board with both connectors on top and
  writes the old holder footprint; regenerating loses all of this. **The buttons are no longer symmetric to the
  middle of the long edges:** they kept their positions, the middle moved 0.75 mm towards the socket end.
- **Charge LEDs at the socket end, 2026-12-20 (owner request; by script, not reproduced by the generator):** D2,
  D3, R21, R29 and Q11 moved from the button edge to the top side where J1 and J3 were: one row 2 mm from the
  edge, R21 – D2 (red) | D3 (green) – R29 at x 104.5, 107.8 | 115.2, 118.5 (mirrored about x 111.5, anodes
  towards their resistors), Q11 above the green LED. Their old tracks and the branches that led to them removed;
  CHG_STAT, CHG_REGN, LED_CHRG, LED_FULL and LED_FULL_K reconnected by Freerouting with everything else locked
  (only these nets taken over): CHG_REGN runs 22 mm along the left edge on F.Cu, CHG_STAT on In2.Cu. The
  references of the five parts are hidden.
- **Silent operation, USB-C port, capacitors, 2026-12-29 (by script; schematic, BOM, `design.py` and the placement
  list in `gen_pcb.py` agree, the routing exists only in the board file):** (a) the discrete bridge (Q4–Q9, R18,
  R19, R25, R26) removed and U12 (DRV8837, WSON-8 2 × 2 mm) with C29 (VLED) and C30 (LED_EN) put in its place.
  Reason: the P-MOSFET gates were switched off by 10 kΩ, far too slow for more than 20 kHz. (b) U4's MODE pin
  from GND to LED_EN: forced PWM, no bursts at audible rates; R10 holds it low while the strip is off. (c) U6's pin
  5 disconnected from VBUS, its track and vias removed: the ESP's pull-up on D+ would feed about 2.5 V through U6
  into VBUS, and a USB-C port only switches its power on while VBUS is below 0.8 V. Version 1 has this fault and is
  not recognised directly at a MacBook. The array still clamps the data lines: its own diode between pins 5 and 2
  breaks down at 6 V or more at 1 mA (ST DS4260 rev. 7). (d) C21, C22, C24 and C25 moved to their pins; C22 was
  connected through about 17 mm of track although it sat 2.7 mm away; RS1 moved 1 mm down for C21; a VBAT via no
  longer sits in a solder pad. (e) LED_ISENSE rerouted on In2.Cu; both strip outputs start with 3 and 4 vias at U12.
- **Charger and sense resistor, 2026-12-30 (by script; schematic, BOM, `design.py` and the placement list in
  `gen_pcb.py` agree, the routing exists only in the board file):** (a) U2 is the BQ25628E (WQFN-HR 2.5 × 3 mm, 18 pins,
  0.4 mm pitch, no exposed pad; footprint `Texas_RYK0018A` drawn from TI's land pattern) at (112.0, 170.8), turned by
  90°. Its supply pins do not lie where the BQ25895 had them, so L1, C1, C2, C15, C16, C17, R4 and R5 moved around it
  and everything between them was routed again. L1 is 1 µH (TI's value for 1.5 MHz), R4 931 Ω; R5 hangs on the
  charger's TS bias pin instead of REGN. L1 moved up by 0.2 mm to make room for C2. Ground of the charger: two vias
  under the chip. (b) RS2 25 mΩ and U10 INA190A2 on the old footprints. (c) The discharge path widened on the
  occasion: VSYS on B.Cu 1.2–2.8 mm, VBAT_CHG 1.3–2.0 mm, VBAT 1.2–2.0 mm, feeds of U4 on F.Cu 0.8–1.3 mm. The
  copper from the cell to the LED converter has 47 instead of 58 mΩ. (d) References of C1, C2, C16, C17 and R4
  hidden, there is no room for them. 143 added pieces of copper were checked to keep their nets after reload.
- **Checks (kicad-cli 10.0.9, 2026-12-30, with zones refilled):** ERC 0. DRC 0 errors, 0 unconnected, schematic parity 0. Three
  `silk_edge_clearance` warnings (outline of U1 at the top edge, intended) and two `lib_footprint_mismatch` warnings (TH1, TH2: their courtyards are removed on the board because they lie inside the holder's). Two rules are switched off in the
  project file: `npth_inside_courtyard` and `pth_inside_courtyard` (the side buttons' unplated peg holes lie under the
  courtyard of the cell holder on the other side; the pegs are 0.45 mm long according to the data sheet revision of 07/24/26,
  so shorter than the 1.6 mm board). `generator/verify.py` (run on the generated board of 2026-12-30 before routing; it cannot read the routed file): nets of
  schematic and board equal `design.py`. The module pads, GPIO
  numbers and the firmware's pin defaults were compared one by one: they agree.
- **The rules live in `ledstrip2.kicad_pro`** (clearance, net classes, the switched-off check). The generator does
  not write this file: keep it, and copy it next to any working copy of the board.

### Supply paths

`generator/route/current_paths.py` (resistance network of all tracks of the net between the two pads, parallel
copper included; vias count as their plated barrel, 20 µm over the full board thickness, about 1.4 mΩ for a
0.3 mm drill; pads and filled pours count as zero; 35 µm copper on every layer, assumed for AISLER's 4-layer
boards from their community forum, to be confirmed; `--inner-um 18` recounts In1/In2 for 18 µm inner copper):

| Path | Resistance | Loss | Narrowest piece |
| --- | --- | --- | --- |
| VBUS, socket J1 → charger U2 | 17 mΩ | 152 mW at 3 A | 0.20 mm for 0.8 mm (pin exit) |
| Charger U2 → inductor L1 (switch node) | 6 mΩ | 53 mW at 3 A | 0.25 mm for 1.5 mm (pin exit) |
| Inductor L1 → charger (VSYS) | 10 mΩ | 93 mW at 3 A | 0.25 mm for 1.3 mm (pin exit) |
| Charger pin PMID → C2, C15 | 4 and 5 mΩ | ripple only | pin exit |
| Charger U2 → sense resistor RS1 | 16 mΩ | 142 mW at 3 A | 0.25 mm for 1.1 mm (pin exit) |
| RS1 → reverse-polarity FET Q3 | 7 mΩ | 59 mW at 3 A | 0.8 mm |
| Q3 → fuse F1 → cell plus | 1 + 3 mΩ | 38 mW at 3 A | 1.0 mm |
| Cell minus → protection FETs | 2 + 4 mΩ | 55 mW at 3 A | 0.6 mm |
| Charger → LED converter U4 (VSYS) | 25 mΩ | 72 mW at 1.7 A | 0.4 mm |
| Charger → 3.3 V regulator U5 (VSYS) | 41 mΩ (through two pieces of the In2.Cu pour, counted as zero; their narrowest necks are 0.4–0.6 mm wide) | 4 mV at 0.1 A | 0.2 mm for 2.3 mm (U5's pin exits: 0.25 mm pads at 0.5 mm pitch, 0.3 mm does not clear the ground pins) |
| LED converter U4 ↔ inductor L2 | 5.5 mΩ each | 22 mW at 2 A | 0.25 mm for 2.8 mm (pin width) |
| LED converter → H-bridge U12 (VLED) | 9 mΩ | 9 mW at 1 A | 0.4 mm |
| Strip output, H-bridge U12 → J3 | OUT_A 33.1, OUT_B 27.2 mΩ; with 18 µm inner copper 36.3 and 28.0 mΩ | 60 mW for both at 1 A | 0.25 mm at the chip's pins (0.5 mm pitch), below 0.4 mm for about 1.2 mm |
| H-bridge U12 → sense resistor RS2 | 4 mΩ | 4 mW at 1 A | 0.8 mm |
| For comparison: inside U12 (both switches) | 280 mΩ typical, 330 mΩ maximum at 25 °C | 280 mW at 1 A, 3 mW at 100 mA | |

The currents are the worst case of each path (3 A = charger input limit and the charger's supplement mode; the
charge current itself is 1.72 A). Before the script edits of 2026-12-19 the same method gave 39.9–44.6 mΩ per
strip output leg, 14.8 mΩ with a 0.2 mm neck for Q6's bridge ground and 113 mΩ for the feed of U5.

### Distances (measured on the routed board, 2026-12-19, capacitors 2026-12-29, charger 2026-12-30)

| Item | Value |
| --- | --- |
| Charger capacitors to their pins (pad edge to pad edge) | C1 1.7 mm, C2 0.9 mm (its ground side as well), C15 2.1 mm, C16 3.4 mm (both sides), C17 0.7 mm |
| LED converter capacitors | C4 1.2 mm, C5 1.2 mm; ground vias 1.0 mm beside C4, C5 and C12 |
| Other supply capacitors (2026-12-29) | C7 1.3 mm (U5), C21 0.8 mm and C22 1.6 mm (U8), C24 0.8 mm (U9), C25 0.8 mm (U10), C29 0.7 mm and C30 0.6 mm (U12) |
| USB data lines | D+ 94.0 mm (F.Cu 12.5, B.Cu 81.5), D− 91.1 mm (F.Cu 9.4, B.Cu 81.8), 3 vias each, 2.8 mm apart in length (about 18 ps). Socket end (2026-12-20, socket on the bottom side): one via per line inside the VBUS loop to F.Cu, into U6's lower pins, out of its upper pins to the B.Cu pair to the module. Side by side (0.17–0.48 mm) for 83 % of the length; not paired: the socket pads (they interleave) and the F.Cu pieces from the socket into U6 (about 4 mm, D+ passes below D−'s via), and about 2 mm at the module |
| Sense taps | Fuel gauge: both sense pins on own tracks to the pads of RS1. Strip amplifier U10: its input shares 0.85 mm of 1.0 mm track with the bridge current before RS2 (about 0.4 mΩ of 25 mΩ, under 2 %) |
| Holder holes | nearest copper not on ground 1.9 mm (plus end) and 2.0 mm (minus end, the new VSYS via) from the centre; hole radius 1.6 mm |
| Smallest copper spacing / track width | 0.15 mm (rule) / 0.2 mm |
