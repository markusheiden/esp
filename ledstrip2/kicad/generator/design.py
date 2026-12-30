"""Single source of truth for version 2: parts, symbols, footprints, nets.
Schematic and PCB are both generated from this file. Pin numbers were taken from the manufacturers' datasheets
(2026-12-17): BQ25628E SLUSFA4C (2026-12-30), MAX17260 (TDFN-14), TPS63802 SLVSEU9D, TPS62840 SLVSEC6D (DLC),
INA190 SBOS863D (DDF), MCP4725 DS22039D, DMP1005UFDF DS38752, DMN1019USN DS36999, DRV8837 SLVSBA4F (DSG)."""

# ---------------------------------------------------------------- symbols
# side lists: (pin_number, pin_name, electrical_type)
SYMBOLS = {
    # Charger with power path TI BQ25628E (WQFN-HR-18 RYK, no exposed pad). ~PG and ~QON stay open.
    "BQ25628E": dict(ref="U", w=25.4,
                     left=[("18", "VBUS", "power_in"), ("17", "PMID", "passive"), ("2", "REGN", "passive"),
                           ("5", "TS_BIAS", "passive"), ("6", "TS", "input"), ("4", "ILIM", "passive"),
                           ("14", "~{CE}", "input"), ("7", "~{QON}", "passive"), ("3", "~{PG}", "open_collector")],
                     right=[("1", "BTST", "passive"), ("16", "SW", "passive"), ("9", "SYS", "power_out"),
                            ("8", "BAT", "passive"), ("10", "STAT", "open_collector"),
                            ("11", "~{INT}", "open_collector"), ("13", "SCL", "input"), ("12", "SDA", "bidirectional")],
                     bottom=[("15", "GND", "power_in")]),
    # Fuel gauge ADI MAX17260SETD+ (TDFN-14), high-side current sensing: CSN = cell side, CSPH = system side
    "MAX17260": dict(ref="U", w=20.32,
                     left=[("6", "BATT", "power_in"), ("7", "CSN", "input"), ("10", "CSPH", "input"),
                           ("1", "TH", "passive"), ("11", "REG", "passive"),
                           ("2", "NC", "passive"), ("3", "NC", "passive"), ("4", "NC", "passive"), ("5", "NC", "passive")],
                     right=[("14", "SCL", "input"), ("13", "SDA", "bidirectional"), ("12", "~{ALRT}", "open_collector")],
                     bottom=[("8", "GND", "power_in"), ("9", "CSPL", "passive"), ("15", "EP", "passive")]),
    # Battery protection ABLIC S-8261 (SOT-23-6), pinout like DW01A; DP (4) left open
    "S-8261": dict(ref="U", w=15.24, left=[("5", "VDD", "power_in"), ("2", "VM", "input"), ("4", "DP", "input")],
                   right=[("1", "DO", "output"), ("3", "CO", "output")],
                   bottom=[("6", "VSS", "power_in")]),
    # Buck-boost TI TPS63802 (VSON-HR-10 DLA)
    "TPS63802": dict(ref="U", w=17.78,
                     left=[("10", "VIN", "power_in"), ("1", "EN", "input"), ("2", "MODE", "input"), ("4", "FB", "input")],
                     right=[("9", "L1", "passive"), ("7", "L2", "passive"), ("6", "VOUT", "power_out"), ("5", "PG", "passive")],
                     bottom=[("3", "AGND", "power_in"), ("8", "GND", "power_in")]),
    # 3.3 V buck TI TPS62840DLC (VSON-HR-8)
    "TPS62840": dict(ref="U", w=17.78,
                     left=[("2", "VIN", "power_in"), ("4", "EN", "input"), ("3", "MODE", "input"), ("6", "STOP", "input")],
                     right=[("7", "SW", "passive"), ("8", "VOS", "passive"), ("5", "VSET", "passive")],
                     bottom=[("1", "GND", "power_in")]),
    # Current-sense amplifier TI INA190A2IDDF (SOT-23-8 thin), gain 50
    "INA190": dict(ref="U", w=17.78,
                   left=[("7", "IN+", "input"), ("8", "IN-", "input"), ("3", "REF", "input"), ("2", "ENABLE", "input")],
                   right=[("1", "VS", "power_in"), ("5", "OUT", "output"), ("6", "NC", "passive")],
                   bottom=[("4", "GND", "power_in")]),
    # 12-bit DAC Microchip MCP4725 (SOT-23-6)
    "MCP4725": dict(ref="U", w=15.24,
                    left=[("3", "VDD", "power_in"), ("5", "SCL", "input"), ("4", "SDA", "bidirectional"), ("6", "A0", "input")],
                    right=[("1", "VOUT", "output")], bottom=[("2", "VSS", "power_in")]),
    # N-MOSFET in SOT-23 / SC-59: 1 G, 2 S, 3 D (DMN1019USN, BSS138)
    "NMOS": dict(ref="Q", w=10.16, left=[("1", "G", "input")], top=[("3", "D", "passive")],
                 bottom=[("2", "S", "passive")]),
    # P-MOSFET Diodes DMP1005UFDF (U-DFN2020-6 type F): 1/2/5/6 + pad 7 = D, 3 = G, 4 + pad 8 = S
    "DMP1005": dict(ref="Q", w=12.7, left=[("3", "G", "input")],
                    top=[("4", "S", "passive"), ("8", "S", "passive")],
                    bottom=[("1", "D", "passive"), ("2", "D", "passive"), ("5", "D", "passive"),
                            ("6", "D", "passive"), ("7", "D", "passive")]),
    # H-bridge driver TI DRV8837 (WSON-8 DSG): IN1/OUT1 and IN2/OUT2 belong together, both inputs low = outputs open
    "DRV8837": dict(ref="U", w=17.78,
                    left=[("6", "IN1", "input"), ("5", "IN2", "input"), ("7", "~{SLEEP}", "input"), ("8", "VCC", "passive")],
                    right=[("2", "OUT1", "output"), ("3", "OUT2", "output")],
                    top=[("1", "VM", "passive")], bottom=[("4", "GND", "passive"), ("9", "EP", "passive")]),
    # USB ESD protection ST USBLC6-2SC6 (SOT-23-6): 1/6 I/O1, 3/4 I/O2 (each flow-through), 5 VBUS, 2 GND
    "USBLC6-2SC6": dict(ref="U", w=15.24, left=[("1", "I/O1", "passive"), ("3", "I/O2", "passive")],
                        right=[("6", "I/O1", "passive"), ("4", "I/O2", "passive")],
                        top=[("5", "VBUS", "passive")], bottom=[("2", "GND", "passive")]),
    "USB_C_16P": dict(ref="J", w=15.24,
                      right=[("A4", "VBUS", "passive"), ("A9", "VBUS", "passive"), ("B4", "VBUS", "passive"),
                             ("B9", "VBUS", "passive"), ("A5", "CC1", "bidirectional"), ("B5", "CC2", "bidirectional"),
                             ("A6", "D+", "bidirectional"), ("B6", "D+", "bidirectional"),
                             ("A7", "D-", "bidirectional"), ("B7", "D-", "bidirectional"),
                             ("A8", "SBU1", "bidirectional"), ("B8", "SBU2", "bidirectional")],
                      bottom=[("A1", "GND", "passive"), ("A12", "GND", "passive"), ("B1", "GND", "passive"),
                              ("B12", "GND", "passive"), ("SH", "SHIELD", "passive")]),
    # 18650 cell holder: pin 1 = plus, pin 2 = minus
    "BAT_HOLDER": dict(ref="BT", w=10.16, right=[("1", "+", "passive"), ("2", "-", "passive")]),
    "JST_2P_MP": dict(ref="J", w=10.16, right=[("1", "1", "passive"), ("2", "2", "passive")],
                      bottom=[("MP", "MP", "passive")]),
    "TP": dict(ref="TP", w=7.62, right=[("1", "1", "passive")]),
    # NFC tag NXP NT3H2111 (NTAG I2C plus 1k), TSSOP8; same pin numbers in XQFN8 and SO8 (datasheet rev. 3.6, table 3)
    "NT3H2111": dict(ref="U", w=17.78, left=[("1", "LA", "passive"), ("8", "LB", "passive")],
                     right=[("6", "VCC", "passive"), ("3", "SCL", "input"), ("5", "SDA", "bidirectional"),
                            ("4", "FD", "open_collector"), ("7", "VOUT", "passive")],
                     bottom=[("2", "VSS", "power_in")]),
    # two-pin vertical parts (pin "a" top, pin "b" bottom)
    "R": dict(ref="R", two=("1", "2"), shape="R"),
    "C": dict(ref="C", two=("1", "2"), shape="C"),
    # Two TVS diodes with a common anode, ST ESDAxxL (SOT-23): 1 and 2 cathodes (lines), 3 anode (ground)
    "TVS2": dict(ref="U", w=12.7, left=[("1", "K1", "passive"), ("2", "K2", "passive")],
                 bottom=[("3", "A", "passive")]),
    "L": dict(ref="L", two=("1", "2"), shape="L"),
    "F": dict(ref="F", two=("1", "2"), shape="R"),
    "LED": dict(ref="D", two=("2", "1"), shape="LED"),
    "SW_Push": dict(ref="SW", two=("1", "2"), shape="SW"),
}

