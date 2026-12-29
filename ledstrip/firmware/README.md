# LED strip firmware: Matter over Thread for the battery driver (ESP32-H2)

Device type **Dimmable Light** with a **Power Source** cluster (battery, rechargeable). The device runs as a Matter ICD (sleepy end device).

> Built with esp-matter `main` @ `d6e9332` (2026-11-27) and ESP-IDF **v6.0.2** (2026-11-30, without errors). The firmware has **not been tested** on real hardware yet.

## Pin assignment (changeable via `idf.py menuconfig` → *Fairy light driver*)
| GPIO | Function |
|---|---|
| 10 | LED_PWM → gate Q2 (AO3400), 23.4 kHz, 12 bit, quadratic brightness curve, capped at `LK_MAX_DUTY_PCT` |
| 11 | BOOST_EN → TPS61023 EN |
| 1 | VBAT_SENSE (Vbat/2, ADC1) |
| 4 | VBUS_SENSE (Vbus/2, ADC1) → USB present |
| 12 | CHG_STAT ← MCP73833 STAT1 via Schottky (low = charging), pull-up only while USB is present |
| 5 | DONE_STAT ← MCP73833 STAT2 via Schottky (low = full); both high with USB = standby or temperature/timer fault. With the rework for permanent USB: → THERM (low = charging paused) |
| 9 | Button: short = on/off, hold 10 s = factory reset |

