# Matter-Vorschaltgerät für 4,5-V-Lichterketten (ESP32-H2, 1S-Akku)

KiCad-Projekt v0.1. Der Schaltplan und die Platine wurden per Skript erzeugt, die Platine danach mit Freerouting geroutet (Ablauf: `generator/route/dsn_ses.py`).

## Inhalt
- `lichterkette.kicad_pro / .kicad_sch / .kicad_pcb`: Projekt (öffnen mit KiCad 9 oder neuer)
- `Lichterkette.kicad_sym`, `Lichterkette.pretty/`: Projektbibliotheken (alle Symbole und Footprints lokal)
- `BOM.csv`: Stückliste mit groben Preisen
- `vorschau_platine.png` (geroutet, beide Lagen), `vorschau_schaltplan.png`

## Schaltung
| Block | Bauteile | Funktion |
|---|---|---|
| USB-C + Laden | J1, U2 TP4056, R3 = 2k | Lädt mit ca. 580 mA, CHRG-LED rot, STDBY-LED grün |
| Akkuschutz | U3 DW01A, Q1 FS8205A | Schutz gegen Über-/Tiefentladung und Überstrom (auf der Minus-Seite) |
| 3,3 V | U5 RT9080-33 (Iq 2 µA) | Versorgt das ESP32-H2-Modul |
| Boost 4,5 V | U4 MT3608, L1 10 µH, D1 SS34 | Vout = 0,6 × (1 + 649k/100k) = 4,49 V |
| Schalter | Q2 AO3400A (Low-Side) | Schaltet und dimmt die Kette per PWM (GPIO10). Bei abgeschaltetem Boost (GPIO11 = 0) läge sonst Vbat−Vf an der Kette |
| MCU | U1 ESP32-H2-MINI-1-H4S | Thread Sleepy/ICD End Device, USB direkt zum Flashen |

GPIOs: GPIO10 = LED_PWM, GPIO11 = BOOST_EN, GPIO1 = Vbat/2 (ADC), GPIO4 = Vbus/2 (ADC, erkennt USB/Laden), GPIO9 = BOOT/Taster (auch als lokaler Ein/Aus-Taster nutzbar).

## Vor der Bestellung
1. Schaltplan: ERC ist sauber (0 Verstöße, KiCad 10.0.8). Das Netz `FET_D` hat absichtlich nur Q1 (gemeinsamer Drain).
2. Platine: geroutet (Freerouting), GND-Flächen gefüllt, DRC ohne Fehler. Netzklasse „Power“ (0,6 mm) für VBAT/VBUS/VLED/GND/BAT_N/SW_NODE/LED_N/+3V3. Nach Änderungen Flächen neu füllen (Taste B) und DRC ausführen.
   - Die Schleife MT3608 – L1 – D1 – C5 – C4 kurz halten. SW_NODE nur auf F.Cu und so klein wie möglich.
   - Der Antennenteil des Moduls ragt 5,2 mm über die Oberkante hinaus: keine Platine und kein Akku unter der Antenne.
   - Die Platine hat die Grundfläche des Akkus (LiPo 103450, 34×50 mm). An der Unterkante sitzt USB-C in der Mitte, links davon die Lade-LEDs, rechts SW1 (BOOT/Ein-Aus, seitlich von unten zu drücken, Panasonic EVQ-P7C); Akku- und Kettenstecker an den Seiten.
3. Die Polarität des Akku-JST prüfen (Pin 1 = Plus). LiPo-Hersteller belegen die Stecker unterschiedlich!
4. Alle Footprints gegen die Datenblätter der gekauften Teile prüfen, besonders USB-C (HRO TYPE-C-31-M-12) und JST S2B-PH-SM4-TB.

## Firmware-Hinweise
- esp-matter, Gerätetyp „On/Off Light“ oder „Dimmable Light“, dazu Power Source Cluster (Batteriespannung, Ladezustand)
- Thread als ICD/SED (Matter ≥ 1.3) mit Poll-Intervall ca. 1 s. Auto-Light-Sleep aktivieren und UART-Logs im Release abschalten.
- Unter ca. 3,3 V Akku abschalten. Darunter bekommt der LDO für das ESP zu wenig Reserve. Der DW01A trennt erst bei ca. 2,5 V.
