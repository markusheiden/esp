"""Single source of truth: parts, symbols, footprints, nets.
Schematic and PCB are both generated from this file."""

# ---------------------------------------------------------------- symbols
# side lists: (pin_number, pin_name, electrical_type)
SYMBOLS = {
    "TP4056": dict(ref="U", w=20.32, left=[("4", "VCC", "power_in"), ("8", "CE", "input"),
                                           ("1", "TEMP", "input"), ("2", "PROG", "passive")],
                   right=[("5", "BAT", "power_out"), ("7", "~{CHRG}", "open_collector"),
                          ("6", "~{STDBY}", "open_collector")],
                   bottom=[("3", "GND", "power_in"), ("9", "EP", "passive")]),
    "DW01A": dict(ref="U", w=15.24, left=[("5", "VCC", "power_in"), ("2", "CS", "input"), ("4", "TD", "input")],
                  right=[("1", "OD", "output"), ("3", "OC", "output")],
                  bottom=[("6", "VSS", "power_in")]),
    "FS8205A": dict(ref="Q", w=15.24, left=[("4", "G1", "input"), ("5", "G2", "input")],
                    right=[("2", "S1", "passive"), ("3", "S1", "passive"), ("6", "S2", "passive"), ("7", "S2", "passive")],
                    top=[("1", "D", "passive"), ("8", "D", "passive")]),
    "MT3608": dict(ref="U", w=15.24, left=[("5", "IN", "power_in"), ("4", "EN", "input"), ("6", "NC", "no_connect")],
                   right=[("1", "SW", "output"), ("3", "FB", "input")],
                   bottom=[("2", "GND", "power_in")]),
    "RT9080-33": dict(ref="U", w=15.24, left=[("1", "VIN", "power_in"), ("3", "EN", "input")],
                      right=[("5", "VOUT", "power_out"), ("4", "NC", "no_connect")],
                      bottom=[("2", "GND", "power_in")]),
    "AO3400A": dict(ref="Q", w=10.16, left=[("1", "G", "input")], top=[("3", "D", "passive")],
                    bottom=[("2", "S", "passive")]),
    "USB_C_16P": dict(ref="J", w=15.24,
                      right=[("A4", "VBUS", "passive"), ("A9", "VBUS", "passive"), ("B4", "VBUS", "passive"),
                             ("B9", "VBUS", "passive"), ("A5", "CC1", "bidirectional"), ("B5", "CC2", "bidirectional"),
                             ("A6", "D+", "bidirectional"), ("B6", "D+", "bidirectional"),
                             ("A7", "D-", "bidirectional"), ("B7", "D-", "bidirectional"),
                             ("A8", "SBU1", "bidirectional"), ("B8", "SBU2", "bidirectional")],
                      bottom=[("A1", "GND", "passive"), ("A12", "GND", "passive"), ("B1", "GND", "passive"),
                              ("B12", "GND", "passive"), ("S1", "SHIELD", "passive")]),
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
    "D_SMA": "fp/Diode_SMD.pretty",
    "SOT-23": "fp/Package_TO_SOT_SMD.pretty",
    "SOT-23-5": "fp/Package_TO_SOT_SMD.pretty",
    "SOT-23-6": "fp/Package_TO_SOT_SMD.pretty",
    "TSSOP-8_4.4x3mm_P0.65mm": "fp/Package_SO.pretty",
    "SOIC-8-1EP_3.9x4.9mm_P1.27mm_EP2.41x3.3mm": "fp/Package_SO.pretty",
    "USB_C_Receptacle_HRO_TYPE-C-31-M-12": "fp/Connector_USB.pretty",
    "JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal": "fp/Connector_JST.pretty",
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

# --- USB + Laden
part("J1", "USB_C_16P", "USB-C", "USB_C_Receptacle_HRO_TYPE-C-31-M-12", "HRO TYPE-C-31-M-12",
     {"A4": "VBUS", "A9": "VBUS", "B4": "VBUS", "B9": "VBUS", "A5": "CC1", "B5": "CC2",
      "A6": "USB_DP", "B6": "USB_DP", "A7": "USB_DN", "B7": "USB_DN", "A8": None, "B8": None,
      "A1": "GND", "A12": "GND", "B1": "GND", "B12": "GND", "S1": "GND"}, "usb")
part("R1", "R", "5k1", R0603, "", {"1": "CC1", "2": "GND"}, "usb")
part("R2", "R", "5k1", R0603, "", {"1": "CC2", "2": "GND"}, "usb")
part("U2", "TP4056", "TP4056", "SOIC-8-1EP_3.9x4.9mm_P1.27mm_EP2.41x3.3mm", "TOP POWER TP4056-42-ESOP8",
     {"4": "VBUS", "8": "VBUS", "1": "GND", "2": "PROG", "5": "VBAT", "7": "CHRG", "6": "STDBY",
      "3": "GND", "9": "GND"}, "usb")
part("R3", "R", "2k (580mA)", R0603, "", {"1": "PROG", "2": "GND"}, "usb")
part("C1", "C", "10u", C0805, "", {"1": "VBUS", "2": "GND"}, "usb")
part("C2", "C", "10u", C0805, "", {"1": "VBAT", "2": "GND"}, "usb")
part("R4", "R", "1k", R0603, "", {"1": "VBUS", "2": "LED_CHRG"}, "usb")
part("D2", "LED", "rot", "LED_0603_1608Metric", "", {"2": "LED_CHRG", "1": "CHRG"}, "usb")
part("R5", "R", "1k", R0603, "", {"1": "VBUS", "2": "LED_STDBY"}, "usb")
part("D3", "LED", "grün", "LED_0603_1608Metric", "", {"2": "LED_STDBY", "1": "STDBY"}, "usb")
part("R16", "R", "100k", R0603, "", {"1": "VBUS", "2": "VBUS_SENSE"}, "usb")
part("R17", "R", "100k", R0603, "", {"1": "VBUS_SENSE", "2": "GND"}, "usb")

# --- Akku + Schutz
part("J2", "JST_2P_MP", "Akku 1S (1=+)", "JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal", "JST S2B-PH-SM4-TB(LF)(SN)",
     {"1": "VBAT", "2": "BAT_N", "MP": None}, "bat")
part("U3", "DW01A", "DW01A", "SOT-23-6", "PUOLOP DW01A",
     {"5": "DW_VCC", "2": "DW_CS", "4": None, "1": "DW_OD", "3": "DW_OC", "6": "BAT_N"}, "bat")
part("Q1", "FS8205A", "FS8205A", "TSSOP-8_4.4x3mm_P0.65mm", "Fortune FS8205A",
     {"4": "DW_OD", "5": "DW_OC", "2": "BAT_N", "3": "BAT_N", "6": "GND", "7": "GND",
      "1": "FET_D", "8": "FET_D"}, "bat")
part("R6", "R", "100R", R0603, "", {"1": "VBAT", "2": "DW_VCC"}, "bat")
part("C3", "C", "100n", C0603, "", {"1": "DW_VCC", "2": "BAT_N"}, "bat")
part("R7", "R", "1k", R0603, "", {"1": "DW_CS", "2": "GND"}, "bat")
part("R14", "R", "1M", R0603, "", {"1": "VBAT", "2": "VBAT_SENSE"}, "bat")
part("R15", "R", "1M", R0603, "", {"1": "VBAT_SENSE", "2": "GND"}, "bat")
part("C11", "C", "100n", C0603, "", {"1": "VBAT_SENSE", "2": "GND"}, "bat")

# --- Boost 4,5 V + Schalter
part("U4", "MT3608", "MT3608", "SOT-23-6", "Aerosemi MT3608",
     {"5": "VBAT", "4": "BOOST_EN", "6": None, "1": "SW_NODE", "3": "FB", "2": "GND"}, "boost")
part("L1", "L", "10u", "L_Bourns-SRN4018", "Bourns SRN4018-100M", {"1": "VBAT", "2": "SW_NODE"}, "boost")
part("D1", "D_Schottky", "SS34", "D_SMA", "MDD SS34", {"2": "SW_NODE", "1": "VLED"}, "boost")
part("C4", "C", "22u", C0805, "", {"1": "VBAT", "2": "GND"}, "boost")
part("C5", "C", "22u", C0805, "", {"1": "VLED", "2": "GND"}, "boost")
part("R8", "R", "649k 1%", R0603, "", {"1": "VLED", "2": "FB"}, "boost")
part("R9", "R", "100k 1%", R0603, "", {"1": "FB", "2": "GND"}, "boost")
part("R10", "R", "100k", R0603, "", {"1": "BOOST_EN", "2": "GND"}, "boost")
part("J3", "JST_2P_MP", "Lichterkette 4,5V (1=+)", "JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal",
     "JST S2B-PH-SM4-TB(LF)(SN)", {"1": "VLED", "2": "LED_N", "MP": None}, "boost")
part("Q2", "AO3400A", "AO3400A", "SOT-23", "AOS AO3400A", {"1": "LED_GATE", "3": "LED_N", "2": "GND"}, "boost")
part("R18", "R", "100R", R0603, "", {"1": "LED_PWM", "2": "LED_GATE"}, "boost")
part("R19", "R", "100k", R0603, "", {"1": "LED_GATE", "2": "GND"}, "boost")

# --- 3,3 V
part("U5", "RT9080-33", "RT9080-33GJ5", "SOT-23-5", "Richtek RT9080-33GJ5",
     {"1": "VBAT", "3": "VBAT", "5": "+3V3", "4": None, "2": "GND"}, "mcu")
part("C7", "C", "1u", C0603, "", {"1": "VBAT", "2": "GND"}, "mcu")
part("C8", "C", "10u", C0805, "", {"1": "+3V3", "2": "GND"}, "mcu")

# --- ESP32-H2
esp_pins = {"3": "+3V3", "15": "+3V3", "8": "EN", "22": "GPIO8", "23": "BOOT",
            "10": "VBAT_SENSE", "18": "VBUS_SENSE", "20": "LED_PWM", "21": "BOOST_EN",
            "26": "USB_DN", "27": "USB_DP"}
for g in ["1", "2", "11", "14"] + [str(i) for i in range(36, 54)]:
    esp_pins[g] = "GND"
for nc in ["4", "7", "17", "28", "29", "32", "33", "34", "35", "9", "5", "6", "19", "12", "13", "16", "24", "25", "30", "31"]:
    esp_pins[nc] = None
part("U1", "ESP32-H2-MINI-1", "ESP32-H2-MINI-1-H4S", "ESP32-H2-MINI-1", "Espressif ESP32-H2-MINI-1-H4S", esp_pins, "mcu")
part("C9", "C", "100n", C0603, "", {"1": "+3V3", "2": "GND"}, "mcu")
part("R11", "R", "10k", R0603, "", {"1": "+3V3", "2": "EN"}, "mcu")
part("C10", "C", "1u", C0603, "", {"1": "EN", "2": "GND"}, "mcu")
part("R12", "R", "10k", R0603, "", {"1": "+3V3", "2": "BOOT"}, "mcu")
part("R13", "R", "10k", R0603, "", {"1": "+3V3", "2": "GPIO8"}, "mcu")
# SW1 seitlich betaetigt (Stoessel zur Unterkante): Panasonic EVQ-P7C (mit Zentrierstiften)
part("SW1", "SW_Push", "BOOT / Taster", "SW_SPST_EVQP7C", "Panasonic EVQ-P7C01P",
     {"1": "BOOT", "2": "GND"}, "mcu")
part("SW2", "SW_Push", "RESET", "SW_SPST_TL3342", "E-Switch TL3342F160QG", {"1": "EN", "2": "GND"}, "mcu")

PWR_FLAGS = ["VBUS", "GND", "DW_VCC", "BAT_N"]

BLOCK_TITLES = {
    "usb": "USB-C + Laden (TP4056, 580 mA)",
    "bat": "Akku-Schutz (DW01A + FS8205A) + Akkuspannung",
    "boost": "Boost 4,5 V (MT3608) + Low-Side-Schalter",
    "mcu": "ESP32-H2 (Thread / Matter) + 3,3 V LDO RT9080 (Iq 2 uA)",
}
