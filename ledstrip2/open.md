# Open issues of LED strip version 2

As of 2026-12-30, from the review of the routed board (23 × 99.0 mm since 2026-12-20, J1 and J3 on the bottom side), the firmware and the datasheets. The board is a
first prototype: nothing is built and the firmware has never run on hardware. The order-related list in
`docs/before-ordering.md` stays valid; this file holds what the review added. Figures marked "estimate"
are not measured or simulated. Fixed items are removed from this file; the four documentation errors
found in the review were corrected on 2026-12-19.

## Board, after the routing run of 2026-12-19

The board was routed again with the new circuit (no TUSB320, 1 A output, thermistors under the holder, both
holder holes): DRC 0 errors, 0 unconnected, schematic parity 0. 2 of 21 router runs with both holes were
complete, so routing stays fragile; whatever is changed below is best done by hand in KiCad.
Measured values: `docs/board-design.md`, *Supply paths* and *Distances*.

Done in this run (removed from the list): charger capacitors at the PMID pin, thermistors
on the bottom side, wide VSYS feed to the LED converter (25 mΩ, at least 0.4 mm; was 62 mΩ), wide VLED to the
bridge (7–11 mΩ, at least 0.4 mm), neck in the cell minus path (now 0.6 mm and wider), ground vias 1.0 mm beside
C4/C5/C12, fuel gauge sense pins on own tracks to the pads of RS1, holder mounting holes, CC circuit on the board;
by script after routing: bridge ground of Q6 at least 0.6 mm (was a 0.2 mm neck on F.Cu, not In2.Cu as noted
before; now 14 mΩ), strip output legs widened (see 2), feed of U5 shortened (see 3).

| # | Issue | Evidence | Proposed change |
| --- | --- | --- | --- |
| 1 | **USB data lines: socket end** (owner requirement 2026-12-19) | Socket on the bottom side since 2026-12-20: one via per line to F.Cu and through U6 (flow-through), 3 vias each, D+ 94.0 mm, D− 91.1 mm, 2.8 mm apart in length; side by side for 83 % (85 % before the move), apart at the socket pads, for about 4 mm on F.Cu between the socket and U6 and at the module | Accept (full-speed USB, 12 Mbit/s) |
| 2 | **Strip output legs near the review's target of 30 mΩ** | OUT_A 33.1 mΩ, OUT_B 27.2 mΩ from the bridge chip U12 to J3 (2026-12-29; about 1 mm at the chip's pins is 0.25 mm wide); with 18 µm inner copper 36.3 and 28.0 mΩ. Loss over both legs 60 mW at 1 A, small against the 280 mW inside the chip | Accept |
| 3 | **Feed of the 3.3 V regulator** | Replaced by script 2026-12-19: 0.4 mm F.Cu link of 5.3 mm between U5's piece of the In2.Cu VSYS pour and the main one; 41 mΩ with the pours counted as zero (their necks are 0.4–0.6 mm wide). Left: 0.2 mm for 2.3 mm at U5's own pins (0.5 mm pitch, 0.3 mm does not clear the ground pins). 4 mV at 0.1 A | Accept |
| 4 | **Strip sense amplifier** | U10's input shares 0.85 mm of track with the bridge current: about 0.4 mΩ of the 25 mΩ of RS2, under 2 % error (under 1 % before 2026-12-30, with 50 mΩ) | Accept: Imax is set by eye |
| 6 | **Charger BQ25628E, placed and routed by script on 2026-12-30** | 0.4 mm pin pitch, no exposed pad: the heat leaves through the pins. Pin exits 0.20–0.25 mm wide for 0.8–1.5 mm on VBUS, SW, VSYS and BAT, largest loss 152 mW at 3 A (VBUS, 17 mΩ). C1 sits 1.7 mm from the VBUS pin, C15 2.1 mm from PMID, the bootstrap capacitor C16 3.4 mm from its pins | Look at these loops in the layout review; C16 closer to pins 1 and 16 if someone routes by hand |
| 7 | **Thermistor positions along the board** | 7 mm beside the cell axis confirmed by the owner; TH1 at 70 mm and TH2 at 76 mm from the top edge are not confirmed, and MPD's drawing does not show the floor openings | Check on a holder before ordering |
| 8 | **Holder screws** | Copper that is not ground starts 1.9 mm (plus end: VBUS via and track) and 2.0 mm (minus end: VSYS via) from the hole centres, under solder mask | Nylon screws or insulating washers; or no screws (the holder is held by its pins) |
| 9 | **Reference texts** | 53 of 99 references are shown on the silkscreen; the rest are hidden (J1, J3 and the five charge LED parts on purpose since they moved, 2026-12-20) | Assemble from the position file or the board view |
| 10 | **J1 and J3 on the bottom side, next to the holder** (2026-12-20) | J3's signal pads start 0.45 mm from the end wall of the holder (MPD drawing, body 77.7 mm), the courtyards clear by 0.1 mm after trimming both; J3's height (about 5.5 mm) is from a distributor listing; the buttons are now 0.75 mm off the middle of the long edges | Check on a real holder and J3 that both sit flat; solder J1 and J3 before the holder; confirm the button offset is fine for the enclosure |

