# Requirements for LED strip version 2

## Similarity to version 1

- All features of version 1.
- Similar layout like version 1.
- If possible, use the same cell and holder as version 1.
  - Suggest alternatives if battery duration is an issue.

## Features

- 1C load of the cell. 
  - USBC 5V/3A is sufficient though, if bigger chips are too expensive.
- The boards works reliably without a cell too, when connected to USBC.
- Current (and voltage?) monitoring of the led strip.
- Cell monitoring (current, voltage, etc.) for exact cell state computation.
- Cell protection: Don't load to and stay at 100% if USBC is connected for a long time.
  - E.g. by a cell loading chip that is controllable via the ESP?
- Connection to Apple Home via NFC as an alternate to the QR code.
- 4 buttons: on/off, brightness +, brightness -, mode for anti-parallel led strips.
  - Memory function for the last setting of brightness and mode.
- Support for anti-parallel led strips.
  - If possible with polarity protection for non-anti-parallel led strips.
  - Would polarity auto-detection be possible with reasonable effort? If so, do that.
  - For now no "flicker" modes, just steady light.
- Brightness controll via controlling/limiting the current (e.g. via switching), if possible.

## Technical

- Optimize for maximum battery duration.
- Minimum current draw, e.g. by using low resistance mosfets in the whole power path.
- Use wider power paths as the minimum requirement, to reduce resistance and temperature.
- Low temparature design: Prefer "bigger" chips, if they stay cooler.
- Correct battery lifetime computation, assuming maximum brightness.
- Ensure that the USB data communication with the ESP don't get disturbed by other chips.
  - E.g. Routing them at the opposite side of the power logic lines?
- Maximum security, that the cell is safe under all conditions.

## Layout

- ESP at the exact middle of one short side without obstructions for maximum wireless range.
- USB at the exact middle of the other short side.
- LED strip connector in the exact middle of a long side.

## Comments (review 2026-12-17)

Most points are feasible and fit together well; the changes below are needed. Prices are rough single-unit estimates (DigiKey level), not quotes.

### Changes required

