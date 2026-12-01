"""Single source of truth: parts, symbols, footprints, nets.
Schematic and PCB are both generated from this file."""

# ---------------------------------------------------------------- symbols
# side lists: (pin_number, pin_name, electrical_type)
SYMBOLS = {
    # Charger IC Microchip MCP73833 (DFN-10): pins per datasheet DS22005B, EP (11) to VSS
    "MCP73833": dict(ref="U", w=20.32, left=[("1", "VDD", "power_in"), ("2", "VDD", "power_in"),
                                             ("8", "THERM", "input"), ("6", "PROG", "passive")],
                     right=[("9", "VBAT", "power_out"), ("10", "VBAT", "passive"),
                            ("3", "~{STAT1}", "open_collector"), ("4", "~{STAT2}", "open_collector"),
                            ("7", "~{PG}", "open_collector")],
                     bottom=[("5", "VSS", "power_in"), ("11", "EP", "passive")]),
    # Battery protection ABLIC S-8261 (SOT-23-6), pinout like DW01A; DP (4) left open
    "S-8261": dict(ref="U", w=15.24, left=[("5", "VDD", "power_in"), ("2", "VM", "input"), ("4", "DP", "input")],
                   right=[("1", "DO", "output"), ("3", "CO", "output")],
                   bottom=[("6", "VSS", "power_in")]),
    # Dual-N-MOSFET Diodes DMN2024UTS (TSSOP-8): 1/8 D, 2/3 S1, 4 G1, 5 G2, 6/7 S2
    "DMN2024UTS": dict(ref="Q", w=15.24, left=[("4", "G1", "input"), ("5", "G2", "input")],
                       right=[("2", "S1", "passive"), ("3", "S1", "passive"), ("6", "S2", "passive"), ("7", "S2", "passive")],
                       top=[("1", "D", "passive"), ("8", "D", "passive")]),
    # Boost TI TPS61023 (SOT-563): 1 FB, 2 EN, 3 VIN, 4 GND, 5 SW, 6 VOUT; synchronous, output disconnect in shutdown
    "TPS61023": dict(ref="U", w=15.24, left=[("3", "VIN", "power_in"), ("2", "EN", "input"), ("1", "FB", "input")],
                     right=[("5", "SW", "passive"), ("6", "VOUT", "power_out")],
                     bottom=[("4", "GND", "power_in")]),
    "RT9080-33": dict(ref="U", w=15.24, left=[("1", "VIN", "power_in"), ("3", "EN", "input")],
                      right=[("5", "VOUT", "power_out"), ("4", "NC", "no_connect")],
                      bottom=[("2", "GND", "power_in")]),
    "AO3400A": dict(ref="Q", w=10.16, left=[("1", "G", "input")], top=[("3", "D", "passive")],
                    bottom=[("2", "S", "passive")]),
    # P-MOSFET AOS AO3401A (SOT-23): 1 G, 2 S, 3 D (like AO3400A)
    "AO3401A": dict(ref="Q", w=10.16, left=[("1", "G", "input")], top=[("3", "D", "passive")],
                    bottom=[("2", "S", "passive")]),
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
    # two-pin vertical parts (pin "a" top, pin "b" bottom)
    "R": dict(ref="R", two=("1", "2"), shape="R"),
    "C": dict(ref="C", two=("1", "2"), shape="C"),
    "L": dict(ref="L", two=("1", "2"), shape="L"),
    "D_Schottky": dict(ref="D", two=("2", "1"), shape="D"),   # top = anode(2), bottom = cathode(1)
    "LED": dict(ref="D", two=("2", "1"), shape="LED"),
    "SW_Push": dict(ref="SW", two=("1", "2"), shape="SW"),
}

