# Requirements for LED strip version 2

Priorities (owner, 2026-12-17): efficiency and features before price. Review findings and evaluations of 2026-12-17 are worked into this document. Values marked (DS) were checked in the manufacturer's datasheet; other figures are estimates. The chain current of the target fairy lights is still unmeasured, so all current sizing is provisional (see "Open before design").

## Similarity to version 1

- All features of version 1.
- Similar layout like version 1.
- Same cell and holder as version 1: protected 18650 (Keeppower P1835J, 3500 mAh) in the MPD BH-18650-PC holder.
  - Alternative if battery duration is an issue: 21700 cell (~5000 mAh; holder ~6 mm longer, ~3 mm wider).

## Features

- **Charging:** USB-C 5 V/3 A, no USB PD (no 9 V, no 5 V/5 A).
  - Charge current at most 0.5C of the cell: 1750 mA for the P1835J (datasheet: standard charge 1750 mA, 4.2 V, termination 50 mA; other revisions list 1000–1500 mA, so use the sheet of the purchased batch). Firmware constant per cell type.
  - Reduced or no charging outside ~10–45 °C cell temperature (JEITA).
  - The LED strip can stay on while charging: USB feeds the board first, the remaining current charges the cell. Budget: ~15 W in, ~8 W for charging at 1.75 A, ~6 W for the strip before the charge current drops. If the strip needs more than the port delivers, the cell supplements.
- **Operation without a cell:** the board works reliably on USB-C alone.
- **Cell protection on long USB connection:** charge only to 4.0–4.1 V (≈ 80–90 %) by default; full charge on request (button combination or a Matter switch). Costs ~10–15 % runtime per charge. A requested full charge ends with the unplug or after 24 h (2026-12-29), so that a board that stays on USB does not keep the cell at 100 %.
- **Reserve (owner, 2026-12-29):** on battery the strip switches off at 10 % charge, so that standby has weeks before the cell is empty; the 3.3 V cut-off stays as a safety net. The same limits apply on USB while the source is too weak for the strip and the cell is being drained (2026-12-29).
- **Cell monitoring:** fuel gauge with coulomb counting (voltage, current in both directions, temperature, state of charge, cycles).
- **LED strip monitoring:** current and voltage of the strip.
- **Brightness by current control**, not by PWM at a fixed voltage: regulated LED current down to ~10 %, below that PWM at the lowest current (parallel LEDs share very low currents unevenly).
- **Anti-parallel LED strips:** supported through an H-bridge.
  - Modes: half A, half B, both, mix (ratio). For now steady light only, no flicker modes.
  - Polarity auto-detection at switch-on (firmware): probe both polarities at low current. Both conduct → anti-parallel; one conducts → normal strip, the bridge sets the right polarity (this is the polarity protection for normal strips); none → nothing connected; too much → short circuit.
  - Warm-white/cold-white strips appear in Matter as a colour-temperature light (Apple Home shows a colour-temperature slider).
- **4 buttons:** on/off, brightness +, brightness −, mode. Hold-to-repeat on +/−. Memory for the last brightness and mode. RESET stays as a fifth, recessed button; BOOT shares the on/off button.
- **NFC as an alternative to the QR code:** footprint for an NFC tag IC with I2C and field detect plus antenna on the board, assembled only if Apple Home supports it (see "Evaluated options").
- **Measured values in Matter:** battery level, charging state and remaining time; strip current/power, cell current, temperature and cycles at least in the log.
- **Debug access on battery:** pad for the UART0 log output (works in light sleep, USB does not; since firmware 0.3.11 only with `firmware/sdkconfig.tp1`, because it slows the normal firmware down), test points for cell voltage, system rail and strip current; reset and Thread diagnostics as in v1.

## Technical

