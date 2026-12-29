# LED strip firmware, version 2: Matter over Thread for the ledstrip2 board (ESP32-H2)

Device type **Dimmable Light** (or **Colour Temperature Light**, see below) with a **Power Source** cluster (battery, rechargeable). The device runs as a Matter ICD (sleepy end device).

> **First prototype.** It builds with esp-matter `main` @ `d6e9332` and ESP-IDF **v6.0.2** (version 0.3.1, 2026-12-29, 1.71 MB = 87 % of the OTA partition), both as Dimmable Light and as Colour Temperature Light. **Nothing has run on hardware**: the ledstrip2 board does not exist yet. Everything that talks to the new chips (charger, fuel gauge, CC lines, DAC, H-bridge, current regulation) is written from the datasheets and must be brought up step by step, see *Bring-up*.

The Matter SDK needs the fix in `../../ledstrip/firmware/patches` (run `apply.sh` there once; the build stops without it).

Setup of the toolchain, build, flashing, OTA, commissioning and USB debugging work as in version 1: see `../../ledstrip/firmware/README.md`. Differences: product ID **0x8002**, serial numbers `LK2-001…`, OTA image `build/ledstrip2-ota.bin`, hardware version 2. Generate the factory partitions with `factory/gen_factory.sh` in this folder (for the Colour Temperature Light: `DEVICE_TYPE=0x010C factory/gen_factory.sh`). `factory/out/` is git-ignored (passcodes, keys).

## Pin assignment (changeable via `idf.py menuconfig` → *Fairy light driver (version 2)*)
| GPIO | Function |
|---|---|
| 9 | Button on/off (BOOT): short = on/off, hold 10 s = factory reset |
| 10 | Button +: brighter, hold = keeps stepping; switches the strip on |
| 11 | Button −: darker, hold = keeps stepping |
| 12 | Button mode: short = next mode, hold 3 s = charge to 100 % once |
| 8 | INT_N: interrupt of charger and fuel gauge (open drain, 10k pull-up) |
| 2 / 3 | CC1_SENSE / CC2_SENSE (ADC): the USB-C CC lines behind 47 kΩ, Rd 5.1 kΩ on the board |
| 22 / 23 | I2C SDA / SCL, 400 kHz: BQ25895 0x6A, MAX17260 0x36, MCP4725A1 0x62, NT3H2111 0x55 |
| 13 | NFC_VCC: supply of the NFC tag, high only while `nfc.cpp` writes it at start-up, otherwise high impedance |
| 14 | LED_EN: LED converter TPS63802 (and its forced PWM mode), current-sense amplifier INA190, supply of the H-bridge DRV8837 |
| 5 / 0 | HB_A / HB_B: H-bridge direction A (OUT_A → OUT_B) / direction B |
| 1 | LED_ISENSE (ADC): strip current, 1.25 V/A |
| 4 | VLED_SENSE (ADC): strip voltage × 470/1470 |
| 24 | UART0 TX (test pad TP1); UART RX is not connected (GPIO23 is the I2C clock) |

