# Before ordering

[← LED strip version 2](../README.md)

> [!WARNING]
> **Work in progress: do not order this board yet.** The points below are open.

File names are relative to [`../kicad/`](../kicad/).

## Review and checks
1. **The LED stage is untested.** The strip is not measured on purpose: the stage is laid out for the usual
   two-wire strings (up to 5 V, 1 A, either polarity or anti-parallel; [Supported strips](supported-strips.md)), and the full-brightness current is set by eye with the buttons. Converter with DAC/current
   feedback and H-bridge have never run, and the noise requirement is met on paper only; the feedback values and loop gains are first estimates.
2. **Review placement and routing by eye**, above all the switching loops of U2, U4 and U5 (input/output
   capacitors, inductors). No connection is left for hand-routing, but the board is at the limit of what the
   autorouter completes: the placement in `gen_pcb.py` routes, small changes to it have repeatedly left one to
   ten connections open (until 2026-12-19 mostly at the USB-C detector TUSB320 with its 0.4 mm pitch; U7 is a
   two-diode SOT-23 since then).
3. Silkscreen: 46 of 99 references are hidden (counted on the board 2026-12-30): BT1, C1, C2, C4, C5, C7, C8, C13,
   C16, C17, C18, C21, C22, C24, C28, D2, D3, J1, J3, Q1, Q3, Q11, R2, R3, R4, R8, R9, R11, R12, R13, R15, R17,
   R21, R27, R29, R30, TH1, TH2, TP1, TP3, TP5, TP6, TP8, TP9, U4, U11 (the list in earlier versions of this file did not match the board); use the assembly drawing
   (F.Fab). D2 (red) is the left LED at the socket end, D3 (green) the right one (seen from the top, socket end
   down).
4. **The charger was replaced on 2026-12-30** (BQ25628E, placed and routed by script): compare its surroundings with
   TI's layout example in the review of item 2: PMID capacitor C2 (0.9 mm from pin and ground pin), C15 (2.1 mm), VBUS
   capacitor C1 (1.7 mm), bootstrap capacitor C16 (3.4 mm). Its footprint (`generator/own.pretty/Texas_RYK0018A_…`) is
   drawn from the land pattern in TI's datasheet; have someone compare it with the drawing, pin numbers first.
5. Footprints: BSS138 (onsemi case 318: 1 gate, 2 source, 3 drain; recommended pads 0.56 × 0.95 mm, 2.90 mm
   over all, 0.95 mm pitch; board 0.8 × 0.9 mm, 2.9 mm over all) and DMN1019USN (SC-59, Diodes DS36999; pads
   0.05 mm shorter than suggested) were checked against their datasheets on 2026-12-19: pin order and land
   pattern fit. U12 uses KiCad's pattern for TI's DSG package. Check every other footprint against its datasheet
   as done for version 1. The package of U2 (WQFN-HR, 0.4 mm pitch, no exposed pad) has its
   pads under the edge: paste stencil and hot air or a reflow oven, no iron. MAX17260 (U8): the pin table (TDFN) was compared with the datasheet on 2026-12-30 and
   agrees: pin 10 is CSPH, pins 2–5 are not connected.
6. CC lines on the ADC (2026-12-19): the voltage bands (0.25–0.61 V default, 0.70–1.16 V 1.5 A, 1.31–2.04 V 3 A) come from a secondary source and TI's detector thresholds, not from the USB Type-C specification itself. U7 is an ESDA5V3L (two TVS diodes to ground, as in ST's datasheet DocID7058 rev. 5: stand-off 3 V with 2 µA max., 220 pF per line). Check at bring-up with a default, a 1.5 A and a 3 A source, a Power Delivery charger and an empty cell.
7. Sense resistors are not Kelvin-routed as separate nets.
   The side buttons' footprint (`generator/own.pretty/SW_SPST_CK_PTS845_P`) is drawn from the PTS845 data
   sheet (Littelfuse CM.12/12/24, page 2) and not checked against a part. (a) Lead assignment: **confirmed
   2026-12-19** by the circuit diagram in the current data sheet (Littelfuse revision VL 07/24/26, page 1; the
   2024 revision had none): leads 1 and 3 (outer) are joined and form one side of the contact, lead 2 (centre)
   is the other. The footprint has the centre lead as pad 1 (signal) and the outer leads and the bracket as
   pad 2 (GND); on the routed board all four switches have the centre pad on their GPIO net and the rest on GND.
   The new revision's pad layout equals the 2024 one except the peg hole distance (4.25 instead of 4.3 mm; the
   footprint has 4.3 mm, 0.025 mm per side) and dimensions the pegs as 0.45 mm long. The body outline and
   the stem position relative to the peg holes are taken from the Alps SKRTLAE010 drawing (same size and land
   pattern) and were not compared with the new C&K side view; (b) the outer lead pads are 0.15 mm narrower and the
   bracket pads 0.1 mm shorter than drawn, for 0.25 mm between copper and the unplated peg holes (AISLER's
   minimum); (c) the bracket pads end 0.45 mm from the board edge (board rule "copper to edge" 0.45 mm;
   AISLER asks for 0.3 mm), the stem ends 0.1 mm outside the edge: the enclosure's plunger has to reach in;
   (d) no strength figure in the data sheet; the enclosure must guide the plunger and limit its travel.