### Notes on the changes of 2026-12-30

Capacity losses found in the review of that day. Three parts changed on the board (by script, details in
`docs/board-design.md`, *Layout*), the rest in firmware 0.3.6:

- **Charger in standby:** BQ25628E instead of BQ25895, 1.5 µA instead of 32 µA from the cell (both typical), about
  270 mAh per year or 8 % of a cell. Price: battery switch 15 instead of 11 mΩ (4 mΩ more, 12 mW at 1.7 A; the
  copper between cell and LED converter lost 11 mΩ in the same change), 1.72 instead of 1.75 A charge current, and
  the charger no longer reports "charging finished" as a state of its own.
- **Strip current shunt:** RS2 25 mΩ with INA190A2 (gain 50) instead of 50 mΩ with the A1: 25 instead of 50 mW at 1 A,
  the same 1.25 V/A.
- **ESP while lit and in standby:** see *Firmware*.

### Notes on the changes of 2026-12-29

Fixed on the board by script (removed from the list, details in `docs/board-design.md`, *Layout*):

- **Audible noise** (owner requirement 2026-12-28), was issue 11. The bridge and the LED converter no longer
  switch between 20 Hz and 20 kHz: DRV8837 (U12) instead of the discrete bridge, driven at 23.4 kHz; U4's MODE pin
  follows LED_EN (forced PWM). Price: the bridge chip loses about 0.28 W at 1 A (6 %) and 3 mW at 100 mA (1 %), and
  the converter is less efficient at low current (at 10 mA about 60 % instead of 91 %, TPS63802 figures 10-5 and
  10-6, 3.6 V in, 3.3 V out).
- **USB-C ports that check VBUS** (found on version 1 on 2026-12-28: not recognised directly at a MacBook, only
  through a hub). U6's pin 5 is open, so the pull-up on D+ no longer reaches VBUS.
- **Capacitors far from their pins**, was issue 5: C21, C22, C24, C25 now at 0.8–1.6 mm.

### Notes on the changes of 2026-12-19

- **TUSB320 replaced by resistors and the ESP's ADC**: schematic, board, BOM, order list and firmware (`usbc.cpp`)
  agree. U7 (two TVS diodes ESDA5V3L on the CC lines) and R1/R2 sit at the socket.
- **Strip output for 1 A.** R9 23.7 kΩ and R23 470 kΩ (droop 0.48 V/A instead of 1.03 V/A: 4.5 V at 1 A),
  firmware constants and `LK_STRIP_LIMIT_MA` default 1000 follow the schematic.
  Checked on paper only: converter current limit 4 A min. in boost mode against about 2.2 A peak, RS2 25 mW since
  2026-12-30, a short at the 1.8 V probe step draws about 2 A for a few milliseconds, or the bridge chip cuts it off. L2's saturation current was
  not looked up again.

## Firmware

Fixed on 2026-12-19 (builds, never run): lowest strip voltage 1.8 V instead of 1.72 V; the converter stays off if
the DAC does not accept its setting; the NFC tag's supply is switched on with the I2C bus locked for 3 ms (NXP
errata: no traffic and ignore pulses for 1 ms). Still open:

1. **Large red or amber strings** draw more than 100 mA even at the converter's lowest voltage (1.8 V) and are then
   brighter than set, above all at low brightness. Chopping the current there as well would fix it; not written, white
   strings are not affected.

