# Lichterkette-Matter: Akku-Vorschaltgerät für 4,5-V-LED-Lichterketten

Übergabe aus einer claude.ai-Session (29./30.11.2026). Teleport war nicht möglich, deshalb steht der Kontext hier.
Repo: github.com/markusheiden/esp (Wurzel `~/projects/esp`, dieses Projekt unter `lichterkette/`). Toolchain lokal: `~/esp/esp-idf-v6.0.2`, `~/esp/esp-matter` (Host-Tools chip-tool/chip-cert unter `connectedhomeip/connectedhomeip/out/host`, brauchen Rosetta).

## Ziel
Ein Matter-Gerät (Apple Home), das handelsübliche 4,5-V-Lichterketten (für 3×AA, ohne Effekte) aus einem 1S-Li-Ion-Akku versorgt, schaltet und dimmt. Nur ESP-Lösungen. Monatelanger Standby.

## Festgelegte Entscheidungen
- MCU: **ESP32-H2-MINI-1-N4**, Matter over **Thread** als ICD/Sleepy End Device (SIT, Slow Poll 1 s). Kein Wi-Fi, weil es im Standby zu viel Strom zieht.
- Laden: TP4056 (R_PROG 2k → ~580 mA) über USB-C (5k1 an CC1/CC2), LEDs CHRG/STDBY
- Akkuschutz: DW01A + FS8205A auf der Minus-Seite (BAT_N ≠ GND)
- 3,3 V: RT9080-33 (Iq 2 µA) aus VBAT. Das Modul-Pin VBAT (15) liegt an 3V3.
- 4,5 V: MT3608-Boost, FB 649k/100k → 4,49 V. Hochohmiger Teiler, damit wenig Leckstrom fließt.
- Schalten/Dimmen: AO3400A low-side in der Minus-Leitung der Kette, PWM 2 kHz. Grund: Bei BOOST_EN=0 liegt am Boost-Ausgang trotzdem Vbat−Vf an.
- GPIO10 LED_PWM, GPIO11 BOOST_EN, GPIO1 Vbat/2 (1M/1M), GPIO4 Vbus/2 (100k/100k), GPIO9 BOOT/Taster, GPIO8 10k Pull-up, USB D-/D+ = GPIO26/27
- Matter: Vendor-ID 0xFFF1 (Test), Product-ID **0x8001** geplant (0x8000 nicht verwenden, die nutzen alle Beispiele). Test-DAC/-CD aus dem SDK decken 0x8000–0x801F ab.
- OTA: über **Home Assistant Matter Server** als OTA-Provider (Multi-Admin neben Apple Home). GitHub Releases dienen nur als Ablage der `.ota`-Dateien. Apple Home verteilt kein OTA für unzertifizierte Geräte.

## Stand
### kicad/ (KiCad 9+, per Skript erzeugt)
- Schaltplan komplett, label-basiert, 45 Bauteile, Netze per Skript gegen `generator/design.py` geprüft (0 Fehler)
- Platine 66×38 mm, 2 Lagen, alle Footprints platziert, Netze zugewiesen, GND-Zonen auf beiden Lagen (noch nicht gefüllt), Antennen-Keepout 5,5 mm am linken Rand
- **Geroutet (30.11.2026)** mit Freerouting 2.6.0 (headless): 312 Leiterbahnen, 41 Vias, dazu 144 GND-Stitching-Vias (Raster 2,54 mm, nicht unter Bauteilen außer U1). GND läuft nur über die Flächen (beidseitig, Pads ohne Thermal-Stege). Power-Netze 0,6 mm (nur Pad-Anschlüsse ≤ 0,65 mm lang schmaler: VBAT 0,36, BAT_N 0,4, VBUS 0,45), SW_NODE nur auf F.Cu (11,8 mm), USB D-/D+ 58,0/59,6 mm (für Full Speed unkritisch).
- **ERC/DRC (kicad-cli 10.0.8):** ERC 0. DRC 0 Fehler, 0 unverbunden, Schaltplan-Parität 0. Übrig: 5 Warnungen `silk_edge_clearance` vom Bestückungsdruck von U1 und J1 auf der Platinenkante (gewollt, der Hersteller schneidet ihn ab). Regeln im Projekt: Bahn/Abstand 0,2 mm, Via 0,5/0,3 mm, Rand 0,5 mm, also großzügiger als die JLCPCB-Minima.
- Prüfpunkte: Router-Vias für USB_DN/USB_DP/CC2 liegen im Courtyard von J1 (unter dem Gehäuse, Vias abgedeckt). GND-Pads ohne Thermal-Stege sind von Hand schwerer zu löten.
  - Behoben: Footprint-Zone `(layer "*.Cu")` von kiutils (KiCad 10 lud die Platine nicht), Netznamen der Platine jetzt `/NETZ` wie im Schaltplan, Netzklassen-Muster `/VBAT` usw., PWR_FLAG von VBAT (Konflikt mit TP4056-BAT) nach DW_VCC verschoben, Antennen-Sperrfläche überdeckte GND-Pads von U1, J2/J3-MP-Pads lagen auf der Platinenkante (verschoben, R8/R9 nachgerückt), leeres MPN-Feld an Symbolen ohne MPN, Referenzen automatisch frei platziert, Versionstext in die Platine gerückt.