# ---------------------------------------------------------------- footprints
# name: source. "kicad/<lib>" = KiCad 10 standard library, "v1" = ledstrip/kicad/Ledstrip.pretty,
# "own" = written by gen_pcb.own_footprints()
FP_SRC = {
    "R_0603_1608Metric": "v1", "C_0603_1608Metric": "v1", "C_0805_2012Metric": "v1",
    "LED_0603_1608Metric": "v1", "SOT-23": "v1", "SOT-23-6": "v1",
    "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal": "v1",
    "JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal": "v1",
    "BatteryHolder_MPD_BH-18650-PC": "v1", "SW_SPST_TL3342": "v1", "SW_SPST_CK_PTS845_P": "own",
    "ESP32-H2-MINI-1": "v1",
    "R_0805_2012Metric": "kicad/Resistor_SMD", "R_1206_3216Metric": "kicad/Resistor_SMD",
    "Fuse_1206_3216Metric": "kicad/Fuse",
    "L_0805_2012Metric": "kicad/Inductor_SMD", "L_1008_2520Metric": "kicad/Inductor_SMD",
    "L_Coilcraft_XAL4020-XXX": "kicad/Inductor_SMD",
    "SC-59": "kicad/Package_TO_SOT_SMD", "TSOT-23-8": "kicad/Package_TO_SOT_SMD",
    "Diodes_UDFN2020-6_Type-F": "kicad/Package_DFN_QFN",
    "Texas_RYK0018A_WQFN-HR-18_2.5x3mm_P0.4mm": "own",
    "TDFN-14-1EP_3x3mm_P0.4mm_EP1.78x2.35mm": "kicad/Package_DFN_QFN",
    "Texas_VSON-HR-8_1.5x2mm_P0.5mm": "kicad/Package_SON",
    "TestPoint_Pad_D1.0mm": "kicad/TestPoint", "TestPoint_Pad_2.0x2.0mm": "kicad/TestPoint",
    "TSSOP-8_3x3mm_P0.65mm": "kicad/Package_SO",
    "Texas_DLA0010A_VSON-HR-10_2x3mm_P0.5mm": "own",
    "Texas_DSG0008A_WSON-8-1EP_2x2mm_P0.5mm_EP0.9x1.6mm": "kicad/Package_SON",
}