2. **Fuel gauge model for Panasonic/Sanyo NCR cells.** The firmware selects model 0 of the MAX17260 for every cell. The
   register guide has a separate model (2) for NCR/NCA cells such as the NCR18650GA, e.g. in the Keeppower P1835J.
   With such a cell the percentage would be off, and the 88 % that stand for "full" at 4.10 V need a second look.
   Not decided whether to make it a setting.

Since firmware 0.2.0 (2026-12-29; builds, never run): the fixes of version 1's firmware 0.2.0, bridge PWM at 23.4 kHz,
the short-circuit test adapted to the bridge chip's own cut-off, a new test when the strip is unplugged or shorted
while lit, and the DAC's EEPROM set to power-down once (the factory value drew about 0.2 mA until the first write).
The simulation also showed two older errors, both fixed: switched on at low brightness, the strip got 0.3 instead of
12 mA (almost dark), and rounding left the current up to 2 mA off.

Since firmware 0.3.1 (2026-12-29; builds, decisions checked with a cell model, never run): the brightness cap follows
the gauge's charge instead of the sagging voltage, the limits also apply on a USB source that is too weak for the
strip, and the charger's interrupt pulse is recognised after light sleep.

Since firmware 0.3.2 (2026-12-29; builds, simulated, never run): the ADC range of the current measurement follows
Imax. Before, it always covered 1 A, with an error of up to ±23 mV against 15 mV at the lowest regulated current of
12 mA; in the simulation with that error a strip set to 12.6 mA got between 2 and 31 mA, now between 7 and 18 mA.

Since firmware 0.3.5 (2026-12-30; builds, checked against a simulated gauge, never run): the fuel gauge measures the
cell's temperature with TH2. Before, it stayed on its reset setting, the chip's own temperature. The bit in which the
gauge keeps the side of its shunt (CSEL) is written back as read.

Since firmware 0.3.6 (2026-12-30; builds, never run): driver for the BQ25628E (checked against a model of its registers),
and two savings in light sleep (the regulation checked in `firmware/sim/`):

- **Lit:** the chip sleeps as soon as the current has settled, instead of staying awake at 6–13 mA (6–13 % of the draw
  at 100 mA strip current). It looks at the strip every 250 ms.
- **Standby:** the peripheral domain was never powered down, 85 instead of 25 µA (ESP32-H2 datasheet), about 15 % of a
  cell per year. ESP-IDF's ADC driver keeps it on as long as an ADC unit exists, the PWM driver by default. Version 1
  had the same loss until its firmware 0.4.12. The fix was harder there, because its USB pull-up feeds VBUS through U6,
  which this board avoids (pin 5 of U6 open).

Since firmware 0.3.7 (2026-12-30; builds, never run): every button press wakes the chip. Before, only the first press
of each button after a start did, because `espressif/button` 4.2.3 switches the wake-up source off and never on again.

Since firmware 0.3.8 (2026-12-30; builds, never run): while the strip is lit with a switching PWM, the radio's power
domain stays on in light sleep together with the peripheral domain. Before, only the latter did, and the radio would have
lost its registers after the first sleep in standby; the same mistake made version 1 restart every minute (0.4.9). A new
firmware is now confirmed only after 5 minutes on Thread, otherwise the previous one starts again. Since 0.3.9 the board
polls every 20 ms instead of 200 ms while it downloads an update.

Since firmware 0.3.10 (2027-01-01; builds, button logic checked on a computer with simulated contacts, never run): on/off
and mode no longer ignore a press whose contact opens in between or that lasts longer than 0.6 s, as seen on version 1.
On/off now acts on pressing, mode on releasing.

Since firmware 0.3.11 (2027-01-02; builds, fade checked in the simulation of `firmware/sim/` with the arrival times of
version 1, never run): smoother dimming with a slider, as on version 1. The log goes only to USB, because the UART made
the Matter task wait (143 instead of 39 ms until a brightness value took effect, and 12 of 63 values lost, measured on
version 1); polls every 50 ms after a command; level changes fade over 250 ms. For a log on battery there is a separate
build with `firmware/sdkconfig.tp1`.

## Needs a part or a built board

1. **Side buttons (PTS845):** the lead assignment is confirmed by the data sheet's circuit diagram (revision
   07/24/26: outer leads common, centre lead the contact, as on the board). Left for a part in hand: body outline
   and stem position, which were taken from the Alps drawing of the same land pattern.
2. **Two-colour anti-parallel strips.** One output voltage serves both halves; with 0.2 V difference in forward
   voltage the lower half takes most of the current. The firmware regulates the average only.