## Behaviour
- **On:** BOOST_EN=1 → wait 3 ms → PWM fades in via hardware fade (button: 500 ms). **Off:** PWM fades out to 0 → then BOOST_EN=0.
- **Matter On/Off:** The firmware sets `OnOffTransitionTime` to 0.5 s. The SDK then ramps the brightness up and down itself; controllers (e.g. Home Assistant) can change the value. Brightness changes are cross-faded over 200 ms, including the many small steps of a Matter transition.
- **Identify** (e.g. "Identify" in Home Assistant or Apple Home): the chain blinks at a 0.5 s rate until the identify time runs out. TriggerEffect: Blink (1×), Breathe (15× smooth), Okay (2× short), Channel Change (8 s bright), Finish/Stop. Afterwards it restores the previous state. With an empty battery, Identify is ignored.
- While the chain is lit, light sleep is blocked (PM lock). When it is off, the chip sleeps between the Thread polls: every 500 ms when idle, every 200 ms for 5 s after any activity (`CONFIG_ICD_SLOW_POLL_INTERVAL_MS`, `CONFIG_ICD_ACTIVE_MODE_THRESHOLD_MS`). A command therefore waits at most about 0.5 s for the next poll; follow-up commands go through faster. Until 2026-12-16 the slow poll was 1 s with a 1 s active window.
- While **USB power** is present (Vbus > 3 V, checked at startup and every 60 s), light sleep is blocked as well: energy does not matter then, and the USB-Serial-JTAG (log, esptool) only works while the chip is awake. `CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION` alone was not enough: it watches the host's USB frames, which stop when macOS suspends the idle port, and then the board went silent until RESET.
- The battery measurement runs every 60 s and reports BatPercentRemaining, BatChargeLevel, BatChargeState and BatTimeRemaining when they change. BatVoltage is only stored since 0.2.0: the spec forbids reporting its changes, so controllers see a new voltage when they read it.
- **Sag correction:** under load Vbat sags by the resistance of cell, holder, Q3 and trace times the battery current. At every switch-on from fully off on battery the firmware learns that resistance (Vbat just before the boost starts vs. 2 s later, divided by the modelled battery current; averaged with the previous value, kept in NVS, default `LK_BAT_R_DEFAULT_MOHM`). On battery the percentage and the 3.55 V cap use Vbat + R × I; the 3.3 V cut-off uses the raw loaded voltage. The resistance is in units of the current model, so a wrong `LK_CHAIN_CURRENT_MA` cancels out (board 2 learned about 1 Ω with the default 200 mA). Learning is skipped on USB, below 10 % load, and for drops under 15 mV or over 600 mV.
- **On USB with the chain lit** the battery current is unknown (the charger supplies part of it), so the percentage holds the last value measured with the chain off. While lit, USB is checked every 5 s (`LK_USB_CHECK_INTERVAL_S`), so plugging in or out switches the mode within seconds.
- **Below 3.55 V** the firmware caps the brightness at 40 % (faded over 3 s) and reports "warning". This relieves the battery. The cap ends at 3.7 V (hysteresis, because the voltage recovers with less load). The Matter level stays unchanged; only the chain is dimmer.
- **At 10 % charge** on battery (`LK_RESERVE_PCT`, since 0.3.0) the firmware fades the chain out over up to 30 s and reports "critical". The rest is a reserve: at 0.3 mA standby it lasts about 7 weeks. Switching on is refused until 20 % (`LK_RESERVE_RELEASE_PCT`) or until USB charges the cell. The percentage is an estimate from the voltage, so the real switch-off is somewhere around 8–17 %.
- **Below 3.3 V** (safety net, also on USB) the firmware fades the chain out over up to 30 s (less when dimmed, see *PWM frequency*) instead of switching off hard, and reports "critical". Switching on is then refused. From 3.5 V it is allowed again. The protection circuit only disconnects at 2.50 V.
- The two voltage limits apply **with USB too**: USB only reaches the chain through the charger (max. ~590 mA, much less while the cell is below ~3 V), so a nearly empty cell would still have to carry the boost load. At startup the battery is therefore checked before the light state is restored; below 3.3 V, or without USB at 10 % or less, the chain stays off and OnOff is reported as off.
- **Remaining runtime** (`BatTimeRemaining`, shown by Home Assistant): estimated as state of charge × capacity divided by the average battery current. The board does not measure current, so the firmware uses a model: standby 300 µA; with the chain lit, 15 mA base current plus chain current × PWM share × 4.5 V / (Vbat × 90 %). With USB the value is empty. It is recomputed every 60 s and 2 s after each brightness change, rounded to minutes (< 2 h), 10 minutes (< 2 days) or hours. Example with the default values (3500 mAh since 0.2.1, before 2000; full): chain fully on about 11 h until the 10 % reserve, standby about 16 months until empty. 
- **For accurate values, measure once** and enter in menuconfig: chain current at 100 % PWM duty on 4.5 V (`LK_CHAIN_CURRENT_MA`, measured with the chain directly on 4.5 V, default 200 mA), battery capacity (`LK_BATTERY_CAPACITY_MAH`), standby current (`LK_STANDBY_UA`, see "Checking power consumption").
- All thresholds and times are in `idf.py menuconfig` → *Fairy light driver*.
- **Permanent USB:** see the section below.
- **Maximum duty:** 100 % in the app is `LK_MAX_DUTY_PCT` PWM duty (default 50 %); all levels are scaled to it. At 100 % duty board 2 lost 0.2 V across Q3 (AO3401A), which got very hot, and the battery reading fell from 99 % to 50 %; at 50 % Q3 stays cool and the reading drops to about 81 %.
- **PWM frequency:** 23.4 kHz since 0.2.0 (`LK_PWM_FREQ_HZ`), above the audible range. At 2 kHz all boards whined while the chain was lit; at 23.4 kHz the noise is gone and the chain still lights at 1 % (checked by the owner 2026-12-28). One PWM count is then only 10 ns, so the brightness curve starts at a shortest pulse of 200 ns (`LK_PWM_MIN_PULSE_NS`); raise it if the chain stays dark at the lowest levels. The LEDC hardware holds a fade step for at most 1023 periods (44 ms), so very slow fades end sooner when the chain is dimmed.
- **Diagnostics in Matter** (since 0.2.0): serial number (LK-001…), boot reason, operating hours, Thread counters, and vendor, model and firmware version in Thread's network diagnostics. Matter has no value for a crash: a panic is reported as "software reset", a watchdog as such.
- **Direct USB-C connection** (Mac, USB-C charger): until 0.1.0 a running board with its cell fitted was not even recognized. The pull-up on D+ feeds about 2.5 V into VBUS through the ESD diode in U6, and a USB-C port switches VBUS on only while it is below 0.8 V. Hubs and USB-A ports with permanent VBUS do not care. Since 0.2.0 the USB pads are off while the board runs on battery (not yet confirmed on a board, 2026-12-29). Permanent fix in hardware: lift pin 5 (VBUS) of U6, the middle pin on the side facing the antenna; the chip still clamps the data lines to ground through its internal diode. Boards with older firmware, and boards in download mode: use a hub, or remove the cell, plug in, then insert the cell.
- After a restart the firmware restores the last state and the last brightness (StartUpOnOff/StartUpCurrentLevel = null).

## Permanent USB (charge hold, optional rework)