R0603, C0603, C0805 = "R_0603_1608Metric", "C_0603_1608Metric", "C_0805_2012Metric"

# ---------------------------------------------------------------- parts
# ref, symbol, value, footprint, mpn, {pin: net}, block
P = []
def part(ref, sym, value, fp, mpn, pins, block):
    P.append(dict(ref=ref, sym=sym, value=value, fp=fp, mpn=mpn, pins=pins, block=block))

# ================================================================ USB-C, CC lines, charger
part("J1", "USB_C_16P", "USB-C", "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal", "GCT USB4105-GF-A",
     {"A4": "VBUS", "A9": "VBUS", "B4": "VBUS", "B9": "VBUS", "A5": "CC1", "B5": "CC2",
      "A6": "USB_DP", "B6": "USB_DP", "A7": "USB_DN", "B7": "USB_DN", "A8": None, "B8": None,
      "A1": "GND", "A12": "GND", "B1": "GND", "B12": "GND", "SH": "GND"}, "usb")
# U6 pin 5 (VBUS) stays open since 2026-12-29. With it on VBUS, the ESP's pull-up on D+ fed about 2.5 V into VBUS
# through the chip's upper diode while the board ran from its cell; a USB-C port switches VBUS on only below 0.8 V,
# so a running board was not recognised at a Mac or USB-C charger (seen on all version 1 boards). The lines stay
# clamped: down by the lower diodes, up through the upper diodes into the chip's own Zener diode between pins 5 and
# 2 (datasheet DS4260: 6.1 V breakdown min.). Rejected for the CC lines (U7) because VBUS can short to CC there;
# the data lines are guarded against ESD only, as in version 1.
part("U6", "USBLC6-2SC6", "USBLC6-2SC6", "SOT-23-6", "ST USBLC6-2SC6",
     {"1": "USB_DN", "6": "USB_DN", "3": "USB_DP", "4": "USB_DP", "5": None, "2": "GND"}, "usb")
