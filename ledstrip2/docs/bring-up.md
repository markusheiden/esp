# Bring-up

[← LED strip version 2](../README.md)

> [!WARNING]
> **Work in progress.** Nothing described here has been built or has run on hardware yet.

Suggested order for the first board; none of it is done yet. Source files are in [`../firmware/main/`](../firmware/main/).

1. Without a cell, on USB: 3.3 V present, log on TP1 or USB. `i2c` scan: all addresses answer (the gauge only with a cell, the NFC tag 0x55 only while GPIO13 is high)? CC lines: log line `CC … mV: source offers … mA` about a second after plugging in; try a 500 mA port, a 1.5 A and a 3 A charger, a Power Delivery charger, both plug orientations.
2. Charger: log line `BQ25895 part 0x7`; read back REG04/REG06/REG07 after start (expected 0x1B, 0x42 for 4.096 V with the reset value of the low bits, watchdog bits 0).
3. Cell in: gauge answers, `Configured for 3500 mAh`; charge current with a multimeter ≤ 1.75 A; input limit follows the charger used.
4. Strip output without a strip: switch on → log `nothing connected`, VLED on TP7 stays low. Then a resistor (22 Ω): check VLED = 4.99 V − V(DAC) − 0.383 × V(ISENSE) (R9 23.7 kΩ, R23 470 kΩ) and the current reading against a multimeter (TP4: 1.25 V/A), also at the lowest regulated current of 12 mA (15 mV at TP4), where the ADC's error counts most.
5. Short test: a wire across J3, switch on → log `Short circuit`, strip off. Then short a lit strip: off after 1–2 s.
6. Real strip: set the brightness with "+" held at full (see [Brightness](behaviour.md#brightness)), then tune `gain_mohm()` and `k_step_max_mv` in `light_driver.cpp` (oscillation → smaller, sluggish fades → larger).
7. NFC (`nfc.cpp`, `CONFIG_LK_NFC_TAG`): at each start the firmware writes the Matter pairing payload (the QR code's `MT:` text as an NDEF URI record) into the tag if it differs, then removes the tag's supply; the payload is never logged. The tag's supply is switched on with the I2C bus locked for 3 ms (NXP errata: the tag pulls SDA/SCL low while starting; with a scope on the bus, check that the pulse ends within that time). Check: log line of the write, the I2C bus still works with GPIO13 off (if not: keep it high, 195 µA), a phone reads the tag through the enclosure (trim C28), and whether the Home app offers pairing from it. Never run.
8. Noise by ear at every brightness, on battery and on USB. If the strip stays dark at the lowest levels, raise `LK_STRIP_MIN_PULSE_NS`.
9. USB-C directly at a computer and at a USB-C charger with the cell inserted: the charge LED lights.
10. Anti-parallel strip: check commutation on the scope (both halves, different forward voltages), then standby current, light sleep wake-up by every button and by INT_N.