The MCP73833 always charges to 4.2 V and starts again at 4.05 V (96.5 %; the AMI version has no safety timer). That is safe, but a cell that stays plugged in for months sits at 85–100 % and ages faster. The firmware cannot change this on the unmodified board.

With one diode removed and one wire added, the firmware can pause the charger (since 0.3.0): THERM below 0.25 V suspends the charge (datasheet DS22005B, 5.1.4). For the first 24 h on USB (`LK_USB_HOLD_AFTER_H`) the cell is charged fully as before; after that it is kept at about 65–80 % (`LK_USB_HOLD_START_MV`, `LK_USB_HOLD_STOP_MV`) until the next unplug or restart. **Not tried on a board yet**; the switching logic was checked with a cell model.

Flash 0.3.0 or later **first**: older firmware switches a pull-up onto the pin, which shifts the charger's temperature window. Then, without USB and with the cell removed:

```
 board seen from the top, antenna up

   |                      |
   | TH1 [o]=[ ]          |   left edge, about 40 mm below the top edge
   |      |               |   left pad = THERM (the right one is GND)
   |      | thin insulated wire, about 45 mm
   |      |               |
   | D4  [ ]=[ ]          |   stays
   | D5  [ ] [o]          |   remove the diode, wire to its RIGHT pad (DONE_STAT)
   |      [USB-C]         |
```

Check before inserting the cell: TH1's left pad to GND still reads about 10 kΩ at room temperature, not 0 Ω. With USB the log then shows `Charge hold available (DONE_STAT wired to THERM)`; while charging is paused the status line says `(paused)` and both charge LEDs are off. The green LED still works, "full" is derived from the voltage. The firmware recognizes the wire by itself, so all boards run the same firmware.

## Setup (one-time)
Locally under `~/esp` (next to a possibly existing ESP-IDF 5.5.x):
```bash
cd ~/esp
git clone --depth 1 --branch v6.0.2 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git esp-idf-v6.0.2
cd esp-idf-v6.0.2 && ./install.sh esp32h2 && cd ..

git clone https://github.com/espressif/esp-matter.git && cd esp-matter
git checkout d6e9332            # or newer; then check the required IDF version in the README
git submodule update --init --depth 1
cd connectedhomeip/connectedhomeip && ./scripts/checkout_submodules.py --platform esp32 linux --shallow && cd ../..
./install.sh

. ./export.sh && <this folder>/patches/apply.sh     # fixes for the Matter SDK, safe to repeat; the build stops without them
```
On Apple Silicon, `install.sh` needs Rosetta (`softwareupdate --install-rosetta`), because `zap-cli` is only available as an x86 binary. With it, it builds the host tools chip-tool and chip-cert into `connectedhomeip/connectedhomeip/out/host`. Without Rosetta use `./install.sh --no-host-tool`; the firmware itself does not need the host tools.

## Build & flash
```bash
. ~/esp/esp-idf-v6.0.2/export.sh && . ~/esp/esp-matter/export.sh
# put gn from esp-matter before a gn possibly installed via Homebrew (Homebrew gn is x86_64; without Rosetta the CMake configuration fails otherwise)
export PATH="$ESP_MATTER_PATH/connectedhomeip/connectedhomeip/.environment/cipd/packages/pigweed:$PATH"
cd firmware
idf.py set-target esp32h2      # first time only
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor     # USB-C directly (USB-Serial-JTAG of the H2)
```
If the chip does not enter download mode: hold BOOT, press RESET briefly, release BOOT.

The app is about 1.69 MB, which is 86 % of the OTA partition (1.875 MB) at log level INFO.

After the switch to rollback (2026-11-30), flash once completely via USB (`idf.py flash`), because the new bootloader is required. An OTA update only replaces the app.