# USB-C configuration channel without a detector chip (owner decision 2026-12-19, before: TUSB320LI). R1/R2 are
# the sink's pull-downs Rd (5.1 k, USB Type-C): they make the source switch VBUS on, also with an empty cell.
# The source's pull-up Rp tells its current; across Rd that gives 0.25-0.61 V (default USB), 0.70-1.16 V (1.5 A)
# or 1.31-2.04 V (3 A) on the CC line of the plug's orientation (bands from a secondary source and TI detector
# thresholds; the USB Type-C specification itself was not read). The ESP measures both lines with its ADC
# (GPIO2/GPIO3) behind R3/R31: 47 k limits the current into the pin to ~40 uA if a faulty cable puts 5 V on CC
# and keeps a plugged-in source from feeding an unpowered ESP. C13/C14 at the module give the ADC a low source
# impedance (0.5 ms with 47 k; Power Delivery messages on CC last a few ms, the firmware takes the median of
# several samples). Nothing here draws current without a source attached.
# U7 protects CC1/CC2 against ESD: ST ESDA5V3L, two TVS diodes to ground, used as its datasheet shows (DocID7058
# rev. 5, figure 1: pins 1 and 2 = lines, pin 3 = common anode = ground). Stand-off 3 V (2 uA max., i.e. at most
# 10 mV across Rd), breakdown 5.3-5.9 V, 220 pF per line (USB Type-C allows 200-600 pF at a CC pin). The CC lines
# carry at most 2.04 V here. Before 2026-12-19 a second USBLC6-2SC6 with pin 5 open, which ST does not describe.
part("U7", "TVS2", "ESDA5V3L", "SOT-23", "ST ESDA5V3L", {"1": "CC1", "2": "CC2", "3": "GND"}, "usb")
part("R1", "R", "5k1 1%", R0603, "", {"1": "CC1", "2": "GND"}, "usb")
part("R2", "R", "5k1 1%", R0603, "", {"1": "CC2", "2": "GND"}, "usb")
part("R3", "R", "47k", R0603, "", {"1": "CC1", "2": "CC1_SENSE"}, "usb")
part("R31", "R", "47k", R0603, "", {"1": "CC2", "2": "CC2_SENSE"}, "usb")
part("C13", "C", "10n", C0603, "", {"1": "CC1_SENSE", "2": "GND"}, "usb")
part("C14", "C", "10n", C0603, "", {"1": "CC2_SENSE", "2": "GND"}, "usb")
# Charger BQ25628E: NVDC power path, VSYS feeds the board, the cell is charged with what is left. Since 2026-12-30
# instead of the BQ25895: 1.5 uA instead of 32 uA from the cell in standby (typical, both datasheets), at the price
# of an 18-pin package without exposed pad.
# Without the firmware it charges with 320 mA to 4.2 V and ends at 20 mA. ILIM 931R caps the input current in
# hardware: 2500 A*Ohm / 931 Ohm = 2.69 A (2.42 to 2.95 A over the tolerance of K). ~CE low = charging allowed (the
# firmware uses the register). ~QON open (internal pull-up), ~PG open: the firmware reads the state over I2C.
part("U2", "BQ25628E", "BQ25628E", "Texas_RYK0018A_WQFN-HR-18_2.5x3mm_P0.4mm", "TI BQ25628ERYKR",
     {"1": "CHG_BTST", "2": "CHG_REGN", "3": None, "4": "CHG_ILIM", "5": "CHG_TS_BIAS", "6": "CHG_TS", "7": None,
      "8": "VBAT_CHG", "9": "VSYS", "10": "CHG_STAT", "11": "INT_N", "12": "I2C_SDA", "13": "I2C_SCL", "14": "GND",
      "15": "GND", "16": "CHG_SW", "17": "CHG_PMID", "18": "VBUS"}, "usb")
part("C1", "C", "1u 25V", C0603, "", {"1": "VBUS", "2": "GND"}, "usb")
part("C2", "C", "10u 25V", C0805, "", {"1": "CHG_PMID", "2": "GND"}, "usb")
part("C15", "C", "10u 25V", C0805, "", {"1": "CHG_PMID", "2": "GND"}, "usb")
part("C16", "C", "47n", C0603, "", {"1": "CHG_BTST", "2": "CHG_SW"}, "usb")
part("C17", "C", "4u7 10V", C0603, "", {"1": "CHG_REGN", "2": "GND"}, "usb")
# L1: 1 uH since 2026-12-30: with 2.2 uH and an ILIM setting above 2 A the BQ25628E needs an RC filter at ILIM; the
# datasheet's circuit uses 1 uH too. Land pattern of the Coilcraft XAL4020 (no longer at DigiKey). CODACA
# CSEB0420H-1R0M: 11.5/13.5 mOhm, Isat 11.7 A, same case as the 2.2 uH before: terminals 0.88 x 3.5 mm with a 1.6 mm
# gap land on these pads (0.98 x 3.4 mm, 2.37 mm apart); body up to 4.5 mm.
part("L1", "L", "1u", "L_Coilcraft_XAL4020-XXX", "CODACA CSEB0420H-1R0M", {"1": "CHG_SW", "2": "VSYS"}, "usb")
part("C18", "C", "10u", C0805, "", {"1": "VSYS", "2": "GND"}, "usb")
part("C19", "C", "10u", C0805, "", {"1": "VSYS", "2": "GND"}, "usb")
part("C20", "C", "10u", C0805, "", {"1": "VBAT_CHG", "2": "GND"}, "usb")
part("R4", "R", "931R 1%", R0603, "", {"1": "CHG_ILIM", "2": "GND"}, "usb")
# TS window per datasheet section 8.3.5.4.2 for a 10k NTC: RT1 5.23k from TS_BIAS, RT2 30.1k to GND, NTC parallel to
# RT2. TS_BIAS is only on while the chip charges or measures, so the divider draws nothing on battery. TH1 sits on the bottom side
# under the cell holder, 7 mm beside the cell axis (since 2026-12-19; position along the board: open.md).
part("R5", "R", "5k23 1%", R0603, "", {"1": "CHG_TS_BIAS", "2": "CHG_TS"}, "usb")
part("R20", "R", "30k1 1%", R0603, "", {"1": "CHG_TS", "2": "GND"}, "usb")
part("TH1", "R", "10k NTC B3380", R0603, "Murata NCU18XH103F6SRB", {"1": "CHG_TS", "2": "GND"}, "usb")
# Charge LEDs next to the USB-C socket, both fed from REGN (only on with VBUS: nothing lit and no drain on battery).
# Red D2: STAT low = charging. Green D3: STAT released = charging finished or not charging; Q11 inverts STAT
# (gate pulled up to REGN by R28). On a fault STAT blinks at 1 Hz, so red and green alternate.
part("R21", "R", "2k2", R0603, "", {"1": "CHG_REGN", "2": "LED_CHRG"}, "usb")
part("D2", "LED", "red", "LED_0603_1608Metric", "Wuerth 150060RS55040", {"2": "LED_CHRG", "1": "CHG_STAT"}, "usb")
part("R28", "R", "100k", R0603, "", {"1": "CHG_REGN", "2": "CHG_STAT"}, "usb")
part("R29", "R", "1k", R0603, "", {"1": "CHG_REGN", "2": "LED_FULL"}, "usb")
part("D3", "LED", "green", "LED_0603_1608Metric", "Wuerth 150060GS55040", {"2": "LED_FULL", "1": "LED_FULL_K"}, "usb")
part("Q11", "NMOS", "BSS138", "SOT-23", "onsemi BSS138", {"1": "CHG_STAT", "3": "LED_FULL_K", "2": "GND"}, "usb")