8. **NFC is unverified:** (a) whether the tag's unpowered supply pin loads the I2C bus (not in the datasheet;
   if it does, hold GPIO13 high permanently: 195 µA typ.); (b) coil tuning: 2.1 µH with the chip's 50 pF and
   C28 = 15 pF is calculated, the cell and the copper planes detune it, trim C28 in the enclosure; (c) the coil
   needs its ferrite between winding and board/cell, check which face of the Molex part carries the adhesive
   and where it can sit in the enclosure (wires to TP8/TP9 as short as possible, twisted); (d) whether Apple
   Home offers pairing from an NFC tag; (e) FD and VOUT of the tag are not connected. The tag makes the pairing
   code readable by anyone who can touch the device, like a printed QR code.
9. Left below target ([Supply paths](board-design.md#supply-paths)): the strip output legs
   have 33 and 27 mΩ (36 and 28 mΩ if AISLER's inner copper is 18 µm instead of 35 µm); U5's pin exits are 0.2 mm.
   `../open.md`.

## Parts
99 parts on the board (90 to buy, 9 test points and coil pads), `BOM.csv` from
`generator/gen_bom.py`. Parts come from **DigiKey**: `order_list.csv` has an order code for every line, read on
digikey.de on 2026-12-17 (NFC parts on 2026-12-18; about €44 of parts per board, about €193 for 3 boards with spares, recalculated 2026-12-29; the ESDA5V3L (U7) was read there on 2026-12-19: 225,151 in stock, €0.38; the two NFC passives C28/R30 have unchecked order codes). Open there:

- Changed 2026-12-30: U2 BQ25628ERYKR (4,135 in stock, €3.45) and RS2 WSL0805R0250FEA18 (34,442) were read at
  DigiKey that day. The order codes of L1 (354 in stock under its reel code), R4 and U10 follow DigiKey's pattern and
  were not read: check them in the cart.
- L1 is the CODACA CSEB0420H-1R0M (1 µH, 11.5 mΩ, 11.7 A saturation) on the Coilcraft XAL4020 land pattern: the XAL is
  no longer carried by DigiKey. Its terminals (0.88 × 3.5 mm, 1.6 mm gap, from the datasheet) land on the pads
  (0.98 × 3.4 mm, 2.37 mm apart); the body may be 4.5 mm, 0.1 mm over the courtyard on each side.
- The order codes of the 5.1 kΩ, 47 kΩ and 10 nF parts added on 2026-12-19 were found on digikey.de that day
  (stock not read). The codes of R9 (23.7 kΩ) and R23 (470 kΩ) follow Yageo's pattern and were not read there.
- U12 (DRV8837DSGR, added 2026-12-29): the order code comes from a web search, not from digikey.de, and the stock
  figures found contradict each other (0, expected 2027-01-21, against 6,541). Read it before ordering. TI lists
  the DRV8212P in the same package (DSG) as pin-compatible, but it is **no good substitute:** its datasheet lists 6 mA
  typical supply current from VLED (DRV8837: 0.04 mA), about 5 % of the draw at 100 mA strip current.
- Temperature (ratings read from datasheets or DigiKey on 2026-12-18): all ICs, connectors, inductors, LEDs and
  the cell holder are rated to −40 °C or colder; the reset button (TL3342) to −20…+70 °C. The
  cell sets the real limit: discharge down to −10 °C (Samsung 35E) or −20 °C (Panasonic NCR18650B), charging
  only at 0–45 °C (the charger's TS window with TH1 blocks it outside). The bare board is not protected against
  moisture: outdoors it needs a sealed enclosure.
- U5 (TPS62840DLCR) had 0 stock on that day; 1162 pieces are expected on 2027-01-04.
- U1 (ESP32-H2-MINI-1-H4S): only 71 in stock.
- L3 (Murata DFE201612E, 2.0 × 1.6 mm) sits on a generic 0805 land pattern (pads 0.875 × 1.2 mm): solderable, but
  the library's `L_Murata_DFE201610P` pattern is the better fit at the next regeneration.
- F1 carries at most about 1.8 A (charge current 1.72 A; a strip at 1 A and 4.5 V needs about 1.7 A from a cell
  at 3.0 V), 45 % of its 4 A rating.