## Behaviour
- **Brightness = current.** The strip current is Imax × (level / 254)². The LED converter regulates a voltage; every 20 ms the firmware measures the average strip current and trims the DAC in the converter's feedback until the current matches (`light_driver.cpp`). The strip never gets more than `LK_STRIP_VMAX_MV` (4.8 V); the hardware limit is 5.0 V.
- **Imax is set by eye, nothing has to be measured.** A new device starts with `LK_STRIP_MAX_MA` (100 mA). With the strip at full brightness, press "+" again and hold it: after 3 s the current that "full" stands for rises by 5 % every 0.25 s for as long as the button is held. With the strip at its lowest brightness, hold "−" the same way to lower it; the strip then shows full brightness while the value changes and returns to the set level on release. Range 10 mA to `LK_STRIP_LIMIT_MA` (1000 mA); the value is kept in NVS (until a factory reset). Holding "+" from a lower brightness only goes to 100 %, so the current cannot be raised by accident. Raise it only as far as the strip looks right: bought strings run at 40–250 mA from their battery box, whatever the number of LEDs.
- **Low brightness:** below `LK_STRIP_MIN_REG_PCT` (10 %) of the maximum, and at least 12 mA, the current stays at that value and the H-bridge chops it at `LK_STRIP_PWM_HZ` (23.4 kHz). The shortest on-time is `LK_STRIP_MIN_PULSE_NS` (600 ns): the bridge chip needs up to 300 ns each to switch on and off.
- **No audible noise** (requirement): nothing switches the strip current between 20 Hz and 20 kHz. Not confirmed on hardware.
- **Polarity test at every switch-on:** first both directions at the lowest voltage (1.8 V, the converter's lowest specified output, below the forward voltage of white and blue-based LEDs): more than 300 mA with less than 1 V left at the output is a short circuit. The bridge chip cuts off by itself above 1.9–3.5 A and tries again every 1 ms, so a short can also show up as a few mA. A current that only grows in proportion to the voltage from one step to the next is therefore a short too (LEDs draw nothing below their forward voltage and then much more). The voltage rises from 2.0 V in 0.25 V steps. One direction conducts → ordinary strip, that direction is used (so the plug may be either way round). Both conduct → anti-parallel strip. None up to 4.8 V → nothing connected. The test takes about 0.3 s with a strip and 0.6 s without. On a short or an open output the strip stays off and Matter is set back to "off". If the current collapses while the strip is lit (unplugged or shorted), the test runs again after 1–2 s. A plain resistor that draws less than 50 mA at the voltage where the test sees it is reported as a short; 22 Ω works.
- **Anti-parallel strips:** the two directions alternate at 23.4 kHz. The share of direction A is the *mix*. As Dimmable Light the mode button cycles both halves → half A → half B (kept in NVS). With `LK_COLOR_TEMPERATURE_LIGHT=y` the device is a Colour Temperature Light: the colour temperature (2700–6500 K) sets the mix, and the mode button cycles warm → neutral → cold. The device type is a build setting, because Matter fixes it at commissioning. For an anti-parallel strip Imax is the current of one direction while it is on.
- **Fades:** on/off 500 ms, level changes 200 ms, done by the strip task. `OnOffTransitionTime` = 0.5 s as in version 1.
- **Identify** and TriggerEffect as in version 1.
- **Charging** (`charger.cpp`, `battery.cpp`): at every start, every interrupt and every measurement the firmware writes charge current (`LK_CHARGE_MA`, default 1750 mA), charge voltage (`LK_CHARGE_MV`, default 4.096 V for cell life) and the USB input limit (from the voltage on the USB-C CC lines, `usbc.cpp`: 500 mA, 1.5 A or 3 A; median of 5 ADC samples so that Power Delivery messages do not disturb it, more current only after two equal readings, polled every second while USB is present), then switches the charger's watchdog off, so the values hold while the ESP sleeps or hangs. Hold the mode button for 3 s to charge to `LK_CHARGE_FULL_MV` (4.208 V) until the next unplug, at most for 24 h (`LK_FULL_CHARGE_MAX_H`; one blink = requested, two = cancelled). **Permanent USB:** nothing to do. The strip runs from the charger's power path, the cell stays at about 88 % and is not cycled; for a board that never leaves USB, `LK_CHARGE_MV` = 4000 (about 80 %) is gentler still.
- **Battery values** come from the fuel gauge: voltage, state of charge, time to empty, time to full. BatVoltage is only stored, not reported (the spec forbids reporting its changes); the times are rounded to minutes, 10 minutes or hours. The percentage is scaled so that a cell charged to the default voltage reads 100 % (`LK_REDUCED_FULL_SOC_PCT`, default 88, check with the log after a few cycles). Without a readable gauge the voltage comes from the charger and the percentage from a voltage table.
- **Remaining runtime:** strip lit → the gauge's time to empty; strip off → the time the strip would run at full brightness (gauge "at rate"); both until the 10 % reserve; on USB → null.
- **At 15 %** on battery (`LK_WARN_PCT`, as shown by the fuel gauge; before 0.3.1 below 3.55 V, which a 1 A strip reaches by its voltage drop with about a third of the charge left) the brightness is capped at 40 % until 25 % (`LK_WARN_RELEASE_PCT`); without a readable gauge the limits are 3.55 V and 3.7 V. **At 10 %** (`LK_RESERVE_PCT`, since 0.3.0, as shown by the fuel gauge) the strip fades out over 30 s and switching on is refused until 20 % (`LK_RESERVE_RELEASE_PCT`); the rest is a reserve for standby. **Below 3.3 V** (safety net, also without a readable gauge) the same happens, until 3.5 V. On USB the converter is fed from the charger's power path, so the limits do not apply, with one exception (since 0.3.1): if the strip takes more than the source delivers, the charger adds current from the cell. When the gauge shows more than 50 mA out of the cell on USB (from 5 s after plugging in) and the charge is below 25 %, the same limits apply until 25 % or the unplug. On such a source a large strip can therefore change between full and 40 % brightness every half hour or so.
- **Measurement** every 60 s, 2 s after a load change and on INT_N (plug, unplug, charge phase, fault). INT_N also wakes the chip from light sleep. The charger's interrupt is a 256 µs pulse, over before the chip is awake, so the firmware reads the wake-up pin after every light sleep (since 0.3.1; before, a plug-in could go unnoticed for up to 60 s).
- While the strip is lit or USB power is present, light sleep is blocked (PM locks). Otherwise the chip sleeps between Thread polls; with the converter off the DAC is in power-down (also stored once in its EEPROM, so that it starts that way). `LK_CPU_MIN_FREQ_MHZ` (default 0 = off) lets the CPU clock drop while awake: 6–13 mA at 96 MHz against 3–7 mA at 32 MHz when idle (module datasheet); not tried on hardware.
- The converter is only enabled after the DAC has accepted its lowest setting; if the DAC does not answer, the strip stays off (without the DAC the output would be 4.7–5.0 V).

## Which strips

Designed from published measurements of bought strings, not from a strip on the bench (sources and numbers: `../requirements.md`, *Strip envelope*).

| Works | Does not work |
| --- | --- |
| Two-wire strings from a 2×AA, 3×AA or coin-cell box and USB strings: all LEDs in parallel, about 2.7–3.3 V at the wire, 40–250 mA (battery), more for long USB strings | Sets with a 24 V or 31 V plug-in transformer (LEDs in series groups; the label on the adapter says so, and they stay dark at 5 V) |
| Two-wire strings with two colour groups or "8 modes" (anti-parallel): detected, both halves driven, mix by mode button or colour temperature | Strings with three or more contacts at the controller, and "smart"/pixel strings with per-LED colours (also the two-wire ones with a remote) |
| Either way round at the connector | More than 1 A (`LK_STRIP_LIMIT_MA`), or more than 5.0 V − 0.48 V/A × current (4.5 V at 1 A, of which the bridge chip takes 0.3 V): a long USB string that keeps its own series resistor can be dimmer than on its plug |

Connect the bare string: cut off or bypass the battery box, the USB plug's controller and their series resistor. The driver limits the current itself; a resistor left in only costs voltage.

## Bring-up (suggested order, none of it done yet)
1. Without a cell, on USB: 3.3 V present, log on TP1 or USB. `i2c` scan: all addresses answer (the gauge only with a cell, the NFC tag 0x55 only while GPIO13 is high)? CC lines: log line `CC … mV: source offers … mA` about a second after plugging in; try a 500 mA port, a 1.5 A and a 3 A charger, a Power Delivery charger, both plug orientations.
2. Charger: log line `BQ25895 part 0x7`; read back REG04/REG06/REG07 after start (expected 0x1B, 0x42 for 4.096 V with the reset value of the low bits, watchdog bits 0).
3. Cell in: gauge answers, `Configured for 3500 mAh`; charge current with a multimeter ≤ 1.75 A; input limit follows the charger used.
4. Strip output without a strip: switch on → log `nothing connected`, VLED on TP7 stays low. Then a resistor (22 Ω): check VLED = 4.99 V − V(DAC) − 0.383 × V(ISENSE) (R9 23.7 kΩ, R23 470 kΩ) and the current reading against a multimeter (TP4: 1.25 V/A).
5. Short test: a wire across J3, switch on → log `Short circuit`, strip off. Then short a lit strip: off after 1–2 s.
6. Real strip: set the brightness with "+" held at full (see above), then tune `gain_mohm()` and `k_step_max_mv` in `light_driver.cpp` (oscillation → smaller, sluggish fades → larger).
7. NFC (`nfc.cpp`, `CONFIG_LK_NFC_TAG`): at each start the firmware writes the Matter pairing payload (the QR code's `MT:` text as an NDEF URI record) into the tag if it differs, then removes the tag's supply; the payload is never logged. The tag's supply is switched on with the I2C bus locked for 3 ms (NXP errata: the tag pulls SDA/SCL low while starting; with a scope on the bus, check that the pulse ends within that time). Check: log line of the write, the I2C bus still works with GPIO13 off (if not: keep it high, 195 µA), a phone reads the tag through the enclosure (trim C28), and whether the Home app offers pairing from it. Never run.
8. Noise by ear at every brightness, on battery and on USB. If the strip stays dark at the lowest levels, raise `LK_STRIP_MIN_PULSE_NS`.
9. USB-C directly at a computer and at a USB-C charger with the cell inserted: the charge LED lights.
10. Anti-parallel strip: check commutation on the scope (both halves, different forward voltages), then standby current, light sleep wake-up by every button and by INT_N.

## Files
- `main/app_main.cpp`: Matter node, light endpoint (Dimmable or Colour Temperature), attribute and identify callbacks
- `main/light_driver.cpp`: strip task (converter, DAC, current regulation, H-bridge, polarity test, fades), brightness cap, identify effects
- `main/battery.cpp`: measurement task, charging rules, Power Source cluster, brightness cap and deep-discharge protection
- `main/charger.cpp`, `main/gauge.cpp`, `main/usbc.cpp`, `main/i2c_bus.cpp`: BQ25895, MAX17260, CC lines on the ADC, I2C bus
- `main/button.cpp`: four buttons
- `main/ota.cpp`, `main/diag.cpp`: as in version 1
- `sim/`: runs the polarity test and the regulation on a computer against a simple strip model (usage in `gen.py`)
- `sdkconfig.defaults`: as version 1 (0.2.0), plus product ID 0x8002 and the console on UART0 TX only