- **Charging: USB-C 5 V/3 A, no USB PD (owner decision 2026-12-17); charge current limited to the cell's rating, 0.5C.** Keeppower P1835J datasheet: standard charge 1750 mA CC / 4.2 V CV, termination 50 mA (other revisions and retailers list 1000–1500 mA; check the sheet of the batch actually bought). Charge current therefore ≤ 1.75 A, set over I2C (firmware constant per cell type, not above the cell's datasheet value) and reduced outside ~10–45 °C cell temperature (JEITA, charger TS pin with an NTC on the cell). 1C is ruled out (cell rating, and it would exceed the port), as are 9 V PD and 5 V/5 A. The chain may stay on while charging: the power-path charger feeds the system (LED driver, ESP) first within the 3 A input limit and charges the cell with what is left (dynamic power management). Budget at 5 V/3 A: ~15 W in, ~8 W for charging at 1.75 A, so ~6 W remain for the chain before the charge current drops; if the chain needs more than the port, the cell supplements and slowly discharges.
- **Charger: NVDC power-path charger with I2C, e.g. TI BQ25895** (up to 5 A, used at ≤ 1.75 A; ~€2.5–3.5; a smaller-current part of the same family is fine if it keeps the 3 A input path). That covers several points at once: operation without a cell on USB, programmable charge voltage 3.84–4.61 V (keep the cell at ~4.0–4.1 V ≈ 80–90 % on long USB connection, full charge only on request), input current limit, ADC for VBUS/VBAT/VSYS/charge current, cell temperature (TS pin). Switch-mode instead of linear keeps the charger cool (linear at 1.75 A would dissipate ~1.5–2.5 W).
- **USB-C current detection: dedicated detector IC, e.g. TI TUSB320** (UFP/sink mode, I2C on the same bus as charger and gauge, ~€1, price unchecked). It applies Rd on CC1/CC2, detects plug orientation and the source's current advertisement (default USB / 1.5 A / 3 A) per the USB Type-C specification without firmware; the ESP reads it over I2C and sets the charger's input current limit. Preferred over reading CC with the ESP ADC, because the ESP32-H2 has only 5 ADC channels. Until the ESP runs (empty or missing cell) the charger stays at its safe default input limit (~0.5 A). The charger's input voltage regulation (VINDPM) additionally reduces the current if a weak supply or cable lets VBUS sag; the ESP can log that from the charger ADC. No USB PD controller (not needed for 5 V).
- **USB data:** do not connect the charger's D+/D− (BC1.2 detection) to the USB lines: it drives them during detection and can disturb the ESP's enumeration (USB-C current detection is done by the TUSB320 instead). Route D+/D− as a short pair over unbroken GND, away from inductors and switch nodes; opposite layers alone are not enough without the ground reference.
- **Cell monitoring: add a fuel gauge with coulomb counting**, e.g. Analog Devices MAX17260 (shunt in the cell path, voltage, current both directions, temperature, SoC, time-to-empty; ~€2.5–3.5). The charger ADC only sees charge current, not discharge. This replaces the v1 voltage curve and the sag correction and gives the "correct lifetime computation" directly.
- **Brightness by current, not PWM at fixed voltage: use a buck-boost with current feedback** (e.g. TI TPS63802 / TPS63020 class, sense resistor in the chain return to FB, dimming by offsetting the FB node from an ESP PWM/RC or DAC). White LEDs in parallel need ~2.8–3.1 V, below the cell voltage most of the time: v1 boosts to 4.5 V and the excess is burned in the chain's resistance/LEDs, which is likely why Q3 and the chain ran hot. Constant current gives longer runtime, no flicker, and a known current for the lifetime model. Many 3×AA fairy lights rely on a resistor in the battery box; driving them from a stiff source without current control overdrives them.
- **Anti-parallel support: H-bridge after the current source** (discrete complementary MOSFET pairs or a low-voltage H-bridge driver; 10–15 mΩ per switch at V_GS = 2.5 V, ~€0.8–1.5). Steady light = alternate polarity at ~1–2 kHz; the duty split sets the balance between the two halves/colours (mode button: A / B / both / mix).
- **Polarity auto-detection is reasonable effort (firmware only)** once current is measured: at switch-on drive each polarity briefly at low current; current in both directions → anti-parallel, one direction → normal chain in the right polarity, none → nothing connected, too much → short. This also gives the reverse-polarity protection for normal chains for free. Keep the drive voltage ≤ 5 V (LED reverse rating).
- **Chain voltage/current monitoring:** comes from the sense resistor (ADC) plus a divider on the output; no extra IC needed.
- **ESP32-H2 pins.** ADC (5 channels, GPIO1–5): only chain current and chain voltage remain = 2, 3 in reserve (VBAT/VBUS come from gauge/charger, USB-C detection from the TUSB320, all via I2C). GPIO total (~19 on the H2): USB 2, I2C 2, buttons 4 (one shares GPIO9 with BOOT), H-bridge 2, LED current source enable + dimming 2, ADC 2, interrupts 1–3 = ~15–17. Fits, but tight: tie the open-drain interrupt outputs of charger, gauge and TUSB320 to one GPIO, and assign the strapping pins (GPIO2/3/8/9/25) carefully (buttons and H-bridge must not pull them to the wrong level at boot). Final count once the H-bridge (2 or 4 control signals) is chosen.
- **Cell safety under all conditions:** keep the separate protection IC + MOSFETs (second layer behind the cell's own protection), re-check the overcurrent threshold against the higher current (S-8261: 0.15 V / (2 × R_DS(on)) — lower-resistance MOSFETs raise the trip current), add an NTC **touching the cell** (v1's TH1 sits on the board) for charger and gauge, a fuse or PTC in the cell path, and replace Q3 with a ≤ 20 mΩ P-MOSFET (at V_GS = 2.5 V, see MOSFET resistance).
- **MOSFET resistance: target ~10–20 mΩ, not lower.** Loss = I² × R; at 2 A: 85 mΩ (v1 Q3) 340 mW, 20 mΩ 80 mW, 10 mΩ 40 mW, 5 mΩ 20 mW. The rest of the path dominates below ~20 mΩ: cell ~40–60 mΩ, protected cell's PCM ~30–50 mΩ, holder contacts ~20–40 mΩ, LED current source ~0.5–0.7 W at full brightness (rough values). Going from 20 to 5 mΩ per switch gains only ~1–2 % runtime. Rules:
  - Specify R_DS(on) at V_GS = 2.5 V (the gates only see the cell voltage, down to 3.0 V); values at 4.5/10 V do not count.
  - Reverse-polarity P-MOSFET (replaces Q3): ≤ 20 mΩ at 2.5 V.
  - H-bridge: 10–15 mΩ per switch (always 2 in series, full chain current).
  - Board protection (S-8261 + dual MOSFET): not below ~2 × 15–20 mΩ, so the 0.15 V overcurrent threshold still trips at ~4–5 A (2 × 5 mΩ would trip only at 15 A). Lower resistance there needs a protection IC with a lower threshold or a separate sense resistor.
  - Packages: prefer SOT-23/SOT-23-6 or DFN 2 × 2 where the values allow; DFN 3 × 3 only where needed.
  - Bigger gains than lower R_DS(on): efficient LED current source, short wide copper, good holder contacts, low-value gauge shunt (5–10 mΩ).