3. **Regulation loop.** Never run on hardware. In a simple simulation (`firmware/sim/`, 2026-12-29) it settles within
   1 % between 0.2 mA and 1 A for ordinary, anti-parallel, red and resistive strings, and shorts and unplugged strips
   are recognised. The real strip, converter and noise will differ.
4. **ESP current and light sleep** while lit and in standby (`docs/bring-up.md`, 11): nothing of the sleep behaviour of
   0.3.6 has run on hardware. Standby without the ESP: 11 µA typical, 16 µA at datasheet maximums (41 and 73 µA with
   the BQ25895). Thread polling adds an estimated 0.2–0.6 mA and dominates; the version 1 measurement is still missing.
5. **NFC:** coil tuning (C28/R30), the length of the start-up pulse on the bus (3 ms lock assumed), bus loading of
   the unpowered tag (the datasheet is silent; an NXP forum reply says it draws nothing), and whether Apple Home
   pairs from the tag.
6. **Thermistors under the holder** (issue 7): where the floor openings are, whether the holder sits flat over
   the parts, and how far the reading lags the cell; then the charger's behaviour at the hot threshold.
7. **CC readout:** thresholds with a default, a 1.5 A and a 3 A source, behaviour with a Power Delivery charger
   (message bursts on CC), and an empty cell.
8. **Antenna range** with the cell 10 mm below the module's keep-out. Espressif's layout guide gives no distance
   for the base board (the figure with the keep-out has no numbers in the text); it asks for the antenna outside
   the board (done), 15 mm free space in the enclosure in all directions, and a range test of the finished product.

9. **Current reading at 12 mA** against a multimeter: up to ±6 mA off by the ESP's datasheet. If that is visible, raise
   `LK_STRIP_MIN_REG_PCT`, or use the INA190A3 (gain 100) in the next revision, which halves the largest current the ADC
   can see.
10. **Noise by ear**, at all brightness levels, on battery and on USB, with an ordinary and an anti-parallel strip.
    What is left in the audible range are the small steps of the current regulation (every 20 ms, 250 ms once settled).
11. **Bridge chip U12:** the shortest pulse that lights a strip evenly (`LK_STRIP_MIN_PULSE_NS`, 600 ns), and the short
    test: the chip cuts off at 1.9–3.5 A within about 1 µs and tries again every 1 ms, so the firmware sees a few mA.
    It decides by how the current grows with the voltage; try a wire across J3 before and during operation.
12. **USB-C directly at a computer and at a USB-C charger**, with the cell inserted: the charge LED must light.
13. **Plug-in during light sleep:** the log must show USB within about a second, not only after 60 s. That the
    wake-up logic catches the charger's 256 µs pulse at all is assumed, not confirmed.
14. **Fuel gauge:** the current must be positive while charging and negative on battery, and agree with a multimeter
    (proves that the gauge sees the shunt on the high side); the temperature must follow a finger on TH2.
15. **Charger BQ25628E:** the new driver against the real chip (register values in `docs/bring-up.md`, 2), end of charge
    recognised by cell voltage (within 150 mV of the target), the temperature window of TH1, and its own temperature at
    1.72 A: without an exposed pad it gets rid of its heat only through the pins.

## Not checked

- The USB-C voltage bands of the CC readout against the specification itself (tables 4-23 to 4-25). A secondary
  source gives the same bands, and TI's detector thresholds (0.15–0.25 V, 0.61–0.70 V, 1.16–1.31 V) lie in the
  gaps between them.

## Alternatives looked at (DigiKey US, quantity 1, 2026-12-19)

| Part | Price, stock | Result |
| --- | --- | --- |
| TPS631000DRLR instead of TPS63802 | $2.20, 13,976 | Saves about €1; same 0.5 V feedback, 1.5 A, 0.5 µA off. Worth a look in the next revision |
| BQ25622RYKR instead of BQ25895 | $3.26, none (restock February 2027) | Dropped then for its stock. Its sister BQ25628E (2 A, 4,135 in stock) was chosen on 2026-12-30: the 30 µA are 8 % of a cell per year |
| DRV8212DRLR instead of the discrete bridge | $1.04, 5,590 | First dropped for its loss (280 mΩ, 1–4 %). An integrated bridge was chosen after all on 2026-12-29, the DRV8837, because of the noise requirement: a discrete one above 20 kHz needs additional gate drivers |
