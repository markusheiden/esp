# Lichterkette-Matter: Akku-Vorschaltgerät für 4,5-V-LED-Lichterketten

Übergabe aus einer claude.ai-Session (29./30.11.2026). Teleport war nicht möglich, deshalb steht der Kontext hier.
Repo: github.com/markusheiden/esp (Wurzel `~/projects/esp`, dieses Projekt unter `lichterkette/`). Toolchain lokal: `~/esp/esp-idf-v6.0.2`, `~/esp/esp-matter` (Host-Tools chip-tool/chip-cert unter `connectedhomeip/connectedhomeip/out/host`, brauchen Rosetta).

## Ziel
Ein Matter-Gerät (Apple Home), das handelsübliche 4,5-V-Lichterketten (für 3×AA, ohne Effekte) aus einem 1S-Li-Ion-Akku versorgt, schaltet und dimmt. Nur ESP-Lösungen. Monatelanger Standby.

## Festgelegte Entscheidungen
- MCU: **ESP32-H2-MINI-1-H4S** (ersetzt -N4 laut PCN20250104, Chip v1.2; Firmware-Config erlaubt bis v1.99), Matter over **Thread** als ICD/Sleepy End Device (SIT, Slow Poll 1 s). Kein Wi-Fi, weil es im Standby zu viel Strom zieht.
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
- Platine **34×50 mm** = Grundfläche des Akkus (LiPo 103450), 2 Lagen, Bauteile nur oben. Oben das Modul: **der Antennenteil ragt 5,2 mm über die Oberkante hinaus** (Espressif-Empfehlung, kein Kupfer und kein Akku unter der Antenne; nur 0,2 mm des Antennenbereichs liegen auf der Platine, abgedeckt von der Sperrzone im Footprint). Links neben dem Modul LDO/EN/Akkumessung, rechts die Pull-ups R12/R13. Mitte: J2 (Akku) an der linken Kante mit Schutzschaltung darunter, J3 (Kette) an der rechten Kante mit Q2, dazwischen SW2 (RESET) und der Boost-Block. Unten: USB-C mittig an der Unterkante (Öffnung nach unten). Links davon TP4056 (um 180° gedreht, damit R3 am PROG-Pin und C1/C2 an VBUS/VBAT direkt anliegen, je 2,2–2,8 mm) und darunter nur die Lade-LEDs D2/D3 mit R4/R5, mittig zwischen Platinenrand und USB-C. Rechts davon SW1 (BOOT/Ein-Aus) als **seitlich betätigter Taster Panasonic EVQ-P7C**, Stößel 0,35 mm über die Unterkante. SW2 (RESET) bleibt ein TL3342 (von oben) in der Mitte.
- **Geroutet (30.11.2026)** mit Freerouting 2.6.0 (headless): 313 Leiterbahnen, 109 Vias inkl. 56 GND-Stitching-Vias (Raster 2,54 mm, nicht unter Bauteilen außer U1) und 6 thermischen Vias im Exposed Pad des TP4056 (werden vor dem Routen gesetzt). GND läuft nur über die Flächen (beidseitig, Pads ohne Thermal-Stege). Power-Netze 0,6 mm (schmaler nur an Pad-Anschlüssen ≤ 0,7 mm), alle Bahnen ≥ 0,2 mm (Freerouting-Verjüngungen werden beim Import aufgeweitet). Boost: U4 um 90° gedreht, SW_NODE 6,3 mm nur F.Cu, FB-Teiler R9/R8 direkt am FB-Pin (FB 4,8 mm, nur F.Cu), D1 gedreht. PROG 2,9 mm. USB D-/D+ 50,1/46,5 mm (Full Speed, unkritisch). Freerouting liefert bei jedem Lauf leicht andere Ergebnisse.
- **ERC/DRC (kicad-cli 10.0.8):** ERC 0. DRC 0 Fehler, 0 unverbunden, Schaltplan-Parität 0. Übrig: 4 Warnungen `silk_edge_clearance` vom Bestückungsdruck von U1 und J1 auf der Platinenkante (gewollt, der Hersteller schneidet ihn ab). Regeln im Projekt: Bahn/Abstand 0,2 mm, Via 0,5/0,3 mm, Rand 0,5 mm, also großzügiger als die JLCPCB-Minima.
- Mechanik: Gesamtlänge mit Antenne ca. 55,4 mm. Das Modul steht über die Platinenkante hinaus, also bei JLCPCB-Bestückung/Nutzen auf den Überstand achten (Hinweis bei der Bestellung). Unterseite gegen den Akku isolieren (USB-C hat THT-Laschen).
- **Review 30.11.2026** (eigene Messungen + unabhängige Prüfung gegen alle Datenblätter): alle Pinbelegungen und Footprints (Pin 1, Zählrichtung, Land Pattern) stimmen; Netze in der Platine = design.py.
  - Abstände: Courtyards ≥ 0,23 mm, Pads verschiedener Bauteile ≥ 0,93 mm (JLCPCB: 0,15–0,18 mm). Löcher: NPTH 0,65/0,7 mm, USB-Schlitze 0,6 mm. Vias 0,6/0,3 und 0,5/0,3 mm. Kupfer zum Rand 0,5 mm.
  - Geändert: Bestückungsdruck auf JLCPCB-Minimum (Text 1,0 mm, Linien 0,15 mm; C2, R11, U3, U5 ohne Referenz, weil kein Platz, nur F.Fab), „+“ an Pin 1 von J2/J3, C9 (100 nF) näher an 3V3 (5 mm), Boost-FB-Teiler an den FB-Pin, J1-Front 0,5 mm über die Kante (Datenblatt ≈ 0,49 mm), CC2-Verjüngung 0,125 → 0,2 mm, Teilenummern in BOM/design.py (U1 -H4S, SW1 EVQ-P7C01P statt abgekündigtem -01K, D1 MDD SS34 in SMA, SW2 E-Switch TL3342F160QG, Hersteller für TP4056/DW01A/FS8205A).
  - Grenzen/Hinweise: L1 Isat 1,4 A → Kette max. ca. 0,6 A. SW1-Stößel 0,35 mm über der Kante (Platte insgesamt 0,65 mm, Hub 0,2 mm): mit Finger knapp, im Gehäuse besser per Druckstück. Unteres SW1-Zentrierloch 0,5 mm vom Rand. Kondensatoren C1/C2/C4/C5/C7/C8 mind. 10 V. LED-Kathode = Pad 1 beim gewählten LED prüfen. DW01A trennt bei 2,5 V.
  - Nicht vorhanden (bewusste Entscheidung offen): ESD-Schutz an USB, Verpolschutz am Akku-JST.
  - Bestückung: JLCPCB Standard-PCBA braucht Nutzenränder (Modul ragt oben über, USB-C/SW1 unten) → Ränder links/rechts oder Economic-PCBA (ohne Ränder).