- **Achtung:** Das Routing steht nur in `lichterkette.kicad_pcb`. `gen_pcb.py` erzeugt eine ungeroutete Platine; danach die Schritte in `generator/route/dsn_ses.py` (Docstring) ausführen: DSN-Export, Freerouting (https://github.com/freerouting/freerouting/releases/download/v2.6.0/freerouting-2.6.0.jar, Java 21+), SES-Import samt `unconnected-(…)`-Netzen, `stitch_vias.py`, `place_refs.py`.
- **Offen:** Routing in KiCad ansehen (Boost-Schleife U4–L1–D1–C5–C4 ist durch die Platzierung eher lang), Footprints für USB-C (HRO TYPE-C-31-M-12) und JST S2B-PH-SM4-TB gegen die Teile prüfen, Polarität des Akku-JST (Pin 1 = +) prüfen, Gerber/BOM/CPL für JLCPCB.
- Netzklasse „Power“ 0,6 mm ist vordefiniert. Die Boost-Schleife (U4, L1, D1, C4, C5) kurz halten.
- `generator/`: Python-Skripte (design.py = Single Source of Truth, gen_sch.py, gen_pcb.py, verify.py). Sie brauchen kiutils und die Libraries unter `kicad/libs` oder `$LICHTERKETTE_LIBS`: Footprints in den Unterordnern laut `design.FP_SRC` (z. B. `fp/Resistor_SMD.pretty`), Espressif-Symbole unter `esp/symbols/Espressif.kicad_sym` (github.com/espressif/kicad-libraries). Am 30.11.2026 so gelaufen: kiutils in einem venv, Footprint-Baum aus `Lichterkette.pretty` nach `FP_SRC` nachgebaut (gleiche Dateien), `Espressif.kicad_sym` aus kicad-libraries @ d5b68fd. Liegt nicht im Projekt, bei Bedarf neu anlegen. Ablauf: `gen_sch.py <dir>/lichterkette.kicad_sch`, `gen_pcb.py <dir>`, `verify.py <dir>`. `verify.py` kann nur frisch erzeugte Platinen lesen; eine von KiCad 10 gespeicherte (geroutete) Platine parst kiutils nicht. Erst in ein Testverzeichnis erzeugen, prüfen, dann kopieren. Achtung: Routing in KiCad geht beim Neuerzeugen der Platine verloren.

### firmware/ (esp-matter, ESP-IDF)
- Baut fehlerfrei (30.11.2026) mit esp-matter main @ d6e9332 und **ESP-IDF v6.0.2** (lokal `~/esp/esp-idf-v6.0.2`, `~/esp/esp-matter`). Auf Hardware **nicht getestet**. App 1,68 MB = 85 % der OTA-Partition.
- Build-Fallen: gn aus esp-matter (`…/.environment/cipd/packages/pigweed`) vor Homebrew-gn in den PATH stellen. esp-matter `install.sh` braucht Rosetta (zap-cli ist x86_64); seit 30.11.2026 installiert, chip-tool/chip-cert sind gebaut.
- Beim ersten Build behoben: Power-Source-Attribute brauchen im Legacy-Datenmodell min/max, `ScheduleWork` ist `[[nodiscard]]` (jetzt `LogErrorOnFailure`), `CONFIG_GPIO_BUTTON_SUPPORT_POWER_SAVE` gibt es in button v4 nicht mehr (Power Save per `enable_power_save`).
- Gerätetyp Dimmable Light + Power Source Cluster (Battery + Rechargeable) am Licht-Endpunkt
- light_driver.cpp: Reihenfolge Boost/PWM, PM-Lock während die Kette an ist
- battery.cpp: ADC, Tiefentladeschutz (aus < 3,3 V, wieder an > 3,5 V oder mit USB)
- button.cpp: kurz drücken = Toggle, 10 s = Werksreset
- **Offen:** Test auf Hardware (bzw. einem ESP32-H2-DevKit): Koppeln, Light Sleep, Strom. Power Source auf dem Licht-Endpunkt prüfen (alternativ Endpunkt 0, falls Apple Home den Akku nicht anzeigt). Danach Product-ID 0x8001 und eigene Factory-Partition per esp-matter-mfg-tool, CONFIG_CHIP_OTA_IMAGE_BUILD=y, GitHub-Actions-Workflow für .ota-Releases.

## Kosten (Schätzung)
~5 € Bauteile pro Platine, Akku 6–10 €. Erste Bestellung mit 3 Geräten ca. 60–80 € inkl. Versand.