- **Battery duration:** at full chain current the runtime is dominated by the chain (still unmeasured; measure it first). If runtime is too short: 21700 cell (~5000 mAh, holder ~6 mm longer and ~3 mm wider) or 2 × 18650 in parallel. Standby is dominated by the ESP/Thread polling (~0.3–0.5 mA); charger and gauge add tens of µA (check their battery-only quiescent current, use ship/hibernate modes).
- **Wider power paths / low temperature:** agreed; 1 oz copper with wide pours on both layers is enough — 2 oz copper raises board cost noticeably for little gain at ~3 A. "Bigger chips" help less than efficiency: switch-mode charger + current-mode LED driver remove most of the heat.
- **Layout:** compatible with v1 (module at the top short side, USB-C at the bottom, chain connector mid long side). The extra parts (charger with inductor, gauge, buck-boost with inductor, H-bridge, 4 buttons) will likely need ~15–25 mm more board length at 23 mm width; place the LED driver/H-bridge next to the chain connector and the charger next to USB-C.

### NFC

- The ESP32-H2 has no NFC. Cheapest option: a passive NFC sticker (NTAG213, ~€0.3) with the `MT:…` payload on the enclosure — no PCB change. Whether Apple Home accepts Matter setup via NFC tag is not confirmed (Apple documents "hold near accessory" for HomeKit; reports for Matter NFC are mixed): test a sticker with board 2 before planning anything on the PCB.

### Too expensive (recommend not doing)

- **True 1C charging via USB PD (9 V or 5 V/5 A):** PD sink controller, more board area, roughly +€3–5 per board; ruled out by the owner and by the cell's 0.5C rating, 5 V/3 A it is.
- **On-board NFC (dynamic tag IC such as NT3H2111 + PCB antenna):** ~€1.5–2 plus antenna area, and it must stay clear of the ground pour and the cell — only if the sticker test fails and NFC is still wanted.

Everything else is affordable. Rough parts cost v2: ~€14–19 per board (v1 ~€5): charger ~€3, gauge ~€3, buck-boost ~€2, H-bridge ~€1, USB-C detector ~€1, 3 extra buttons ~€1.5–2.5, rest (inductors, sense resistors, NTC, fuse) ~€1–2.

### DigiKey availability (checked 2026-12-17 via search snapshots of the regional sites, not a live cart)

| Part | Function | DigiKey | Note |
|---|---|---|---|
| TI BQ25895RTWR | charger | in stock (~1,000–4,000 per regional site), active, ~$3.4 at 1 pc | 6-week factory lead time |
| ADI MAX17260SETD+ / +T | fuel gauge | in stock (~3,900–7,600), ~$3.3 at 1 pc | 14-TDFN 3 × 3 mm |
| TI TPS63802DLAR | buck-boost (LED current source) | in stock (~5,000–22,000), ~$2.75 at 1 pc | **only 2 A output**: enough only for chains up to ~1.5–2 A |
| TI TPS63020DSJR | buck-boost, larger (4 A switch) | mixed: 0 on the US site, ~27,000 on the Canadian site | 12-week factory lead time; needed if the chain draws > ~1.5 A |
| TI TUSB320IRWBR | USB-C detector | in stock (~10,700–14,000), ~$1.9 at 1 pc | 12-X2QFN **1.6 × 1.6 mm, 0.4 mm pitch**: hard to hand-solder; hot air with paste only |
| NXP NT3H2111W0FHKH | NFC tag IC (not recommended) | in stock at NXP listings (~12,000–22,000) | only if the NFC sticker test fails |
| ABLIC S-8261AAJMD, Diodes DMN2024UTS-13, AOS AO3401A | cell protection, reverse polarity (from v1) | in stock in the v1 DigiKey.de cart (2026-12-03) | AO3401A to be replaced by a ≤ 20 mΩ P-MOSFET (not chosen yet) |

Not chosen yet, so not checked: H-bridge MOSFETs or driver, low-R P-MOSFET, current-sense parts, NTC on the cell, fuse. Re-check stock in the real DigiKey.de cart before ordering.

### Open before design

- Measure the v1 chain current at full brightness (and with a 3×AA battery box for comparison): it sets the inductor, MOSFET and copper sizing and the runtime.
- Check whether the target chains are anti-parallel (swap polarity with ~3 V and a series resistor).