# ================================================================ cell, protection, fuel gauge
part("BT1", "BAT_HOLDER", "18650 (protected)", "BatteryHolder_MPD_BH-18650-PC", "MPD BH-18650-PC",
     {"1": "BAT_P", "2": "BAT_N"}, "bat")
part("F1", "F", "4A fast", "Fuse_1206_3216Metric", "Littelfuse 0466004.NRHF", {"1": "BAT_P", "2": "BAT_F"}, "bat")
# Reverse-polarity protection as in v1, now 12 mOhm instead of 85 mOhm: drain at the cell, source = VBAT,
# gate on battery minus (BAT_N, not GND: GND is behind Q1/Q2).
part("Q3", "DMP1005", "DMP1005UFDF", "Diodes_UDFN2020-6_Type-F", "Diodes DMP1005UFDF-7",
     {"1": "BAT_F", "2": "BAT_F", "5": "BAT_F", "6": "BAT_F", "7": "BAT_F", "3": "BAT_N", "4": "VBAT", "8": "VBAT"}, "bat")
# Board protection on the minus side as in v1 (BAT_N != GND): S-8261 with two single MOSFETs back to back.
# 2 x ~11 mOhm: the 0.15 V discharge overcurrent threshold trips at about 6 A; the 4 A fuse and the charger limits
# cover the range below. The AAJ version has no 0 V charging (threshold at most 0.5 V):
# a cell that shows about 0 V, e.g. because its own protection has tripped, is not charged (docs/behaviour.md, Charging).
part("U3", "S-8261", "S-8261AAJMD", "SOT-23-6", "ABLIC S-8261AAJMD-G2JT2G",
     {"5": "DW_VCC", "2": "DW_CS", "4": None, "1": "DW_OD", "3": "DW_OC", "6": "BAT_N"}, "bat")
part("Q1", "NMOS", "DMN1019USN", "SC-59", "Diodes DMN1019USN-7", {"1": "DW_OD", "2": "BAT_N", "3": "FET_D"}, "bat")
part("Q2", "NMOS", "DMN1019USN", "SC-59", "Diodes DMN1019USN-7", {"1": "DW_OC", "2": "GND", "3": "FET_D"}, "bat")
part("R6", "R", "470R", R0603, "", {"1": "VBAT", "2": "DW_VCC"}, "bat")
part("C3", "C", "100n", C0603, "", {"1": "DW_VCC", "2": "BAT_N"}, "bat")
part("R7", "R", "2k", R0603, "", {"1": "DW_CS", "2": "GND"}, "bat")
# Fuel gauge, high-side sensing on RS1 between the cell (VBAT) and the charger's BAT pin (VBAT_CHG):
# CSN on the cell side, CSPH on the system side, CSPL to GND (datasheet figure 6). TH2 sits under the
# cell holder like TH1, on the other side of the cell axis.
part("RS1", "R", "10m 1%", "R_1206_3216Metric", "Vishay WSLP1206R0100FEA", {"1": "VBAT", "2": "VBAT_CHG"}, "bat")
part("U8", "MAX17260", "MAX17260SETD+", "TDFN-14-1EP_3x3mm_P0.4mm_EP1.78x2.35mm", "ADI MAX17260SETD+T",
     {"1": "GAUGE_TH", "2": None, "3": None, "4": None, "5": None, "6": "VBAT", "7": "VBAT", "8": "GND",
      "9": "GND", "10": "VBAT_CHG", "11": "GAUGE_REG", "12": "INT_N", "13": "I2C_SDA", "14": "I2C_SCL",
      "15": "GND"}, "bat")
part("C21", "C", "100n", C0603, "", {"1": "VBAT", "2": "GND"}, "bat")
part("C22", "C", "470n", C0603, "", {"1": "GAUGE_REG", "2": "GND"}, "bat")
part("TH2", "R", "10k NTC B3380", R0603, "Murata NCU18XH103F6SRB", {"1": "GAUGE_TH", "2": "GND"}, "bat")

