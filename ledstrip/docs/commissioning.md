# Factory data and commissioning

[← LED strip version 1](../README.md)

How a board gets its Matter identity and how it is added to Apple Home. Paths are relative to [`../firmware/`](../firmware/).

## Before you start
- You need a Thread border router, for example a HomePod mini or an Apple TV 4K (2nd gen. or newer).
- Credentials are test-only: VID 0xFFF1, PID 0x8001, own PAI signed by the SDK test PAA (`Chip-Test-PAA-FFF1`), certification declaration signed with the SDK test CD key. Apple Home warns about an "uncertified accessory": *Add Anyway*.

## Factory partition
- Each board has its own factory partition (`fctry` at 0x3E0000) with its own passcode, discriminator, serial number (LK-001…) and DAC. The firmware reads its identity only from there; **a board without a flashed factory partition cannot be commissioned.**
- Generate: `factory/gen_factory.sh [count] [first number]` (default 6 boards). Needs `esp-matter-mfg-tool` (`python3 -m venv ~/esp/mfg-venv && ~/esp/mfg-venv/bin/pip install esp-matter-mfg-tool`) and the chip-cert built in esp-matter. Output in `factory/out/<serial>/` (git-ignored, back it up): `*-partition.bin`, `*-qrcode.png` (print as a sticker) and `*-onb_codes.csv` (QR payload, manual pairing code, discriminator, passcode).
- Flash once per board (the app and OTA updates never touch it): `esptool --chip esp32h2 -p <port> write-flash 0x3E0000 factory/out/LK-001/<uuid>-partition.bin`. Check it with `esptool --chip esp32h2 -p <port> verify-flash 0x3E0000 <same file>`. The startup log does **not** show the pairing code (the factory data provider does not print it); take it from `*-onb_codes.csv`.
- **Board ↔ serial:** board 2 (first working board) = LK-001 (flashed 2026-12-16). Board 3 (USB only worked after reflowing the module) = LK-002 (flashed 2026-12-25). Board 4 = LK-003 (flashed 2026-12-27). Board 5 = LK-004 (flashed 2026-12-27). Board 6 = LK-005 (flashed 2026-12-27). Board 7 = LK-006 (reserved, not flashed yet).

## Adding a board
- **Adding without a QR code:** Home app → **+** → *Add Accessory* → *More options…*. The iPhone lists Matter accessories nearby that advertise over Bluetooth; pick the board and type the 11-digit manual pairing code (column `manualcode` in `factory/out/<serial>/*-onb_codes.csv`). Matter always needs the setup code (PASE proves both sides know it); there is no pairing without it. The codes stay out of the repository on purpose (`factory/out/` is git-ignored); keep a copy, e.g. on a label inside the enclosure.
- **Commissioning window:** the board advertises over Bluetooth for 15 minutes after a start (`CONFIG_CHIP_DISCOVERY_TIMEOUT_SECS=900`) as long as it is not commissioned. Missed it: press RESET. Once it is in a home, advertising stops ("Fabric already commissioned").
- **Further controllers** (e.g. Home Assistant): in the Home app, accessory settings → *Turn On Pairing Mode*; this gives a temporary code. Back to the factory code: factory reset (hold the button for 10 s), then add it again.
- **NFC:** the ESP32-H2 has no NFC. The board could only offer NFC with an extra NFC tag IC and antenna; a passive NFC sticker with the setup payload (`qrcode` column, `MT:…`) on the enclosure is possible, but untested with Apple Home.