# ---------------------------------------------------------------- footprints (project-local copies)
FP_SRC = {
    "R_0603_1608Metric": "fp/Resistor_SMD.pretty",
    "C_0603_1608Metric": "fp/Capacitor_SMD.pretty",
    "C_0805_2012Metric": "fp/Capacitor_SMD.pretty",
    "LED_0603_1608Metric": "fp/LED_SMD.pretty",
    "L_Bourns-SRN4018": "fp/Inductor_SMD.pretty",
    "SOT-23": "fp/Package_TO_SOT_SMD.pretty",
    "SOT-23-5": "fp/Package_TO_SOT_SMD.pretty",
    "SOT-23-6": "fp/Package_TO_SOT_SMD.pretty",
    "TSSOP-8_4.4x3mm_P0.65mm": "fp/Package_SO.pretty",
    "DFN-10-1EP_3x3mm_P0.5mm_EP1.58x2.35mm": "fp/Package_DFN_QFN.pretty",
    "SOT-563": "fp/Package_TO_SOT_SMD.pretty",
    "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal": "fp/Connector_USB.pretty",
    "JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal": "fp/Connector_JST.pretty",
    "BatteryHolder_MPD_BH-18650-PC": "fp/Battery.pretty",
    "D_SOD-323": "fp/Diode_SMD.pretty",
    "SW_SPST_TL3342": "fp/Button_Switch_SMD.pretty",
    "SW_SPST_EVQP7C": "fp/Button_Switch_SMD.pretty",
    "ESP32-H2-MINI-1": "esp/footprints/Espressif.pretty",
}

R0603, C0603, C0805 = "R_0603_1608Metric", "C_0603_1608Metric", "C_0805_2012Metric"

# ---------------------------------------------------------------- parts
# ref, symbol, value, footprint, mpn, {pin: net}, block
P = []
def part(ref, sym, value, fp, mpn, pins, block):
    P.append(dict(ref=ref, sym=sym, value=value, fp=fp, mpn=mpn, pins=pins, block=block))

# --- USB + charging
part("J1", "USB_C_16P", "USB-C", "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal", "GCT USB4105-GF-A",
     {"A4": "VBUS", "A9": "VBUS", "B4": "VBUS", "B9": "VBUS", "A5": "CC1", "B5": "CC2",
      "A6": "USB_DP", "B6": "USB_DP", "A7": "USB_DN", "B7": "USB_DN", "A8": None, "B8": None,
      "A1": "GND", "A12": "GND", "B1": "GND", "B12": "GND", "SH": "GND"}, "usb")
# ESD protection right behind the connector: D- via I/O1, D+ via I/O2, clamping to VBUS/GND
part("U6", "USBLC6-2SC6", "USBLC6-2SC6", "SOT-23-6", "ST USBLC6-2SC6",
     {"1": "USB_DN", "6": "USB_DN", "3": "USB_DP", "4": "USB_DP", "5": "VBUS", "2": "GND"}, "usb")
part("R1", "R", "5k1", R0603, "", {"1": "CC1", "2": "GND"}, "usb")
part("R2", "R", "5k1", R0603, "", {"1": "CC2", "2": "GND"}, "usb")
# Charger IC: STAT1 = charging (red LED), STAT2 = done (green LED), PG unused.
# THERM to the on-board 10k NTC TH1 (50 uA source, charges between 1.23 V and 0.25 V = 24.6k..5k,
# about 2..46 degC with B3380). The 18650 lies directly under the board; TH1 sits above the cell, away from
# the charger and boost hot spots, and measures the board/cell temperature (sufficient for 0.6 A charging).
part("U2", "MCP73833", "MCP73833-AMI/MF", "DFN-10-1EP_3x3mm_P0.5mm_EP1.58x2.35mm", "Microchip MCP73833-AMI/MF",
     {"1": "VBUS", "2": "VBUS", "3": "CHRG", "4": "STDBY", "5": "GND", "6": "PROG", "7": None, "8": "THERM",
      "9": "VBAT", "10": "VBAT", "11": "GND"}, "usb")