- Prüfpunkte: Vias im Courtyard von Bauteilen (abgedeckt) gegen die Datenblätter prüfen. GND-Pads ohne Thermal-Stege sind von Hand schwerer zu löten. Versionstext auf B.SilkS.
  - Behoben: Footprint-Zone `(layer "*.Cu")` von kiutils (KiCad 10 lud die Platine nicht), Netznamen der Platine jetzt `/NETZ` wie im Schaltplan, Netzklassen-Muster `/VBAT` usw., PWR_FLAG von VBAT (Konflikt mit TP4056-BAT) nach DW_VCC verschoben, Antennen-Sperrfläche überdeckte GND-Pads von U1, leeres MPN-Feld an Symbolen ohne MPN. Am 30.11.2026 kompakt neu platziert (vorher 66×38 mm).
- **Achtung:** Das Routing steht nur in `lichterkette.kicad_pcb`. `gen_pcb.py` erzeugt eine ungeroutete Platine; danach die Schritte in `generator/route/dsn_ses.py` (Docstring) ausführen: DSN-Export, Freerouting (https://github.com/freerouting/freerouting/releases/download/v2.6.0/freerouting-2.6.0.jar, Java 21+), SES-Import samt `unconnected-(…)`-Netzen, `stitch_vias.py`, `place_refs.py`. Der DSN-Export legt 0,5-mm-Sperrstreifen an den Rand, weil Freerouting den Randabstand sonst nicht einhält. Die Skripte lesen den Umriss aus Edge.Cuts.
- **Offen:** Entscheidung ESD/Verpolschutz, Polarität des Akku-JST (Pin 1 = +) am konkreten Akku prüfen, LEDs auswählen, Gerber/BOM/CPL für JLCPCB.
- Netzklasse „Power“ 0,6 mm ist vordefiniert. Die Boost-Schleife (U4, L1, D1, C4, C5) kurz halten.
- Bauteilwahl SW1: Alps SKRTLAE010 verworfen, weil die Zentrierlöcher im Footprint nur 0,08 mm von den Pads liegen (DRC hole_clearance). EVQ-P7C hat 0,75 mm. Footprints aus der KiCad-10-Bibliothek haben Referenz/Wert nur als Property; `gen_pcb.py` legt dafür fp_text an.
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