# ================================================================ LED driver: buck-boost, setpoint, H-bridge
# TPS63802 in its normal voltage loop; the feedback node sums three branches (VFB = 0.5 V):
#   VLED = 4.99 V - V(DAC) - 0.383 x V(ISENSE)
# The divider limits the open-load voltage to 5.0 V. The DAC (0..3.3 V) lowers VLED down to 1.7 V. The current
# branch (ISENSE = 1.25 V/A) makes the output behave like a source with 0.48 Ohm: it softens load steps, the
# firmware closes the current loop slowly by trimming the DAC. Until 2026-12-19 R23 was 220k and R9 24k9 (1.03 Ohm,
# like the 3 x AA the chains are made for): that left only 4.0 V at 1 A; now 4.5 V at 1 A (owner: 1 A strings).
# C23 is an unpopulated feed-forward footprint.
# MODE (pin 2) follows LED_EN since 2026-12-29: high = fixed frequency (forced PWM), so the converter never falls
# into the audible bursts of its power save mode (owner requirement: no noise). It must not float; off = R10.
part("U4", "TPS63802", "TPS63802", "Texas_DLA0010A_VSON-HR-10_2x3mm_P0.5mm", "TI TPS63802DLAR",
     {"10": "VSYS", "1": "LED_EN", "2": "LED_EN", "3": "GND", "4": "LED_FB", "5": None, "6": "VLED",
      "7": "LED_L2", "8": "GND", "9": "LED_L1"}, "led")
part("L2", "L", "470n", "L_1008_2520Metric", "Murata DFE252012F-R47M=P2", {"1": "LED_L1", "2": "LED_L2"}, "led")
part("C4", "C", "10u", C0805, "", {"1": "VSYS", "2": "GND"}, "led")
part("C5", "C", "22u", C0805, "", {"1": "VLED", "2": "GND"}, "led")
part("C12", "C", "22u", C0805, "", {"1": "VLED", "2": "GND"}, "led")
part("R8", "R", "180k 1%", R0603, "", {"1": "VLED", "2": "LED_FB"}, "led")
part("R9", "R", "23k7 1%", R0603, "", {"1": "LED_FB", "2": "GND"}, "led")
part("R22", "R", "180k 1%", R0603, "", {"1": "DAC_OUT", "2": "LED_FB"}, "led")
part("R23", "R", "470k 1%", R0603, "", {"1": "ISENSE_RAW", "2": "LED_FB"}, "led")
part("C23", "C", "DNP", C0603, "", {"1": "VLED", "2": "LED_FB"}, "led")
part("R10", "R", "100k", R0603, "", {"1": "LED_EN", "2": "GND"}, "led")
# Setpoint DAC, I2C address 0x62 (A1 variant, A0 low); powered down by the firmware while the strip is off
part("U9", "MCP4725", "MCP4725A1", "SOT-23-6", "Microchip MCP4725A1T-E/CH",
     {"1": "DAC_OUT", "2": "GND", "3": "+3V3", "4": "I2C_SDA", "5": "I2C_SCL", "6": "GND"}, "led")
part("C24", "C", "100n", C0603, "", {"1": "+3V3", "2": "GND"}, "led")
# Strip current: 25 mOhm in the bridge's ground return, INA190A2 (gain 50) -> 1.25 V/A. Enabled with the converter.
# (Until 2026-12-30 50 mOhm with the A1, gain 25: same signal, twice the loss.)
part("RS2", "R", "25m 1%", "R_0805_2012Metric", "Vishay WSL0805R0250FEA18", {"1": "HB_GND", "2": "GND"}, "led")
part("U10", "INA190", "INA190A2", "TSOT-23-8", "TI INA190A2IDDFR",
     {"7": "HB_GND", "8": "GND", "3": "GND", "2": "LED_EN", "1": "+3V3", "5": "ISENSE_RAW", "6": None, "4": "GND"}, "led")
part("C25", "C", "100n", C0603, "", {"1": "+3V3", "2": "GND"}, "led")
part("R24", "R", "10k", R0603, "", {"1": "ISENSE_RAW", "2": "LED_ISENSE"}, "led")
part("C26", "C", "100n", C0603, "", {"1": "LED_ISENSE", "2": "GND"}, "led")
# Strip voltage (before the bridge) for the firmware: 1M/470k, 5 V -> 1.6 V; no current while the converter is off
part("R14", "R", "1M", R0603, "", {"1": "VLED", "2": "VLED_SENSE"}, "led")
part("R15", "R", "470k", R0603, "", {"1": "VLED_SENSE", "2": "GND"}, "led")
part("C11", "C", "100n", C0603, "", {"1": "VLED_SENSE", "2": "GND"}, "led")
# H-bridge. HB_A high: OUT_A at VLED, OUT_B at HB_GND, current flows OUT_A -> strip -> OUT_B; HB_B high: the other
# way round. Both low (reset, sleep: pull-downs in the chip): outputs open. Both high: both outputs at HB_GND.
# DRV8837 since 2026-12-29, before two DMP1005UFDF, two DMN1019USN, two BSS138 and four resistors: their P-MOSFET
# gates were switched off by 10 k (25-60 us), too slow for a PWM above 20 kHz (owner requirement: no noise). The
# chip switches in under 0.5 us up to 250 kHz and has its own dead time, overcurrent and temperature protection. It
# costs 0.28 Ohm (typ., both switches): 0.28 W at 1 A, 3 mW at 100 mA. VCC is fed from LED_EN like SLEEP (at most
# 1.5 mA), so the chip draws nothing while the strip is off. Ground on the strip's side of RS2; its own supply
# current (about 1 mA) is part of the measured strip current.
part("U12", "DRV8837", "DRV8837", "Texas_DSG0008A_WSON-8-1EP_2x2mm_P0.5mm_EP0.9x1.6mm", "TI DRV8837DSGR",
     {"1": "VLED", "2": "OUT_A", "3": "OUT_B", "4": "HB_GND", "5": "HB_B", "6": "HB_A", "7": "LED_EN", "8": "LED_EN",
      "9": "HB_GND"}, "led")