## OTA updates
- The Matter OTA requestor is enabled. The provider is the **Home Assistant Matter Server** (Apple Home does not distribute OTA for uncertified devices).
- Every build additionally produces `build/ledstrip-ota.bin`: the app with a Matter OTA header (VID 0xFFF1, PID 0x8001, version number, version string, SHA-256). Check it with `python3 $ESP_MATTER_PATH/connectedhomeip/connectedhomeip/src/app/ota_image_tool.py show build/ledstrip-ota.bin`.
- **Version:** Matter only compares the number `PROJECT_VER_NUMBER`. It must increase with every release. It is in `CMakeLists.txt` together with the version string and is bumped in the release commit (CMake picks up the change automatically on the next `idf.py build`).
- **Rollback:** a new firmware boots "on trial". `main/ota.cpp` confirms it as soon as the device is back on the Thread network (not commissioned: as soon as the Matter server is running). If that does not succeed within 600 s, or it crashes before that, the previous firmware starts again.
- **Releases via GitHub Actions** (`.github/workflows/ledstrip-firmware.yml`): every push/PR touching the firmware builds it in CI and uploads `ledstrip-<version>.ota` plus a full flash image as a workflow artifact. For a release: bump `PROJECT_VER` and `PROJECT_VER_NUMBER` in `CMakeLists.txt`, commit, then `git tag ledstrip-fw-v<PROJECT_VER> && git push --tags`. The workflow checks that the tag matches `PROJECT_VER`, that the OTA header carries the right version/VID/PID and that the number is higher than every earlier release, then creates a GitHub release with the `.ota` file, `ledstrip-<version>-full.bin` (complete image for the first USB flash at 0x0; erases NVS) and `SHA256SUMS`. CI pins ESP-IDF and the esp-matter commit (`IDF_VERSION`, `ESP_MATTER_SHA` in the workflow); keep them in sync with the line at the top of this README.
- An update takes a few minutes, because the device as an ICD only receives intermittently (estimated, not measured).
- **Not yet tested on hardware.** Test: flash and commission v1, install v2 (`PROJECT_VER_NUMBER` 2) via OTA → log shows "New firmware confirmed". Rollback: install v3 and right afterwards take the border router off the network → after 600 s v2 starts again.

## Commissioning with Apple Home
- You need a Thread border router, for example a HomePod mini or an Apple TV 4K (2nd gen. or newer).
- Each board has its own factory partition (`fctry` at 0x3E0000) with its own passcode, discriminator, serial number (LK-001…) and DAC. The firmware reads its identity only from there; **a board without a flashed factory partition cannot be commissioned.**
- Generate: `factory/gen_factory.sh [count] [first number]` (default 6 boards). Needs `esp-matter-mfg-tool` (`python3 -m venv ~/esp/mfg-venv && ~/esp/mfg-venv/bin/pip install esp-matter-mfg-tool`) and the chip-cert built in esp-matter. Output in `factory/out/<serial>/` (git-ignored, back it up): `*-partition.bin`, `*-qrcode.png` (print as a sticker) and `*-onb_codes.csv` (QR payload, manual pairing code, discriminator, passcode).
- Flash once per board (the app and OTA updates never touch it): `esptool --chip esp32h2 -p <port> write-flash 0x3E0000 factory/out/LK-001/<uuid>-partition.bin`. Check it with `esptool --chip esp32h2 -p <port> verify-flash 0x3E0000 <same file>`. The startup log does **not** show the pairing code (the factory data provider does not print it); take it from `*-onb_codes.csv`.
- **Board ↔ serial:** board 2 (first working board) = LK-001 (flashed 2026-12-16). Board 3 (USB only worked after reflowing the module) = LK-002 (flashed 2026-12-25). Board 4 = LK-003 (flashed 2026-12-27). Board 5 = LK-004 (flashed 2026-12-27). Board 6 = LK-005 (flashed 2026-12-27).
- **Adding without a QR code:** Home app → **+** → *Add Accessory* → *More options…*. The iPhone lists Matter accessories nearby that advertise over Bluetooth; pick the board and type the 11-digit manual pairing code (column `manualcode` in `factory/out/<serial>/*-onb_codes.csv`). Matter always needs the setup code (PASE proves both sides know it); there is no pairing without it. The codes stay out of the repository on purpose (`factory/out/` is git-ignored); keep a copy, e.g. on a label inside the enclosure.
- **Commissioning window:** the board advertises over Bluetooth for 15 minutes after a start (`CONFIG_CHIP_DISCOVERY_TIMEOUT_SECS=900`) as long as it is not commissioned. Missed it: press RESET. Once it is in a home, advertising stops ("Fabric already commissioned").
- **Further controllers** (e.g. Home Assistant): in the Home app, accessory settings → *Turn On Pairing Mode*; this gives a temporary code. Back to the factory code: factory reset (hold the button for 10 s), then add it again.
- **NFC:** the ESP32-H2 has no NFC. The board could only offer NFC with an extra NFC tag IC and antenna; a passive NFC sticker with the setup payload (`qrcode` column, `MT:…`) on the enclosure is possible, but untested with Apple Home.
- Credentials are test-only: VID 0xFFF1, PID 0x8001, own PAI signed by the SDK test PAA (`Chip-Test-PAA-FFF1`), certification declaration signed with the SDK test CD key. Apple Home warns about an "uncertified accessory": *Add Anyway*.