- Optimize for maximum battery duration.
- **Remaining runtime** computed by the fuel gauge for maximum brightness (the gauge family's "at-rate" function computes the time for a given load), not by an own model.
- **Standby budget on battery:** nothing but ESP, charger, gauge, protection and regulator may draw current while the strip is off. Target: ESP/Thread polling plus ≤ 50 µA for the rest.
- **3.3 V from a switching regulator** with very low quiescent current instead of a linear regulator (a linear regulator wastes up to 21 % of everything the ESP draws).
- **MOSFETs:** 10–20 mΩ per switch, specified at V_GS = 2.5 V (the gates only see the cell voltage). Lower values bring nothing: cell, the cell's own protection and the holder contacts (~100–150 mΩ together) dominate.
- **Board: 4 layers** with a solid ground plane and a power plane: lower resistance and temperature, clean reference for USB and the switching converters. Wide power paths; no thicker copper needed.
- **Low temperature:** switching charger and current-regulated LED driver instead of linear parts; charger and LED converter away from the cell.
- **No audible noise** (owner requirement 2026-12-28): the board must not whine or buzz while the strip is on, at any brightness, with ordinary and anti-parallel strips, on battery and on USB. Reason: all version 1 boards whine with the strip on. Cause: version 1 switched the strip current at 2 kHz, the boost output voltage followed, and its ceramic capacitors made the board vibrate. Confirmed 2026-12-28: with 23.4 kHz (firmware 0.2.0) a version 1 board is silent.
  - Nothing may switch the strip current between 20 Hz and 20 kHz: brightness chopping and the H-bridge's alternation run above 20 kHz, or the current is steady.
  - The LED converter must not pause at audible frequencies: in power save mode the TPS63802 bursts at about 100 kHz at 100 mA, but below 20 kHz at less than about 20 mA (DS, figure 10-4). So forced PWM (MODE pin high) while the strip is on.
  - Check on the built board: by ear, close to the board in a quiet room, over the whole brightness range, both kinds of strip, battery and USB.
- **USB data must not be disturbed:** the charger's D+/D− pins stay unconnected; short differential pair over the unbroken ground plane, ESD protection as in v1, away from inductors and switch nodes. Owner requirement 2026-12-19 for the next routing run: D+ and D− run next to each other as a pair from the socket to the module (same layers, same vias, constant spacing). Since 2026-12-20 (socket on the bottom side) both lines use 3 vias each and pass through U6, 2.8 mm length difference, side by side for 83 % of the length; apart at the socket's interleaved pads, for about 4 mm on F.Cu between the socket and U6 and at the module (`open.md`, 1).
- **Cell safety under all conditions:**
  - The protected cell's own circuit is the last layer; the board has its own protection IC with MOSFETs.
  - Temperature sensors touching the cell (one for the charger, one for the gauge).
  - Fuse in the cell path; reverse-polarity MOSFET.
  - Charge limits must also hold when the ESP hangs or sleeps (see "Charger rules").
  - Charger safety timer and temperature limits stay active.
- **Firmware must fit the 4 MB flash** of the ESP32-H2 with two update slots (see "Evaluated options").

## Layout

- ESP at the exact middle of one short side, antenna overhanging, without obstructions for maximum wireless range.
- USB at the exact middle of the other short side; charger next to it.
- LED strip connector in the exact middle of a long side; LED converter and H-bridge next to it.
- 4 buttons along one long edge (side-actuated), position to be defined with the enclosure.
- Cell holder on the bottom as in v1. Expect ~15–25 mm more board length than v1 at 23 mm width.
- NFC antenna area (if assembled) clear of copper pours and the cell.

## Components

| Function | Part | Key data | Status |
|---|---|---|---|
| MCU | ESP32-H2-MINI-1-H4S | Thread, 4 MB flash (no H2 module has more, DS) | as v1 |
| Charger with power path | TI BQ25628E (since 2026-12-30; before: BQ25895) | battery switch 15 mΩ, 2 A charge current, input limit to 3.2 A, battery-only current 1.5 µA typ./3 µA max., I2C, ADC (all DS). BQ25895: 11 mΩ, but 32 µA typ./60 µA max., about 8 % of a cell per year | decided |
| USB-C current detection | Rd 5.1 kΩ on CC1/CC2, read by the ESP's ADC (GPIO2/3) | owner decision 2026-12-19, replaces the TI TUSB320 (I2C; 100 µA enabled, 1.7 µA disabled): 0.25–0.61 V default, 0.70–1.16 V 1.5 A, 1.31–2.04 V 3 A; no current without a source; ESD array on the CC lines | decided |
| Fuel gauge | ADI MAX17260 | ~5 µA, coulomb counter on a 5–10 mΩ shunt | decided (see evaluation) |
| Board protection | ABLIC S-8261 + dual N-MOSFET, 2 × 15–20 mΩ | 0.15 V overcurrent threshold → trips at ~4–5 A | as v1, MOSFET to select |
| LED converter | TI TPS63802 (≤ 2 A) or TPS63020 (larger) | buck-boost; feedback 500 mV; 11 µA on, 45 nA off (DS, TPS63802) | choice after current measurement |
| LED current sensing | 25 mΩ shunt + TI INA190A2 (gain 50) since 2026-12-30; before: 50 mΩ + INA190A1 (gain 25), same signal | 1 A → 25 mV loss → 1.25 V; 50 µA on, 0.1 µA off via enable pin (DS) | decided |
| LED current setpoint | I2C DAC (e.g. TI DAC53401) | injects into the feedback node | part to confirm |
| H-bridge | TI DRV8837 (since 2026-12-29; before: 2 × P-channel + 2 × N-channel MOSFET) | 280 mΩ both switches, 1.8 A, up to 250 kHz, WSON-8 2 × 2 mm (DS) | Pin-compatible: DRV8212P (DSG), but 6 mA supply current (DS): no good substitute |
| Reverse-polarity protection | Diodes DMP1005UFDF | replaces AO3401A (85 mΩ) | to confirm |
| 3.3 V regulator | TI TPS62840 | 60 nA quiescent, 750 mA, 1.8–6.5 V in, 100 % duty mode (DS) | decided, stock to check |
| NFC tag (optional) | NXP NT3H2111 | I2C, field detect | footprint only |

Rough parts cost ~€20–28 per board (v1 ~€5), 4-layer board extra.

## Charger rules (cell limits must hold without the ESP)

BQ25628E (DS): after power-on reset and after a watchdog timeout (default 50 s without I2C traffic) it runs on defaults, 320 mA charge current and 4.20 V. It has no source detection; its input limit goes back to 3.2 A whenever the adapter is removed.

- On battery the firmware leaves 500 mA input limit and 320 mA charge current in the charger, so that the next source is not loaded with more before the CC lines are read.
- At every boot and every USB plug-in the firmware writes charge current (≤ 1.72 A), charge voltage (4.0–4.1 V or 4.2 V) and input limit (from the CC lines; until 2026-12-19: TUSB320), then disables the watchdog, so the values survive an ESP hang and light sleep. It re-reads and corrects them at every battery measurement.
- A resistor on the ILIM pin (DS: I = 2500 A·Ω / R) caps the input current in hardware: 931 Ω = 2.69 A typical, 2.98 A at most.
- The charger's input-voltage regulation backs off on weak supplies and cables.

## Design rules

- **Standby:** (TUSB320, replaced on 2026-12-19 by resistors that draw nothing without a source:) TUSB320 supplied from 3.3 V but disabled through its enable pin unless VBUS is present (a small MOSFET driven by VBUS; 1.7 µA instead of 100 µA, DS). It must not be powered from VBUS only: its I2C/output pins are not fail-safe when unpowered (DS). Current-sense amplifier and LED converter are enabled only while the strip is lit. No always-on dividers below ~1 MΩ.
- **Wake-up pins:** v1 powers down the peripheral domain in light sleep; then only the low-power pins GPIO7–14 can wake the chip (ESP-IDF 6.0.2: 8 low-power IOs on the H2). All 4 buttons, the shared interrupt line of charger/gauge/TUSB320 and the NFC field-detect line go on GPIO7–14 (6 of 8).
- **Pins (19 GPIOs):** USB 2, UART0 TX 1, wake-up pins 6, I2C 2, ADC 2 (strip current and voltage; 3 ADC channels spare), H-bridge 2–4, converter enable 1 = 16–18. Strapping pins (GPIO8/9/25; module datasheet v1.6, corrected 2026-12-19: GPIO2/3 are none) must not be pulled to the wrong level at boot by buttons or the bridge.
- **LED current loop:** shunt amplifier into the converter's feedback pin (TI application note SLVA419), never a sense resistor directly at the 500 mV feedback pin (that would lose ~1 W at 2 A).
- **H-bridge:** integrated bridge drivers were ruled out at first for their resistance (200 mΩ and more). **Revised 2026-12-29** because of the noise requirement: the discrete bridge's P-MOSFET gates were switched off by 10 kΩ and need 25–60 µs (estimate), impossible above 20 kHz without additional gate drivers. The DRV8837 (0.28 Ω for both switches) costs about 1 % at 100 mA and 6 % (0.28 W) at 1 A, saves 7 parts and brings dead time and an overcurrent cut-off. Each half of an anti-parallel strip is lit at most half the time, so "both on" needs twice the peak current: size the converter for the peak.
- **Gauge full detection** must be configured for the reduced charge voltage, otherwise it never reports 100 %.
- **Without a cell** on USB the gauge does not answer: firmware must tolerate that.

## Evaluated options (2026-12-17)

- **Firmware size: fits, but not through compiler settings.** v1 is 1.69 MB = 86 % of the 1.875 MB update slot, ~270 KB free. A test build with size optimisation (`-Os`, 2026-12-17) came out the same size (1,694,112 vs. 1,693,312 bytes): the Matter and Thread libraries are already built for size. Estimated additions for v2 (drivers for charger, gauge, USB-C detector, DAC, H-bridge, modes, colour-temperature cluster): 50–80 KB, i.e. ~90 % of the slot. A second test build without the unused Bluetooth roles (central, observer) and the OpenThread diagnostics freed only 15 KB (1,678,656 bytes). Further reserves: lower log level, compressed update images. Track the size from the first v2 build on.
- **Fuel gauge with integrated protector (MAX17301) instead of MAX17260 + S-8261: not chosen.** It would make the overcurrent trip independent of the MOSFET resistance (thresholds programmable, measured on the shunt, external N-MOSFETs with charge pump), but it draws 24 µA (18 µA in hibernate) against ~8 µA for gauge plus S-8261, merges gauge and board protection into one chip, and DigiKey had only 276 pieces (10–13 weeks lead time). The gain from lower-resistance protection MOSFETs would be ~1 % of the strip power. Its full datasheet could not be retrieved; figures are from ADI's and Mouser's product pages.
- **Switching regulator for 3.3 V: adopted**, TI TPS62840 (DS). DigiKey stock was unclear (0 on two regional sites, ~19,900 at an aggregator): check before ordering; the v1 linear regulator is the fallback.
- **NFC: footprint only.** Matter 1.4.1 defines an NFC tag with the same payload as the QR code (pairing still runs over Bluetooth); Matter 1.6 (June 2026) adds pairing over NFC itself, which a simple tag IC cannot do. No confirmation was found that Apple Home reads Matter NFC tags yet (forum reports say Apple has not shipped Matter 1.4). Test a passive NTAG sticker with board 2; assemble the NFC IC only if that works.
- **Wake-up pins: resolved** by assigning all wake sources to GPIO7–14 (see design rules); no port expander needed.
- **USB-C detector supply: resolved** (enable pin instead of switching the supply; see design rules).
- **H-bridge behind the regulated converter: needs a breadboard test.** With an output capacitor the converter regulates the average; if the two halves of an anti-parallel strip have different forward voltages (two colours), the current jumps at every reversal. Test commutation at 1–2 kHz (since 2026-12-28: above 20 kHz, see *No audible noise*) with average-current regulation; if not stable enough, switch the setpoint in sync with the bridge.
- **4-layer board: adopted.** Price at AISLER not checked.
- **Ruled out:** 1C charging, USB PD at 9 V, 5 V/5 A (cell rating, port power, owner decision).

## DigiKey availability (2026-12-17, search snapshots of regional sites, not a live cart)

| Part | DigiKey | Note |
|---|---|---|
| TI BQ25895RTWR | in stock (~1,000–4,000), ~$3.4 | 24-WQFN 4 × 4; replaced 2026-12-30 by the BQ25628ERYKR (4,135 in stock, €3.45) |
| ADI MAX17260SETD+ | in stock (~3,900–7,600), ~$3.3 | 14-TDFN 3 × 3 |
| TI TPS63802DLAR | in stock (~5,000–22,000), ~$2.75 | 2 A output |
| TI TPS63020DSJR | mixed (0 on the US site, ~27,000 on the Canadian site) | needed above ~1.5 A strip current |
| TI TUSB320IRWBR | in stock (~10,700–14,000), ~$1.9 | 1.6 × 1.6 mm, 0.4 mm pitch: hot air and paste |
| TI TPS62840DLCR | unclear (0 on two regional sites) | check |
| Diodes DMP1005UFDF-7 | listed, 40 weeks factory lead time, stock not seen | check |
| NXP NT3H2111W0FHKH | in stock (~12,000–22,000) | optional |
| ABLIC S-8261AAJMD | in stock in the v1 DigiKey.de cart (2026-12-03) | |

Not checked: INA190A1, I2C DAC, N-channel MOSFETs, NTCs, fuse.

## Open before design

1. Measure the v1 strip current at full brightness, and the same strip on a 3×AA battery box: sets LED converter (TPS63802 or TPS63020), MOSFETs, copper and runtime.
2. Check whether the target strips are anti-parallel (swap polarity at ~3 V through a resistor) and whether the halves differ in colour.
3. Measure v1 standby current on battery with the 500 ms poll.
4. Breadboard: LED converter + sense amplifier as current source with an H-bridge and a real strip.
5. NFC sticker test with Apple Home.
6. Select the remaining parts (N-channel MOSFETs, DAC, NTCs, fuse) and check stock in a DigiKey.de cart.

## Revision A as designed (2026-12-17)

`kicad/` and `firmware/` hold a first prototype of these requirements. Where it differs from the text above, this section is what was built:

- **Size, suppliers:** board 23 × 99.0 mm (97.5 mm as version 1 until 2026-12-20, then 1.5 mm longer for J1 and J3 on the bottom side; with the cell holder's two mounting holes since the routing run of 2026-12-19), parts from DigiKey, boards from AISLER (4 layers). Clearance 0.15 mm instead of version 1's 0.2 mm, because two chips with 0.4 mm pin pitch cannot be routed otherwise. The four buttons are symmetric to the middle of the left edge of the 97.5 mm board (0.75 mm off the middle since the board is 99.0 mm), the reset switch is centred.
- **Charge LEDs:** red (charging) and green (USB present, charging finished) at the socket end on the top side, where J1 and J3 sat before, symmetric to the board's centre line (owner request 2026-12-20; red left, green right seen from the top with the socket end down; before: on the button edge between "+" and "−" (2026-12-18), and before that beside the USB-C socket). The charger has one status pin; a small MOSFET inverts it for the green LED. Both are fed from the charger's REGN rail, which is only on with USB, so they draw nothing on battery. On a charger fault they alternate at 1 Hz.
- **Designed without the measurements from "Open before design"** (owner decision 2026-12-17: no strip will be measured, the board shall work with the usual strings sold in Germany). Items 1, 2 and 4 are replaced by the envelope below; items 3 and 5 are still open.
- **Strip envelope** (from forum measurements and teardowns collected on 2026-12-17; no market data exists, shares are estimates):
  - Battery strings (2×AA, 3×AA, coin cells): all LEDs in parallel, 2.7–3.3 V at the wire, 40–250 mA measured (median 60–90 mA). The current is set by the resistor in the box (5–20 Ω) or by the cells, not by the number of LEDs (0.5–12.5 mA per LED), so no fixed current is right for an unknown string.
  - USB strings: no trustworthy measurement found; sellers claim 0.5–3 W for 100 LEDs and up to 5–10 W for 300-LED curtains. Estimated up to 0.6 A (100 LEDs) and about 1 A (200–300 LEDs).
  - Anti-parallel two-wire strings (two colour groups, "8 modes") are common; originals alternate at roughly 100–150 Hz.
  - Out of scope: 24 V and 29–36 V transformer sets (series groups), three-contact strings, addressable strings including the two-wire ones with a per-LED chip.
  - **Owner 2026-12-19:** the majority of the strings on sale should work, 1 A preferred. A second search that day found no measurements of long USB strings either (seller pages give 0.1–1 A for 100 LEDs and about 0.6 A per 200 LEDs, methods not stated), so 1 A stays an estimate of the upper end.
  - **Design:** output up to 5.0 V − 0.48 V/A × I, at most 1 A (4.5 V at 1 A; about 1.7 A from a cell at 3.0 V, 2.5 h from a full cell). Until 2026-12-19: 1 V/A and 0.5 A. The board has 33 and 27 mΩ in the output legs since 2026-12-29 (36 and 28 mΩ if the inner copper is 18 µm instead of 35 µm), a 27 mΩ feed and 9 mΩ from the converter to the bridge (`docs/board-design.md`, *Supply paths*); the bridge chip takes another 0.3 V at 1 A. H-bridge for either polarity and anti-parallel strings at 23.4 kHz. Full-brightness current: 100 mA by default, set by eye with the buttons between 10 mA and the limit and stored. Covers the battery strings and, as far as the estimates go, USB strings up to 200–300 LEDs; a string that needs more than 4.5 V at 1 A is dimmer than on its plug.
- **LED current regulation:** not the pure analogue current loop (SLVA419). The TPS63802 runs in its normal voltage loop; the feedback node sums the output divider, the DAC and the current-sense signal: VLED = 4.99 V − V(DAC) − 0.383 × V(ISENSE) (R9 23.7 kΩ, R23 470 kΩ since 2026-12-19). The firmware closes the current loop by trimming the DAC every 20 ms. The analogue current term (0.48 V/A) only softens load steps. Open-load voltage is limited to 5.0 V by the divider.
- **Parts chosen:** DAC MCP4725A1 (0x62; the A0 address 0x60 could collide with the TUSB320), sense amplifier INA190A2 (gain 50) on 25 mΩ low side (until 2026-12-30: A1, gain 25, on 50 mΩ), H-bridge DRV8837 (since 2026-12-29), P-MOSFET DMP1005UFDF (reverse polarity), N-MOSFETs DMN1019USN (protection), BSS138 (charge LED inverter), fuse 4 A fast 1206, 3.3 V regulator TPS62840DLC, fuel gauge MAX17260 with high-side sensing on 10 mΩ.
- **Noise: requirement of 2026-12-28 met on paper since 2026-12-29.** The bridge (DRV8837) chops and alternates at 23.4 kHz, the TPS63802's MODE pin follows LED_EN (forced PWM while the strip is on). To be confirmed by ear on a built board (`open.md`).
- **USB-C port detection (2026-12-29):** nothing on the board may feed VBUS while no cable supplies it: a USB-C port only switches its power on while VBUS is below 0.8 V. So the data line protection U6 has no connection to VBUS (in version 1 the pull-up on D+ reaches VBUS through it, about 2.5 V).
- **Losses reduced (2026-12-30):** charger BQ25628E instead of BQ25895 (standby), half the sense resistor, and since firmware 0.3.6 light sleep while the strip is lit and a powered-down peripheral domain in standby (`open.md`, *Notes on the changes of 2026-12-30*).
- **Protection trip current ≈ 6 A** (S-8261 0.15 V across 2 × DMN1019USN), not 4–5 A; the 4 A fuse and the protected cell's own circuit act earlier on sustained overloads.
- **Wake-up pins:** the MINI module does not bond GPIO7, so 7 low-power pins remain (GPIO8–14): 4 buttons, INT_N, LED_EN; GPIO13 supplies the NFC tag (no pin left for its field-detect line).
- **Outdoor use (owner question 2026-12-18):** every part is rated to −20 °C or colder, so U7 is the cold-rated TUSB320LIRWBR (−40–85 °C, I2C 0x47) rather than the 0–70 °C TUSB320RWBR. Limits: reset button −20…+70 °C (the four side buttons are C&K PTS845 with bracket pegs, −40…+90 °C, 1 million cycles, chosen 2026-12-19 because the Panasonic EVQ-P7C of version 1 proved fragile); cell discharge −10/−20 °C depending on the cell, charging only at 0–45 °C; no moisture protection on the board (sealed enclosure needed).
- **NFC tag (owner request 2026-12-18):** NXP NT3H2111 (TSSOP-8, I2C 0x55) with a stick-on ferrite coil (Molex 1462360151, 15 × 15 mm, 2.1 µH) soldered to two pads; an etched antenna has no room beside cell and ground planes. The firmware writes the QR payload as an NDEF URI record at start-up and powers the tag from GPIO13 only for that; phones read it from the field. Field detect and energy-harvest pins are unused. Untested: coil tuning, bus load of the unpowered tag, Apple Home support (item 5).
- **Board:** 23 × 99.0 mm, 4 layers (signals + GND, GND plane, VSYS + signals, signals + GND), parts on top, cell holder, thermistors, USB-C socket and strip connector on the bottom (connectors since 2026-12-20, owner request: lower top side), four side buttons on the left edge, strip connector at the bottom edge left of the USB-C socket, which is therefore 5.8 mm off-centre (owner request 2026-12-18: connector at the USB-C end; both do not fit centred on 23 mm).
- **Full charge on request:** hold the mode button for 3 s (until the next unplug). There is no Matter switch for it yet.
- **Device type:** Dimmable Light, or Colour Temperature Light as a build option; not detected automatically.
