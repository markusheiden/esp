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
- **Ein:** BOOST_EN=1 → 3 ms warten → PWM blendet per Hardware-Fade ein (Taster: 500 ms). **Aus:** PWM blendet auf 0 aus → danach BOOST_EN=0.
- **Matter On/Off:** Die Firmware setzt `OnOffTransitionTime` auf 0,5 s. Dann fährt das SDK die Helligkeit selbst hoch und runter; Controller (z. B. Home Assistant) können den Wert ändern. Helligkeitsänderungen werden über 200 ms überblendet, auch die vielen kleinen Schritte eines Matter-Übergangs.
- **Identify** (z. B. „Identifizieren“ in Home Assistant oder Apple Home): Die Kette blinkt im 0,5-s-Takt, bis die Identify-Zeit abläuft. TriggerEffect: Blink (1×), Breathe (15× weich), Okay (2× kurz), Channel Change (8 s hell), Finish/Stop. Danach stellt sie den vorherigen Zustand wieder her. Bei leerem Akku wird Identify ignoriert.
- Solange die Kette leuchtet, ist Light Sleep gesperrt (PM-Lock). Ist sie aus, schläft der Chip zwischen den Thread-Polls (1 s).
- Die Akkumessung läuft alle 60 s und meldet BatVoltage, BatPercentRemaining, BatChargeLevel und BatChargeState.
- **Unter 3,55 V** (ohne USB) begrenzt die Firmware die Helligkeit auf 40 % (über 3 s übergeblendet) und meldet „Warnung“. Das entlastet den Akku. Die Begrenzung endet ab 3,7 V oder mit USB (Hysterese, weil die Spannung mit weniger Last wieder steigt). Das Matter-Level bleibt dabei unverändert, nur die Kette ist dunkler.
- **Unter 3,3 V** (ohne USB) blendet die Firmware die Kette über 30 s aus, statt hart abzuschalten, und meldet „kritisch“. Einschalten wird dann abgelehnt. Ab 3,5 V oder mit USB ist sie wieder freigegeben. Die Schutzschaltung trennt erst bei 2,50 V.
- Alle Schwellen und Zeiten stehen in `idf.py menuconfig` → *Lichterkette*.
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

Die App ist ca. 1,69 MB groß, das sind 86 % der OTA-Partition (1,875 MB) bei Log-Level INFO.

Nach dem Wechsel auf Rollback (30.11.2026) einmal komplett per USB flashen (`idf.py flash`), weil der neue Bootloader nötig ist. Ein OTA-Update tauscht nur die App.

## OTA-Updates
- Matter-OTA-Requestor ist an. Provider ist der **Home Assistant Matter Server** (Apple Home verteilt kein OTA für unzertifizierte Geräte).
- Jeder Build erzeugt zusätzlich `build/lichterkette-ota.bin`: die App mit Matter-OTA-Header (VID 0xFFF1, PID 0x8001, Versionsnummer, Versionstext, SHA-256). Prüfen mit `python3 $ESP_MATTER_PATH/connectedhomeip/connectedhomeip/src/app/ota_image_tool.py show build/lichterkette-ota.bin`.
- **Version:** Matter vergleicht nur die Zahl `PROJECT_VER_NUMBER`. Sie muss bei jedem Release steigen. Sie steht mit dem Versionstext in `CMakeLists.txt` und wird im Release-Commit hochgezählt (CMake übernimmt die Änderung beim nächsten `idf.py build` automatisch).
- **Rollback:** Eine neue Firmware startet „auf Probe“. `main/ota.cpp` bestätigt sie, sobald das Gerät wieder im Thread-Netz ist (ungekoppelt: sobald der Matter-Server läuft). Gelingt das nicht binnen 600 s oder stürzt sie vorher ab, startet wieder die vorherige Firmware.
- Ein Update dauert einige Minuten, weil das Gerät als ICD nur zeitweise empfängt (geschätzt, nicht gemessen).
- **Auf Hardware noch nicht getestet.** Test: v1 flashen und koppeln, v2 (`PROJECT_VER_NUMBER` 2) per OTA einspielen → im Log „Neue Firmware bestätigt“. Rollback: v3 einspielen und direkt danach den Border Router vom Netz nehmen → nach 600 s startet v2 wieder.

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
- `main/app_main.cpp`: Matter-Node, Dimmable-Light-Endpunkt, Attribut- und Identify-Callbacks
- `main/light_driver.cpp`: Boost und PWM mit Einschaltreihenfolge, Hardware-Fades, PM-Lock, Helligkeitsbegrenzung, Identify-Effekte
- `main/battery.cpp`: ADC, Power Source Cluster, Helligkeitsbegrenzung und Tiefentladeschutz
- `main/ota.cpp`: Bestätigung bzw. Rollback nach einem OTA-Update
- `main/button.cpp`: Taster (an/aus, Werksreset)
- `sdkconfig.defaults`: H2, Thread-MTD, Light Sleep, ICD-Parameter, VID/PID, OTA-Image, Rollback