## Debugging over USB
- **Opening the serial port can reset the ESP** (reset reason `rst:0x15 USB_UART_HPSYS`). The USB-Serial-JTAG resets the chip when RTS is high and DTR low; tools that toggle the lines (idf.py monitor, a script that sets `dtr=False` before `rts`) pass through that state. A plain pyserial open that leaves DTR/RTS alone (`serial.Serial(port, 115200)`) does **not** reset (checked 2026-12-25 on boards 2 and 3): use it to look at a running board without losing its state. A logger that reconnects automatically with a resetting open resets the board every time the USB connection drops. On board 2 that happened when the chain switched on: the restored "on" state, a short USB dropout and the reconnect turned into a reset loop. Open the port once and keep it open.
- After `esptool` in manual download mode (hold BOOT, press RESET) the hard reset often ends in download mode again: press RESET alone.
- **Check that the firmware runs** after any work in download mode: `esptool --chip esp32h2 -p <port> --before no-reset --after no-reset read-mac` only answers while the ROM bootloader runs, i.e. the firmware does not. With the cell fitted, unplugging USB does not reset the board, so a board left in download mode stays there and shows "Not Responding" in Apple Home (board 2, 2026-12-25, for 3 hours). Also, on battery the USB console only answers while the chip is awake: after plugging in, the firmware notices USB within 60 s and turns light sleep off.
- **Is the board on the network?** `dns-sd -B _matter._tcp local.` lists one record per fabric (`<compressed fabric id>-<node id>`), registered via SRP at the border router; `dns-sd -L <instance> _matter._tcp local.` resolves it. Ledstrip boards carry the TXT values `SII=2500 SAI=2200 SAT=5000`. No record means the board is not on Thread or its firmware is not running. `dns-sd -G v6 <host>.local.` gives the address; `ping6` to it answers in about 300 ms on battery (500 ms poll).
- **Commissioning timeout in Apple Home:** the commissioning window (Bluetooth) closes 15 minutes after a start. Press RESET and add the board again.
- **Reset history:** at startup the log prints the reset reasons of the last 8 boots (newest first), the uptime of the previous run and its number of Thread detaches (`diag` tag). They live in RTC memory, which survives resets (also the one from opening the port) but not a power loss. A `BROWNOUT` or `PANIC` there means the board restarted on its own before the port was opened.
- **Matter from the Mac:** with a pairing code from Home (accessory settings → Turn On Pairing Mode), `chip-tool pairing code <node-id> <code>` adds the Mac as a second controller over the Apple border router; `chip-tool onoff on <node-id> 1` etc. then measure response times without USB.
- Panic output goes to UART0 (GPIO23/24), the primary console, not to USB. A reset with `Saved PC` in `esp_cpu_wait_for_intr` was not a crash.

## Checking power consumption
1. After commissioning, set `CONFIG_LOG_DEFAULT_LEVEL_WARN=y` (menuconfig → Log). Debug output otherwise partly prevents light sleep.
2. Measure the current at the battery with the chain switched off. With a 1 s poll interval, the average should be well below 1 mA. A higher value usually indicates logs or a connected USB cable. The 500 ms slow poll costs more than the earlier 1 s; measure and update `LK_STANDBY_UA`.
3. If response time does not matter, you can increase `CONFIG_ICD_SLOW_POLL_INTERVAL_MS` (1000 to 3000). That saves power, but the chain reacts correspondingly slower.

## Files
- `main/app_main.cpp`: Matter node, Dimmable Light endpoint, attribute and identify callbacks
- `main/light_driver.cpp`: boost and PWM with switch-on sequence, hardware fades, PM lock, brightness cap, identify effects
- `main/battery.cpp`: ADC, Power Source cluster, remaining runtime, brightness cap and deep-discharge protection
- `main/ota.cpp`: confirmation or rollback after an OTA update
- `main/button.cpp`: button (on/off, factory reset)
- `main/diag.cpp`: reset reasons, Thread detaches and previous uptime in RTC memory, printed at startup
- `sdkconfig.defaults`: H2, Thread MTD, light sleep, ICD parameters, VID/PID, OTA image, rollback