part("C29", "C", "100n", C0603, "", {"1": "VLED", "2": "HB_GND"}, "led")
part("C30", "C", "100n", C0603, "", {"1": "LED_EN", "2": "HB_GND"}, "led")
part("J3", "JST_2P_MP", "LED strip (A/B)", "JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal",
     "JST S2B-PH-SM4-TB(LF)(SN)", {"1": "OUT_A", "2": "OUT_B", "MP": None}, "led")

# ================================================================ 3.3 V and ESP32-H2
# TPS62840DLC: 60 nA quiescent current; VSET 267k = 3.3 V (datasheet table 1); MODE/STOP low
part("U5", "TPS62840", "TPS62840DLC", "Texas_VSON-HR-8_1.5x2mm_P0.5mm", "TI TPS62840DLCR",
     {"2": "VSYS", "4": "VSYS", "3": "GND", "6": "GND", "7": "REG_SW", "8": "+3V3", "5": "REG_VSET", "1": "GND"}, "mcu")
part("L3", "L", "2u2", "L_0805_2012Metric", "Murata DFE201612E-2R2M=P2", {"1": "REG_SW", "2": "+3V3"}, "mcu")
part("C7", "C", "4u7", C0603, "", {"1": "VSYS", "2": "GND"}, "mcu")
part("C8", "C", "10u", C0805, "", {"1": "+3V3", "2": "GND"}, "mcu")
part("R27", "R", "267k 1%", R0603, "", {"1": "REG_VSET", "2": "GND"}, "mcu")
# GPIO map: wake-capable low-power pins GPIO8..14 carry the buttons, the interrupt line and LED_EN.
# GPIO25 (strapping pin) stays unconnected; GPIO2/3 read the USB-C CC lines; GPIO13 supplies the NFC tag (see U11).
esp_pins = {"3": "+3V3", "15": "+3V3", "8": "EN",
            "22": "INT_N",       # GPIO8: charger and gauge interrupt (open drain), strapping: high
            "23": "BOOT",        # GPIO9: button on/off, BOOT
            "20": "BTN_UP",      # GPIO10
            "21": "BTN_DOWN",    # GPIO11
            "16": "BTN_MODE",    # GPIO12
            "13": "LED_EN",      # GPIO14
            "12": "NFC_VCC",     # GPIO13: supply of the NFC tag, only while the firmware talks to it
            "10": "LED_ISENSE",  # GPIO1 ADC1_CH0
            "5": "CC1_SENSE",    # GPIO2 ADC1_CH1
            "6": "CC2_SENSE",    # GPIO3 ADC1_CH2
            "18": "VLED_SENSE",  # GPIO4 ADC1_CH3
            "19": "HB_A",        # GPIO5
            "9": "HB_B",         # GPIO0
            "24": "I2C_SDA",     # GPIO22
            "30": "I2C_SCL",     # GPIO23
            "31": "UART_TX",     # GPIO24 (U0TXD): log output that also works in light sleep
            "26": "USB_DN", "27": "USB_DP"}
for g in ["1", "2", "11", "14"] + [str(i) for i in range(36, 54)]:
    esp_pins[g] = "GND"
for nc in ["4", "7", "17", "28", "29", "32", "33", "34", "35", "25"]:
    esp_pins[nc] = None
