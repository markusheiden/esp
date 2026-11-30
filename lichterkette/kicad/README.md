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
| USB-C + Laden | J1 GCT USB4105, U2 MCP73833, R3 = 1k69 | Lädt mit ca. 590 mA (I = 1000 V / R_PROG), STAT1-LED rot = lädt, STAT2-LED grün = voll. THERM über R20 (10k) nach GND (kein NTC) |
| Akkuschutz | U3 S-8261AAJ, Q1 DMN2024UTS | Schutz gegen Überladung (4,325 V), Tiefentladung (2,50 V) und Überstrom (auf der Minus-Seite) |
| Verpolschutz | Q3 AO3401A | P-MOSFET in Akku-Plus, Gate an Akku-Minus: richtig gepolt leitend (auch beim Laden), verpolt gesperrt |
| USB-ESD | U6 USBLC6-2SC6 | Klemmt D+/D- und VBUS direkt hinter der Buchse |
| 3,3 V | U5 RT9080-33 (Iq 2 µA) | Versorgt das ESP32-H2-Modul |
| Boost 4,5 V | U4 TPS61023 (synchron), L1 1 µH, C5/C12 2 × 22 µF | Vout = 0,595 × (1 + 787k/120k) = 4,50 V. Echte Lasttrennung: bei EN = 0 liegt 0 V an der Kette |
| Schalter | Q2 AO3400A (Low-Side) | Schaltet und dimmt die Kette per PWM (GPIO10) |
| MCU | U1 ESP32-H2-MINI-1-H4S | Thread Sleepy/ICD End Device, USB direkt zum Flashen |

GPIOs: GPIO10 = LED_PWM, GPIO11 = BOOST_EN, GPIO1 = Vbat/2 (ADC), GPIO4 = Vbus/2 (ADC, erkennt USB/Laden), GPIO9 = BOOT/Taster (auch als lokaler Ein/Aus-Taster nutzbar).

## Kosten: selbst bestücken oder bestücken lassen (Stand 30.11.2026, Schätzung inkl. 19 % MwSt.)
| Variante | 5 Platinen | 10 Platinen | je Platine |
|---|---|---|---|
| **Selbst: AISLER-Platinen (ENIG, 3er-Sets) + Schablone + Teile von DigiKey** | ca. 145 € | ca. 205 € | 29 € / 20 € |
| Selbst: JLCPCB-Platinen + Schablone + DigiKey | ca. 148 € | ca. 199 € | 30 € / 20 € |
| JLCPCB Economic PCBA (Teile von LCSC + Global Sourcing) | ca. 205–230 € | ca. 280–300 € | 43 € / 29 € |
| AISLER Amazing Assembly (Tarife von 2022/23, grob) | ca. 430 € | ca. 520 € | 86 € / 52 € |

- Teile bei DigiKey: ca. 110 € (5 Platinen) bzw. 157 € (10 Platinen) brutto, versandkostenfrei. Bei ICs kosten 10 Stück kaum mehr als 7.
- JLCPCB: bei LCSC fehlen ESP32-H2-MINI-1-H4S, TL3342, USB4105-GF-A, S-8261 (-G2JT2G) und DMN2024UTS. Dafür Global Sourcing (ggf. 20 $ Prüfgebühr, Zoll), Zoll/Abfertigung seit 2026. Modul-/USB-/SW1-Überstand über die Kante: Rückfrage oder Nutzen nötig.
- Einmalig für Selbstbau (nicht eingerechnet): Lotpaste 15–25 €, Mini-Heizplatte 30–60 € oder Heißluft 60–100 €, Flussmittel, Pinzette. DFN-10, SOT-563 und das Modul (Pads unten) nur mit Paste + Schablone + Heizplatte/Heißluft.
- Lieferzeiten: ESP32-H2-MINI-1-H4S bei DigiKey nur ca. 200 Stk. (danach 17 Wochen), S-8261 Hersteller-Lieferzeit 16 Wochen.
- Preise aus Preislisten/Shops recherchiert, nicht als echtes Angebot; vor der Bestellung im Konfigurator prüfen.

## Vor der Bestellung
1. Schaltplan: ERC ist sauber (0 Verstöße, KiCad 10.0.8). Das Netz `FET_D` hat absichtlich nur Q1 (gemeinsamer Drain).
2. Platine: geroutet (Freerouting), GND-Flächen gefüllt, DRC ohne Fehler. Netzklasse „Power“ (0,6 mm) für VBAT/VBUS/VLED/GND/BAT_N/SW_NODE/LED_N/+3V3. Nach Änderungen Flächen neu füllen (Taste B) und DRC ausführen.
   - Die Schleife TPS61023 (SW → VOUT) – C5/C12 – GND kurz halten. SW_NODE nur auf F.Cu und so klein wie möglich. Unter der Boost-Zelle keine Leiterbahnen auf B.Cu.
   - Der Antennenteil des Moduls ragt 5,2 mm über die Oberkante hinaus: keine Platine und kein Akku unter der Antenne.
   - Die Platine hat die Grundfläche des Akkus (LiPo 103450, 34×50 mm). An der Unterkante sitzt USB-C in der Mitte, links davon die Lade-LEDs, rechts SW1 (BOOT/Ein-Aus, seitlich von unten zu drücken, Panasonic EVQ-P7C); Akku- und Kettenstecker an den Seiten.
3. Die Polarität des Akku-JST prüfen (Pin 1 = Plus). LiPo-Hersteller belegen die Stecker unterschiedlich!
4. Alle Footprints gegen die Datenblätter der gekauften Teile prüfen, besonders USB-C (GCT USB4105-GF-A), DFN-10 (MCP73833), SOT-563 (TPS61023, Pads nach TI-Land-Pattern 0,67 × 0,3 mm) und JST S2B-PH-SM4-TB.

## Firmware-Hinweise
- esp-matter, Gerätetyp „On/Off Light“ oder „Dimmable Light“, dazu Power Source Cluster (Batteriespannung, Ladezustand)
- Thread als ICD/SED (Matter ≥ 1.3) mit Poll-Intervall ca. 1 s. Auto-Light-Sleep aktivieren und UART-Logs im Release abschalten.
- Unter ca. 3,3 V Akku abschalten. Darunter bekommt der LDO für das ESP zu wenig Reserve. Der S-8261 trennt erst bei 2,50 V.