part("R3", "R", "1k69 1% (592mA)", R0603, "", {"1": "PROG", "2": "GND"}, "usb")
part("TH1", "R", "10k NTC B3380", R0603, "Murata NCP18XH103F03RB", {"1": "THERM", "2": "GND"}, "usb")
part("C1", "C", "10u", C0805, "", {"1": "VBUS", "2": "GND"}, "usb")
part("C2", "C", "10u", C0805, "", {"1": "VBAT", "2": "GND"}, "usb")
# LEDs matched in brightness (~23 mcd each, Würth WL-SMCD diffused): red 90 mcd/20 mA at ~5 mA,
# green 430 mcd/20 mA at ~1 mA (Vf ~2.7 V at that current).
part("R4", "R", "620", R0603, "", {"1": "VBUS", "2": "LED_CHRG"}, "usb")
part("D2", "LED", "red", "LED_0603_1608Metric", "Würth 150060RS55040", {"2": "LED_CHRG", "1": "CHRG"}, "usb")
part("R5", "R", "2k2", R0603, "", {"1": "VBUS", "2": "LED_STDBY"}, "usb")
part("D3", "LED", "green", "LED_0603_1608Metric", "Würth 150060GS55040", {"2": "LED_STDBY", "1": "STDBY"}, "usb")
# Charge state for the ESP: Schottky from the GPIO (anode) to STAT (cathode). STAT low -> GPIO low via the diode
# (internal pull-up, enabled by the firmware only while USB is present); the diode keeps the LED/VBUS side (up to
# ~5 V) away from the 3.3 V GPIO. GPIO12/GPIO5 are not strapping pins.
part("D4", "D_Schottky", "BAT54WS", "D_SOD-323", "Diodes BAT54WS-7-F", {"2": "CHG_STAT", "1": "CHRG"}, "usb")
part("D5", "D_Schottky", "BAT54WS", "D_SOD-323", "Diodes BAT54WS-7-F", {"2": "DONE_STAT", "1": "STDBY"}, "usb")
part("R16", "R", "100k", R0603, "", {"1": "VBUS", "2": "VBUS_SENSE"}, "usb")
part("R17", "R", "100k", R0603, "", {"1": "VBUS_SENSE", "2": "GND"}, "usb")

# --- Battery + protection
# Battery: one protected 18650 cell (MPD holder is made for protected cells, ~69 mm) in an MPD BH-18650-PC
# holder mounted on the bottom side (through-hole pins). Pin 1 = plus (bottom end, near Q3/charger/boost),
# pin 2 = minus (top end, near the protection Q1/U3). The holder is symmetric: fit it with its "+" mark at
# the "+" on the board.
part("BT1", "BAT_HOLDER", "18650 (protected)", "BatteryHolder_MPD_BH-18650-PC", "MPD BH-18650-PC",
     {"1": "BAT_P", "2": "BAT_N"}, "bat")
# Reverse-polarity protection: P-MOSFET in the plus line, gate to battery minus (BAT_N, not GND: GND is behind Q1).
# Correct polarity: body diode conducts, then Vgs = -Vbat -> channel on, in both directions (charging works).
# Reversed: gate at +, channel off, body diode blocks -> no current.
part("Q3", "AO3401A", "AO3401A", "SOT-23", "AOS AO3401A", {"3": "BAT_P", "2": "VBAT", "1": "BAT_N"}, "bat")
part("U3", "S-8261", "S-8261AAJMD", "SOT-23-6", "ABLIC S-8261AAJMD-G2JT2G",
     {"5": "DW_VCC", "2": "DW_CS", "4": None, "1": "DW_OD", "3": "DW_OC", "6": "BAT_N"}, "bat")
part("Q1", "DMN2024UTS", "DMN2024UTS", "TSSOP-8_4.4x3mm_P0.65mm", "Diodes DMN2024UTS-13",
     {"4": "DW_OD", "5": "DW_OC", "2": "BAT_N", "3": "BAT_N", "6": "GND", "7": "GND",
      "1": "FET_D", "8": "FET_D"}, "bat")
# R6 to VBAT (behind Q3), not to BAT_P: otherwise, with a reversed battery, current would flow through the internal
# VSS->VDD diode of the S-8261 and R6, bypassing Q3. Q3 shifts the thresholds only by I x 85 mOhm (conservative).
part("R6", "R", "470R", R0603, "", {"1": "VBAT", "2": "DW_VCC"}, "bat")
part("C3", "C", "100n", C0603, "", {"1": "DW_VCC", "2": "BAT_N"}, "bat")
part("R7", "R", "2k", R0603, "", {"1": "DW_CS", "2": "GND"}, "bat")
part("R14", "R", "1M", R0603, "", {"1": "VBAT", "2": "VBAT_SENSE"}, "bat")
part("R15", "R", "1M", R0603, "", {"1": "VBAT_SENSE", "2": "GND"}, "bat")
part("C11", "C", "100n", C0603, "", {"1": "VBAT_SENSE", "2": "GND"}, "bat")

# --- Boost 4.5 V + switch
part("U4", "TPS61023", "TPS61023", "SOT-563", "TI TPS61023DRLR",
     {"3": "VBAT", "2": "BOOST_EN", "1": "FB", "5": "SW_NODE", "6": "VLED", "4": "GND"}, "boost")