part("U1", "ESP32-H2-MINI-1", "ESP32-H2-MINI-1-H4S", "ESP32-H2-MINI-1", "Espressif ESP32-H2-MINI-1-H4S", esp_pins, "mcu")
part("C9", "C", "100n", C0603, "", {"1": "+3V3", "2": "GND"}, "mcu")
part("R11", "R", "10k", R0603, "", {"1": "+3V3", "2": "EN"}, "mcu")
part("C10", "C", "1u", C0603, "", {"1": "EN", "2": "GND"}, "mcu")
part("R12", "R", "10k", R0603, "", {"1": "+3V3", "2": "BOOT"}, "mcu")
part("R13", "R", "10k", R0603, "", {"1": "+3V3", "2": "INT_N"}, "mcu")
part("R16", "R", "4k7", R0603, "", {"1": "+3V3", "2": "I2C_SDA"}, "mcu")
part("R17", "R", "4k7", R0603, "", {"1": "+3V3", "2": "I2C_SCL"}, "mcu")
# Lead assignment per the data sheet's circuit diagram (Littelfuse rev. VL 07/24/26): leads 1 and 3 (outer) common,
# lead 2 (centre) the contact; footprint pad 1 = centre lead, pad 2 = outer leads and bracket.
# Buttons, side-actuated C&K PTS845 with a metal bracket pegged into the board (owner request 2026-12-18: sturdier
# than the Panasonic EVQ-P7C of version 1; 4.5 x 3.4 x 3.3 mm, 1.6 N, 1 million cycles, -40..90 degC; the PTS840
# with leads in plated holes was the step in between) along one long edge; the other three use the internal pull-ups
part("SW1", "SW_Push", "on/off / BOOT", "SW_SPST_CK_PTS845_P", "C&K PTS845VM20PSMTR41M LFS", {"1": "BOOT", "2": "GND"}, "mcu")
part("SW3", "SW_Push", "brightness +", "SW_SPST_CK_PTS845_P", "C&K PTS845VM20PSMTR41M LFS", {"1": "BTN_UP", "2": "GND"}, "mcu")
part("SW4", "SW_Push", "brightness -", "SW_SPST_CK_PTS845_P", "C&K PTS845VM20PSMTR41M LFS", {"1": "BTN_DOWN", "2": "GND"}, "mcu")
part("SW5", "SW_Push", "mode", "SW_SPST_CK_PTS845_P", "C&K PTS845VM20PSMTR41M LFS", {"1": "BTN_MODE", "2": "GND"}, "mcu")
part("SW2", "SW_Push", "RESET", "SW_SPST_TL3342", "E-Switch TL3342F160QG", {"1": "EN", "2": "GND"}, "mcu")
# NFC tag (owner request 2026-12-18): NT3H2111 with an external stick-on coil soldered to the pads TP8/TP9 by two
# short wires. A phone reads the Matter onboarding payload from the tag's EEPROM with field power alone; the
# firmware writes it over I2C (address 0x55). VCC comes from GPIO13 and is on only for that: the chip draws
# 195 uA typ. whenever VCC is present (datasheet table 41), too much for standby. Not in the datasheet: how SDA/SCL
# behave without VCC (bring-up check). FD (open drain) and VOUT (energy harvesting) stay open: no free pin.
# Coil: Molex 1462360151 (15 x 15 mm, ferrite-backed, 2.1 uH): with the chip's 50 pF it needs 15 pF in parallel
# (C28) for 13.56 MHz. R30 is the place for a series capacitor if a coil above 2.76 uH is used (e.g. Molex
# 1462360101, 15 x 25 mm, 3.1 uH: about 390 pF, C28 open). Final trimming with the cell in the enclosure.
part("U11", "NT3H2111", "NT3H2111", "TSSOP-8_3x3mm_P0.65mm", "NXP NT3H2111W0FTTJ",
     {"1": "NFC_LA", "8": "NFC_LB", "6": "NFC_VCC", "3": "I2C_SCL", "5": "I2C_SDA", "4": None, "7": None,
      "2": "GND"}, "nfc")
part("C27", "C", "100n", C0603, "", {"1": "NFC_VCC", "2": "GND"}, "nfc")
part("C28", "C", "15p C0G", C0603, "", {"1": "NFC_LA", "2": "NFC_LB"}, "nfc")
part("R30", "R", "0R", R0603, "", {"1": "NFC_ANT", "2": "NFC_LA"}, "nfc")
part("TP8", "TP", "NFC coil A", "TestPoint_Pad_2.0x2.0mm", "", {"1": "NFC_ANT"}, "nfc")
part("TP9", "TP", "NFC coil B", "TestPoint_Pad_2.0x2.0mm", "", {"1": "NFC_LB"}, "nfc")
# Test points
for ref, net in [("TP1", "UART_TX"), ("TP2", "VBAT"), ("TP3", "VSYS"), ("TP4", "LED_ISENSE"), ("TP5", "GND"),
                 ("TP6", "+3V3"), ("TP7", "VLED")]:
    part(ref, "TP", net, "TestPoint_Pad_D1.0mm", "", {"1": net}, "mcu")

PWR_FLAGS = ["VBUS", "GND", "DW_VCC", "BAT_N", "VBAT", "+3V3"]

BLOCK_TITLES = {
    "usb": "USB-C + ESD + CC lines to the ADC + charger with power path (BQ25628E, 5 V / 3 A)",
    "bat": "18650 + fuse + reverse polarity + protection (S-8261) + fuel gauge (MAX17260)",
    "led": "LED driver: buck-boost TPS63802 + DAC setpoint + current sense + H-bridge DRV8837",
    "mcu": "ESP32-H2 (Thread / Matter) + 3.3 V buck TPS62840 + buttons + test points",
    "nfc": "NFC tag NT3H2111 for pairing (coil soldered to TP8/TP9)",
}
