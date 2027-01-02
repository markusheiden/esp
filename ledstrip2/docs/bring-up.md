# Bring-up

[← LED strip version 2](../README.md)

> [!WARNING]
> **Work in progress.** Nothing described here has been built or has run on hardware yet.

Suggested order for the first board; none of it is done yet. Source files are in [`../firmware/main/`](../firmware/main/).

1. Without a cell, on USB: 3.3 V present, log on USB (or on TP1 with `sdkconfig.tp1`, see [Setup, build & flash](../firmware/README.md#setup-build--flash)). `i2c` scan: all addresses answer (the gauge only with a cell, the NFC tag 0x55 only while GPIO13 is high)? CC lines: log line `CC … mV: source offers … mA` about a second after plugging in; try a 500 mA port, a 1.5 A and a 3 A charger, a Power Delivery charger, both plug orientations.
2. Charger: log line `BQ25628E part 0x4 rev 2`; read back after start with USB (16-bit registers, low byte first): ICHG 0x02 = 0x0560 (1720 mA), VREG 0x04 = 0x0CD0 (4.10 V), IINDPM 0x06 = 0x0190 (500 mA) or 0x0960 (3 A), ITERM 0x12 = 0x0030 (60 mA), 0x16 = 0xA0 (charging on, watchdog off), 0x1A = 0x01, 0x23 = 0x7C. On battery ICHG is 0x0100 (320 mA) and IINDPM 0x0190. End of charge: the log must change from charging to full, and the green LED must light.
3. Cell in: gauge answers, `Configured for 3500 mAh` with Config 0xA210 (thermistor TH2 selected); its current is positive while charging, negative on battery and agrees with a multimeter, its temperature follows a finger on TH2; charge current with a multimeter ≤ 1.72 A; input limit follows the charger used.
4. Strip output without a strip: switch on → log `nothing connected`, VLED on TP7 stays low. Then a resistor (22 Ω): check VLED = 4.99 V − V(DAC) − 0.383 × V(ISENSE) (R9 23.7 kΩ, R23 470 kΩ) and the current reading against a multimeter (TP4: 1.25 V/A), also at the lowest regulated current of 12 mA (15 mV at TP4), where the ADC's error counts most.
5. Short test: a wire across J3, switch on → log `Short circuit`, strip off. Then short a lit strip: off after 1–2 s, also after it has been lit for a minute (then the chip sleeps between its looks at the strip).
6. Real strip: set the brightness with "+" held at full (see [Brightness](behaviour.md#brightness)), then tune `gain_mohm()` and `k_step_max_mv` in `light_driver.cpp` (oscillation → smaller, sluggish fades → larger).
7. NFC (`nfc.cpp`, `CONFIG_LK_NFC_TAG`): at each start the firmware writes the Matter pairing payload (the QR code's `MT:` text as an NDEF URI record) into the tag if it differs, then removes the tag's supply; the payload is never logged. The tag's supply is switched on with the I2C bus locked for 3 ms (NXP errata: the tag pulls SDA/SCL low while starting; with a scope on the bus, check that the pulse ends within that time). Check: log line of the write, the I2C bus still works with GPIO13 off (if not: keep it high, 195 µA), a phone reads the tag through the enclosure (trim C28), and whether the Home app offers pairing from it. Never run.
8. Noise by ear at every brightness, on battery and on USB. If the strip stays dark at the lowest levels, raise `LK_STRIP_MIN_PULSE_NS`.
9. USB-C directly at a computer and at a USB-C charger with the cell inserted: the charge LED lights.
10. Anti-parallel strip: check commutation on the scope (both halves, different forward voltages), then standby current, light sleep wake-up by every button (press each one several times, more than 5 s apart) and by INT_N.
11. **Light sleep** (new in 0.3.6, on battery, log on TP1 with `sdkconfig.tp1`; the log itself keeps the chip awake a little, so measure currents with the normal build):
    - Strip off: with an ammeter in the cell lead (the peaks of the Thread polls need an average over several seconds) compare with the 11 µA of the board without the ESP plus 25 µA for the ESP in sleep. If the ESP stays near 85 µA, something still holds the peripheral domain on (`CONFIG_ESP_SLEEP_DEBUG` with `esp_sleep_set_sleep_context()` shows which domains went off).
    - If buttons, I2C, ADC or Thread fail after sleep, set `CONFIG_PM_POWER_DOWN_PERIPHERAL_IN_LIGHT_SLEEP=n`: costs 60 µA, everything else works as before.
    - Strip lit and settled, once at full (pins held) and once at the lowest brightness (PWM in sleep): scope on HB_A and VLED. The pin must not drop out when the chip falls asleep or wakes; HB_A keeps its 23.4 kHz at low brightness.
    - Look for flicker at a few Hz: the DAC's reference is the 3.3 V rail, which moves a little when the chip wakes (estimate: up to 2 % brightness for about 5 ms). If it is visible, raise `k_rest_ms` or keep the lock.
    - Current of the board with the strip lit, minus the strip's share, for `LK_BASE_CURRENT_MA` (estimate 6 mA).