part("L1", "L", "1u", "L_Bourns-SRN4018", "Bourns SRN4018-1R0Y", {"1": "VBAT", "2": "SW_NODE"}, "boost")
part("C4", "C", "22u", C0805, "", {"1": "VBAT", "2": "GND"}, "boost")
part("C5", "C", "22u", C0805, "", {"1": "VLED", "2": "GND"}, "boost")
part("C12", "C", "22u", C0805, "", {"1": "VLED", "2": "GND"}, "boost")
# Vout = 0.595 V * (1 + 787k/120k) = 4.50 V (TI: bottom R < 300k)
part("R8", "R", "787k 1%", R0603, "", {"1": "VLED", "2": "FB"}, "boost")
part("R9", "R", "120k 1%", R0603, "", {"1": "FB", "2": "GND"}, "boost")
part("R10", "R", "100k", R0603, "", {"1": "BOOST_EN", "2": "GND"}, "boost")
part("J3", "JST_2P_MP", "Fairy light 4.5V (1=+)", "JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal",
     "JST S2B-PH-SM4-TB(LF)(SN)", {"1": "VLED", "2": "LED_N", "MP": None}, "boost")
part("Q2", "AO3400A", "AO3400A", "SOT-23", "AOS AO3400A", {"1": "LED_GATE", "3": "LED_N", "2": "GND"}, "boost")
part("R18", "R", "100R", R0603, "", {"1": "LED_PWM", "2": "LED_GATE"}, "boost")
part("R19", "R", "100k", R0603, "", {"1": "LED_GATE", "2": "GND"}, "boost")

# --- 3.3 V
part("U5", "RT9080-33", "RT9080-33GJ5", "SOT-23-5", "Richtek RT9080-33GJ5",
     {"1": "VBAT", "3": "VBAT", "5": "+3V3", "4": None, "2": "GND"}, "mcu")
part("C7", "C", "1u", C0603, "", {"1": "VBAT", "2": "GND"}, "mcu")
part("C8", "C", "10u", C0805, "", {"1": "+3V3", "2": "GND"}, "mcu")

# --- ESP32-H2
esp_pins = {"3": "+3V3", "15": "+3V3", "8": "EN", "22": "GPIO8", "23": "BOOT",
            "10": "VBAT_SENSE", "18": "VBUS_SENSE", "20": "LED_PWM", "21": "BOOST_EN",
            "26": "USB_DN", "27": "USB_DP", "16": "CHG_STAT", "19": "DONE_STAT"}  # GPIO12, GPIO5
for g in ["1", "2", "11", "14"] + [str(i) for i in range(36, 54)]:
    esp_pins[g] = "GND"
for nc in ["4", "7", "17", "28", "29", "32", "33", "34", "35", "9", "5", "6", "12", "13", "24", "25", "30", "31"]:
    esp_pins[nc] = None
part("U1", "ESP32-H2-MINI-1", "ESP32-H2-MINI-1-H4S", "ESP32-H2-MINI-1", "Espressif ESP32-H2-MINI-1-H4S", esp_pins, "mcu")
part("C9", "C", "100n", C0603, "", {"1": "+3V3", "2": "GND"}, "mcu")
part("R11", "R", "10k", R0603, "", {"1": "+3V3", "2": "EN"}, "mcu")
part("C10", "C", "1u", C0603, "", {"1": "EN", "2": "GND"}, "mcu")
part("R12", "R", "10k", R0603, "", {"1": "+3V3", "2": "BOOT"}, "mcu")
part("R13", "R", "10k", R0603, "", {"1": "+3V3", "2": "GPIO8"}, "mcu")
# SW1 side-actuated (actuator towards the bottom edge): Panasonic EVQ-P7C (with locating pins)
part("SW1", "SW_Push", "BOOT / button", "SW_SPST_EVQP7C", "Panasonic EVQ-P7C01P",
     {"1": "BOOT", "2": "GND"}, "mcu")
part("SW2", "SW_Push", "RESET", "SW_SPST_TL3342", "E-Switch TL3342F160QG", {"1": "EN", "2": "GND"}, "mcu")

PWR_FLAGS = ["VBUS", "GND", "DW_VCC", "BAT_N"]

BLOCK_TITLES = {
    "usb": "USB-C + ESD (USBLC6) + charging (MCP73833, 590 mA)",
    "bat": "Battery protection (S-8261 + DMN2024UTS) + reverse polarity (AO3401A) + battery voltage",
    "boost": "Boost 4.5 V (TPS61023) + low-side switch",
    "mcu": "ESP32-H2 (Thread / Matter) + 3.3 V LDO RT9080 (Iq 2 uA)",
}
