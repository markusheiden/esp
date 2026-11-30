# Lichterkette-FW: Matter over Thread für das Akku-Vorschaltgerät (ESP32-H2)

Gerätetyp **Dimmable Light** mit **Power Source**-Cluster (Akku, wiederaufladbar). Das Gerät läuft als Matter-ICD (Sleepy End Device).

> Gebaut mit esp-matter `main` @ `d6e9332` (27.11.2026) und ESP-IDF **v6.0.2** (30.11.2026, ohne Fehler). Auf echter Hardware ist die Firmware noch **nicht getestet**.

## Pinbelegung (über `idf.py menuconfig` → *Lichterkette* änderbar)
| GPIO | Funktion |
|---|---|
| 10 | LED_PWM → Gate Q2 (AO3400), 2 kHz, 12 Bit, quadratische Helligkeitskurve |
| 11 | BOOST_EN → TPS61023 EN |
| 1 | VBAT_SENSE (Vbat/2, ADC1) |
| 4 | VBUS_SENSE (Vbus/2, ADC1) → Ladeanzeige |
| 9 | Taster: kurz = an/aus, 10 s halten = Werksreset |

## Verhalten
- **Ein:** BOOST_EN=1 → 3 ms warten → PWM. **Aus:** PWM 0 → BOOST_EN=0.
- Solange die Kette leuchtet, ist Light Sleep gesperrt (PM-Lock). Ist sie aus, schläft der Chip zwischen den Thread-Polls (1 s).
- Die Akkumessung läuft alle 60 s und meldet BatVoltage, BatPercentRemaining, BatChargeLevel und BatChargeState.
- **Unter 3,3 V** (ohne USB) schaltet die Firmware die Kette ab und meldet „kritisch“. Einschalten wird dann abgelehnt. Ab 3,5 V oder mit USB ist sie wieder freigegeben.
- Nach einem Neustart stellt die Firmware den letzten Zustand und die letzte Helligkeit wieder her (StartUpOnOff/StartUpCurrentLevel = null).

## Einrichten (einmalig)
Lokal unter `~/esp` (neben einem eventuell vorhandenen ESP-IDF 5.5.x):
```bash
cd ~/esp
git clone --depth 1 --branch v6.0.2 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git esp-idf-v6.0.2
cd esp-idf-v6.0.2 && ./install.sh esp32h2 && cd ..

git clone https://github.com/espressif/esp-matter.git && cd esp-matter
git checkout d6e9332            # oder neuer; dann die geforderte IDF-Version in der README prüfen
git submodule update --init --depth 1
cd connectedhomeip/connectedhomeip && ./scripts/checkout_submodules.py --platform esp32 linux --shallow && cd ../..
./install.sh
```
Auf Apple Silicon braucht `install.sh` Rosetta (`softwareupdate --install-rosetta`), weil `zap-cli` nur als x86-Binary vorliegt. Damit baut es die Host-Tools chip-tool und chip-cert nach `connectedhomeip/connectedhomeip/out/host`. Ohne Rosetta `./install.sh --no-host-tool` verwenden; für die Firmware selbst braucht man die Host-Tools nicht.

## Bauen & Flashen
```bash
. ~/esp/esp-idf-v6.0.2/export.sh && . ~/esp/esp-matter/export.sh
# gn aus esp-matter vor ein evtl. per Homebrew installiertes gn stellen (Homebrew-gn ist x86_64, ohne Rosetta scheitert sonst die CMake-Konfiguration)
export PATH="$ESP_MATTER_PATH/connectedhomeip/connectedhomeip/.environment/cipd/packages/pigweed:$PATH"
cd firmware
idf.py set-target esp32h2      # nur beim ersten Mal
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor     # USB-C direkt (USB-Serial-JTAG des H2)
```
Falls der Chip nicht in den Download-Modus geht: BOOT gedrückt halten, RESET kurz drücken, BOOT loslassen.

Die App ist ca. 1,68 MB groß, das sind 85 % der OTA-Partition (1,875 MB) bei Log-Level INFO.

## Koppeln mit Apple Home
- Du brauchst einen Thread Border Router, zum Beispiel einen HomePod mini oder ein Apple TV 4K (2. Gen. oder neuer).
- Die Firmware nutzt die Test-Zugangsdaten von esp-matter. Den Kopplungscode zeigt das Log beim Start (`SetupQRCode` / Manual Pairing Code). Der Standardcode ist **3497-011-2332**.
- Apple Home warnt vor einem „nicht zertifizierten Zubehör“: *Trotzdem hinzufügen*.
- Für mehrere Geräte brauchst du eigene Discriminator/Passcodes. Die erzeugst du mit `esp-matter-mfg-tool`, sonst stören sich die Geräte beim Koppeln.

## Strom sparen prüfen
1. Nach dem Koppeln `CONFIG_LOG_DEFAULT_LEVEL_WARN=y` setzen (menuconfig → Log). Debug-Ausgaben verhindern sonst zum Teil den Light Sleep.
2. Den Strom bei ausgeschalteter Kette am Akku messen. Mit 1 s Poll-Intervall sollte er im Mittel deutlich unter 1 mA liegen. Ein höherer Wert spricht meist für Logs oder ein offenes USB-Kabel.
3. Kommt es nicht auf Reaktionszeit an, kannst du `CONFIG_ICD_SLOW_POLL_INTERVAL_MS` erhöhen (2000 oder 3000). Das spart Strom, dafür reagiert die Kette entsprechend langsamer.

## Dateien
- `main/app_main.cpp`: Matter-Node, Dimmable-Light-Endpunkt, Attribut-Callbacks
- `main/light_driver.cpp`: Boost und PWM mit Einschaltreihenfolge und PM-Lock
- `main/battery.cpp`: ADC, Power Source Cluster, Tiefentladeschutz
- `main/button.cpp`: Taster (an/aus, Werksreset)
- `sdkconfig.defaults`: H2, Thread-MTD, Light Sleep, ICD-Parameter
