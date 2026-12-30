import uuid, re, os, sys
sys.path.insert(0, os.path.dirname(__file__))
from design import SYMBOLS, P, PWR_FLAGS, BLOCK_TITLES

LIB = "Ledstrip2"
PROJ = "ledstrip2"
G = 2.54
# Fixed UUID seeds: a regenerated schematic keeps the link to the routed board.
ROOT = str(uuid.uuid5(uuid.NAMESPACE_URL, 'ledstrip2-root'))
SYMU = lambda ref: str(uuid.uuid5(uuid.NAMESPACE_URL, 'ledstrip2-sym-' + ref))
U = lambda: str(uuid.uuid4())
F = lambda v: f"{v:.4f}".rstrip("0").rstrip(".") if isinstance(v, float) else str(v)
HIDE = "(hide yes)"


def eff(size=1.27, hide=False, justify=None):
    s = f"(effects (font (size {size} {size}))"
    if justify: s += f" (justify {justify})"
    if hide: s += f" {HIDE}"
    return s + ")"


# ------------------------------------------------------------ symbol geometry
def ic_geom(d):
    """return body rect (x1,y1,x2,y2) in symbol coords (y up) and pins [(num,name,type,x,y,ang)]"""
    w = d["w"]
    L, R, T, B = d.get("left", []), d.get("right", []), d.get("top", []), d.get("bottom", [])
    rows = max(len(L), len(R), 1)
    h = (rows + 1) * G
    h = max(h, 2 * G * 2)
    half_w = round(w / 2 / G) * G
    half_h = round(h / 2 / G) * G
    pins = []
    plen = G
    for i, (n, nm, t) in enumerate(L):
        y = half_h - G * (i + 1)
        pins.append((n, nm, t, -half_w - plen, y, 0))
    for i, (n, nm, t) in enumerate(R):
        y = half_h - G * (i + 1)
        pins.append((n, nm, t, half_w + plen, y, 180))
    for i, (n, nm, t) in enumerate(T):
        x = -G * (len(T) - 1) + 2 * G * i
        pins.append((n, nm, t, x, half_h + plen, 270))
    for i, (n, nm, t) in enumerate(B):
        x = -G * (len(B) - 1) + 2 * G * i
        pins.append((n, nm, t, x, -half_h - plen, 90))
    return (-half_w, -half_h, half_w, half_h), pins, plen


def two_geom(d):
    a, b = d["two"]
    return (-1.27, -2.54, 1.27, 2.54), [(a, "~", "passive", 0, 5.08, 270), (b, "~", "passive", 0, -5.08, 90)], 2.54


def geom(symname):
    d = SYMBOLS[symname]
    return two_geom(d) if "two" in d else ic_geom(d)


def pin_sx(p, plen):
    n, nm, t, x, y, a = p
    return (f'(pin {t} line (at {F(x)} {F(y)} {a}) (length {F(plen)}) '
            f'(name "{nm}" {eff()}) (number "{n}" {eff()}))')


def body_graphics(shape, rect):
    st = "(stroke (width 0.254) (type default))"
    if shape == "R":
        return f'(rectangle (start -1.016 -2.54) (end 1.016 2.54) {st} (fill (type none)))'
    if shape == "C":
        return (f'(polyline (pts (xy -2.032 -0.762) (xy 2.032 -0.762)) (stroke (width 0.508) (type default)) (fill (type none)))'
                f'(polyline (pts (xy -2.032 0.762) (xy 2.032 0.762)) (stroke (width 0.508) (type default)) (fill (type none)))'
                f'(polyline (pts (xy 0 2.54) (xy 0 0.762)) {st} (fill (type none)))'
                f'(polyline (pts (xy 0 -2.54) (xy 0 -0.762)) {st} (fill (type none)))')
    if shape == "L":
        arcs = ""
        for i in range(4):
            y0 = 2.54 - i * 1.27
            arcs += (f'(arc (start 0 {F(y0)}) (mid 0.635 {F(y0-0.635)}) (end 0 {F(y0-1.27)}) {st} (fill (type none)))')
        return arcs
    if shape in ("D", "LED"):
        g = (f'(polyline (pts (xy -1.27 1.27) (xy 1.27 1.27) (xy 0 -1.27) (xy -1.27 1.27)) {st} (fill (type none)))'
             f'(polyline (pts (xy -1.27 -1.27) (xy 1.27 -1.27)) {st} (fill (type none)))'
             f'(polyline (pts (xy 0 2.54) (xy 0 1.27)) {st} (fill (type none)))'
             f'(polyline (pts (xy 0 -2.54) (xy 0 -1.27)) {st} (fill (type none)))')
        if shape == "LED":
            g += (f'(polyline (pts (xy 1.778 0.254) (xy 3.048 -1.016)) {st} (fill (type none)))'
                  f'(polyline (pts (xy 1.778 1.27) (xy 3.048 0)) {st} (fill (type none)))')
        return g
    if shape == "SW":
        return (f'(circle (center 0 1.27) (radius 0.508) {st} (fill (type none)))'
                f'(circle (center 0 -1.27) (radius 0.508) {st} (fill (type none)))'
                f'(polyline (pts (xy -1.016 -1.27) (xy -1.016 1.778)) {st} (fill (type none)))'
                f'(polyline (pts (xy -1.778 0) (xy -1.016 0)) {st} (fill (type none)))'
                f'(polyline (pts (xy 0 2.54) (xy 0 1.778)) {st} (fill (type none)))'
                f'(polyline (pts (xy 0 -2.54) (xy 0 -1.778)) {st} (fill (type none)))')
    x1, y1, x2, y2 = rect
    return f'(rectangle (start {F(x1)} {F(y1)}) (end {F(x2)} {F(y2)}) {st} (fill (type background)))'


def lib_symbol(symname, prefixed):
    d = SYMBOLS[symname]
    rect, pins, plen = geom(symname)
    name = f"{LIB}:{symname}" if prefixed else symname
    two = "two" in d
    hdr = f'(symbol "{name}"'
    if two:
        hdr += ' (pin_numbers (hide yes)) (pin_names (offset 0) (hide yes))'
    else:
        hdr += ' (pin_names (offset 1.016))'
    hdr += ' (exclude_from_sim no) (in_bom yes) (on_board yes)'
    top = rect[3]
    props = (f'(property "Reference" "{d["ref"]}" (at 0 {F(top + 1.27)} 0) {eff()})'
             f'(property "Value" "{symname}" (at 0 {F(rect[1] - 1.27)} 0) {eff()})'
             f'(property "Footprint" "" (at 0 0 0) {eff(hide=True)})'
             f'(property "Datasheet" "" (at 0 0 0) {eff(hide=True)})'
             f'(property "Description" "" (at 0 0 0) {eff(hide=True)})')
    shape = d.get("shape", "IC")
    body = f'(symbol "{symname}_0_1" {body_graphics(shape, rect)})'
    pinsx = f'(symbol "{symname}_1_1" ' + " ".join(pin_sx(p, plen) for p in pins) + ')'
    return f'{hdr} {props} {body} {pinsx})'


PWR_FLAG_LIB = lambda prefixed: (
    f'(symbol "{LIB + ":" if prefixed else ""}PWR_FLAG" (power) (pin_numbers (hide yes)) (pin_names (offset 0) (hide yes))'
    f' (exclude_from_sim no) (in_bom yes) (on_board yes)'
    f'(property "Reference" "#FLG" (at 0 1.905 0) {eff(hide=True)})'
    f'(property "Value" "PWR_FLAG" (at 0 3.81 0) {eff()})'
    f'(property "Footprint" "" (at 0 0 0) {eff(hide=True)})'
    f'(property "Datasheet" "" (at 0 0 0) {eff(hide=True)})'
    f'(property "Description" "" (at 0 0 0) {eff(hide=True)})'
    f'(symbol "PWR_FLAG_0_0" (pin power_out line (at 0 0 90) (length 0) (name "pwr" {eff()}) (number "1" {eff()})))'
    f'(symbol "PWR_FLAG_0_1" (polyline (pts (xy 0 0) (xy 0 1.27) (xy -1.016 1.905) (xy 0 2.54) (xy 1.016 1.905) (xy 0 1.27))'
    f' (stroke (width 0) (type default)) (fill (type none)))))')


# ------------------------------------------------------------ ESP symbol from Espressif lib
def extract_block(text, start_pat):
    i = text.index(start_pat)
    depth = 0
    for j in range(i, len(text)):
        if text[j] == "(":
            depth += 1
        elif text[j] == ")":
            depth -= 1
            if depth == 0:
                return text[i:j + 1]


# The module symbol comes from the version 1 project library (originally espressif/kicad-libraries)
ESP_SYM_FILE = os.environ.get("LEDSTRIP_ESP_SYM", os.path.join(os.path.dirname(__file__), "..", "..", "..",
                                                                 "ledstrip", "kicad", "Ledstrip.kicad_sym"))
ESP_TXT = open(ESP_SYM_FILE).read()
ESP_SYM = extract_block(ESP_TXT, '(symbol "ESP32-H2-MINI-1"')
from kiutils.symbol import SymbolLib as _SL
_esp = [x for x in _SL.from_file(ESP_SYM_FILE).symbols if x.entryName == "ESP32-H2-MINI-1"][0]
ESP_PINS = [(p.number, p.name, p.electricalType, p.position.X, p.position.Y, int(p.position.angle or 0)) for u in _esp.units for p in u.pins]
assert len(ESP_PINS) == 53, len(ESP_PINS)
ESP_RECT = (-33.02 + 2.54, -27.94 + 2.54, 34.29 - 2.54, 27.94 - 2.54)


def esp_lib(prefixed):
    name = f"{LIB}:ESP32-H2-MINI-1" if prefixed else "ESP32-H2-MINI-1"
    x1, y1, x2, y2 = ESP_RECT
    out = (f'(symbol "{name}" (pin_names (offset 1.016)) (exclude_from_sim no) (in_bom yes) (on_board yes)'
           f'(property "Reference" "U" (at 0 {F(y2 + 3.81)} 0) {eff()})'
           f'(property "Value" "ESP32-H2-MINI-1" (at 0 {F(y1 - 3.81)} 0) {eff()})'
           f'(property "Footprint" "{LIB}:ESP32-H2-MINI-1" (at 0 0 0) {eff(hide=True)})'
           f'(property "Datasheet" "https://www.espressif.com/sites/default/files/documentation/esp32-h2-mini-1_mini-1u_datasheet_en.pdf" (at 0 0 0) {eff(hide=True)})'
           f'(property "Description" "ESP32-H2 module, Thread/Zigbee/BLE" (at 0 0 0) {eff(hide=True)})'
           f'(symbol "ESP32-H2-MINI-1_0_1" (rectangle (start {F(x1)} {F(y1)}) (end {F(x2)} {F(y2)})'
           f' (stroke (width 0.254) (type default)) (fill (type background))))'
           f'(symbol "ESP32-H2-MINI-1_1_1"')
    seen = set()
    for (n, nm, t, x, y, a) in ESP_PINS:
        hide = " (hide yes)" if (x, y) in seen or t == "no_connect" else ""
        seen.add((x, y))
        out += (f' (pin {t} line (at {F(x)} {F(y)} {a}) (length 2.54){hide}'
                f' (name "{nm}" {eff()}) (number "{n}" {eff()}))')
    return out + "))"


def sym_pins(symname):
    if symname == "ESP32-H2-MINI-1":
        return ESP_RECT, ESP_PINS
    r, p, _ = geom(symname)
    return r, p


# ------------------------------------------------------------ placement + bbox
STUB = 2 * G


def text_w(s, size=1.27):
    return len(s) * size * 0.95 + 1


def footprint_of(symname, part):
    return part["fp"]


def plan(part):
    """compute local (relative to symbol origin, schematic coords y down) items and bbox"""
    rect, pins = sym_pins(part["sym"])
    x1, y1, x2, y2 = rect
    bb = [x1, -y2, x2, -y1]  # sch coords
    items = []
    seen = set()
    for (n, nm, t, px, py, a) in pins:
        sx, sy = px, -py
        net = part["pins"].get(n, "__missing__")
        if net == "__missing__":
            raise SystemExit(f"{part['ref']} pin {n} not assigned")
        if (sx, sy) in seen:  # stacked pins (ESP GND)
            continue
        seen.add((sx, sy))
        if net is None:
            items.append(("nc", sx, sy))
            bb = [min(bb[0], sx - 1), min(bb[1], sy - 1), max(bb[2], sx + 1), max(bb[3], sy + 1)]
            continue
        dx = {0: -1, 180: 1, 90: 0, 270: 0}[a]
        dy = {0: 0, 180: 0, 90: 1, 270: -1}[a]
        ex, ey = sx + dx * STUB, sy + dy * STUB
        lang = {(-1, 0): 180, (1, 0): 0, (0, -1): 90, (0, 1): 270}[(dx, dy)]
        items.append(("stub", sx, sy, ex, ey, net, lang))
        tw = text_w(net)
        lx1, ly1, lx2, ly2 = ex, ey, ex, ey
        if lang == 0: lx2 += tw; ly1 -= 1.5; ly2 += 0.5
        if lang == 180: lx1 -= tw; ly1 -= 1.5; ly2 += 0.5
        if lang == 90: ly1 -= tw; lx1 -= 1.5; lx2 += 0.5
        if lang == 270: ly2 += tw; lx1 -= 1.5; lx2 += 0.5
        bb = [min(bb[0], lx1, sx), min(bb[1], ly1, sy), max(bb[2], lx2, sx), max(bb[3], ly2, sy)]
    # property text
    two = "two" in SYMBOLS.get(part["sym"], {})
    if two:
        props = [("Reference", part["ref"], 2.54, -1.27, "left"), ("Value", part["value"], 2.54, 1.27, "left")]
        for _, s, ox, oy, _j in props:
            bb[2] = max(bb[2], ox + text_w(s))
    else:
        top, bot = bb[1], bb[3]
        props = [("Reference", part["ref"], 0, -rect[3] - 1.27 if part["sym"] != "ESP32-H2-MINI-1" else -30.48, None),
                 ("Value", part["value"], 0, -rect[1] + 1.27 if part["sym"] != "ESP32-H2-MINI-1" else 30.48, None)]
        # avoid clash with top/bottom pin labels: put ref/value left-aligned at the box's top-left / bottom-left
        props = [("Reference", part["ref"], rect[0], -rect[3] - 1.27, "left"),
                 ("Value", part["value"], rect[0], -rect[1] + 2.54, "left")]
        if part["sym"] == "ESP32-H2-MINI-1":
            props = [("Reference", part["ref"], -7.62, -2.54, "left"),
                     ("Value", part["value"], -7.62, 0, "left")]
        for _, s, ox, oy, _j in props:
            bb = [min(bb[0], ox), min(bb[1], oy - 1.5), max(bb[2], ox + text_w(s)), max(bb[3], oy + 1.5)]
    return items, props, bb


def snap(v):
    return round(v / G) * G


# blocks laid out in fixed regions on A3; parts packed into rows inside each region
REGIONS = {  # x0, y0, x1, y1 (mm), paper 594 x 470 mm (A2 plus 50 mm for the NFC block)
    "usb": (20, 25, 285, 190),
    "bat": (295, 25, 570, 150),
    "mcu": (20, 205, 285, 395),
    "led": (295, 165, 570, 345),
    "nfc": (295, 402, 470, 455),
}
PAD = 3.0


def layout():
    placed = []
    for blk, (x0, y0, x1, y1) in REGIONS.items():
        parts = [p for p in P if p["block"] == blk]
        # big parts first
        parts.sort(key=lambda p: -(plan(p)[2][2] - plan(p)[2][0]) * (plan(p)[2][3] - plan(p)[2][1]))
        cx, cy, rowh = x0, y0 + 8, 0
        for p in parts:
            items, props, bb = plan(p)
            w, h = bb[2] - bb[0], bb[3] - bb[1]
            if cx + w > x1:
                cx, cy, rowh = x0, cy + rowh + PAD, 0
            ox, oy = snap(cx - bb[0] + 1.27), snap(cy - bb[1] + 1.27)
            p["sch_at"] = (ox, oy)
            p["sch_bb"] = (bb[0] + ox, bb[1] + oy, bb[2] + ox, bb[3] + oy)
            placed.append(p)
            cx += w + PAD + 2.54
            rowh = max(rowh, h + 2.54)
        if cy + rowh > y1:
            print(f"WARNING block {blk} overflows region by {cy + rowh - y1:.1f} mm")
    # overlap check
    for i, a in enumerate(placed):
        for b in placed[i + 1:]:
            A, B = a["sch_bb"], b["sch_bb"]
            if A[0] < B[2] and B[0] < A[2] and A[1] < B[3] and B[1] < A[3]:
                print("OVERLAP", a["ref"], b["ref"])
    return placed


# ------------------------------------------------------------ emit
def emit(out_path):
    placed = layout()
    used = sorted({p["sym"] for p in P})
    libs = []
    for s in used:
        libs.append(esp_lib(True) if s == "ESP32-H2-MINI-1" else lib_symbol(s, True))
    libs.append(PWR_FLAG_LIB(True))
    body = []
    for p in placed:
        ox, oy = p["sch_at"]
        items, props, bb = plan(p)
        pins = [pp[0] for pp in sym_pins(p["sym"])[1]]
        s = (f'(symbol (lib_id "{LIB}:{p["sym"]}") (at {F(ox)} {F(oy)} 0) (unit 1) (exclude_from_sim no)'
             # test points are bare pads: not in the BOM (the library footprint says the same)
             f' (in_bom {"no" if p["sym"] == "TP" else "yes"}) (on_board yes) (dnp no) (uuid "{SYMU(p["ref"])}")')
        for key, val, px, py, j in props:
            s += f'(property "{key}" "{val}" (at {F(ox + px)} {F(oy + py)} 0) {eff(justify=j)})'
        s += f'(property "Footprint" "{LIB}:{p["fp"]}" (at {F(ox)} {F(oy)} 0) {eff(hide=True)})'
        s += f'(property "Datasheet" "" (at {F(ox)} {F(oy)} 0) {eff(hide=True)})'
        s += f'(property "Description" "" (at {F(ox)} {F(oy)} 0) {eff(hide=True)})'
        if p["mpn"]:  # as in gen_pcb.py only with a value, otherwise DRC reports footprint_symbol_field_mismatch
            s += f'(property "MPN" "{p["mpn"]}" (at {F(ox)} {F(oy)} 0) {eff(hide=True)})'
        for n in pins:
            s += f'(pin "{n}" (uuid "{U()}"))'
        s += f'(instances (project "{PROJ}" (path "/{ROOT}" (reference "{p["ref"]}") (unit 1)))))'
        body.append(s)
        for it in items:
            if it[0] == "nc":
                body.append(f'(no_connect (at {F(ox + it[1])} {F(oy + it[2])}) (uuid "{U()}"))')
            else:
                _, sx, sy, ex, ey, net, lang = it
                body.append(f'(wire (pts (xy {F(ox + sx)} {F(oy + sy)}) (xy {F(ox + ex)} {F(oy + ey)}))'
                            f' (stroke (width 0) (type default)) (uuid "{U()}"))')
                j = "left bottom" if lang in (0, 90) else "right bottom"
                body.append(f'(label "{net}" (at {F(ox + ex)} {F(oy + ey)} {lang}) (fields_autoplaced yes)'
                            f' {eff(justify=j)} (uuid "{U()}"))')
    # power flags in ldo region bottom
    fx, fy = 302.26, 373.38
    for i, net in enumerate(PWR_FLAGS):
        x = fx + i * 15.24
        body.append(f'(symbol (lib_id "{LIB}:PWR_FLAG") (at {F(x)} {F(fy)} 0) (unit 1) (exclude_from_sim no)'
                    f' (in_bom yes) (on_board yes) (dnp no) (uuid "{U()}")'
                    f'(property "Reference" "#FLG0{i + 1}" (at {F(x)} {F(fy - 1.905)} 0) {eff(hide=True)})'
                    f'(property "Value" "PWR_FLAG" (at {F(x)} {F(fy - 3.81)} 0) {eff()})'
                    f'(property "Footprint" "" (at {F(x)} {F(fy)} 0) {eff(hide=True)})'
                    f'(property "Datasheet" "" (at {F(x)} {F(fy)} 0) {eff(hide=True)})'
                    f'(property "Description" "" (at {F(x)} {F(fy)} 0) {eff(hide=True)})'
                    f'(pin "1" (uuid "{U()}"))'
                    f'(instances (project "{PROJ}" (path "/{ROOT}" (reference "#FLG0{i + 1}") (unit 1)))))')
        body.append(f'(wire (pts (xy {F(x)} {F(fy)}) (xy {F(x)} {F(fy + 5.08)})) (stroke (width 0) (type default)) (uuid "{U()}"))')
        body.append(f'(label "{net}" (at {F(x)} {F(fy + 5.08)} 270) (fields_autoplaced yes) {eff(justify="right bottom")} (uuid "{U()}"))')
    # block titles + frames + notes
    for blk, (x0, y0, x1, y1) in REGIONS.items():
        body.append(f'(rectangle (start {F(x0 - 3)} {F(y0 - 3)}) (end {F(x1 + 3)} {F(y1 + 3)})'
                    f' (stroke (width 0.3) (type dash)) (fill (type none)) (uuid "{U()}"))')
        body.append(f'(text "{BLOCK_TITLES[blk]}" (exclude_from_sim no) (at {F(x0)} {F(y0 + 2)} 0)'
                    f' (effects (font (size 2.5 2.5) (bold yes)) (justify left bottom)) (uuid "{U()}"))')
    notes = [
        "NOTES",
        "Wake-capable pins: GPIO9 on/off + BOOT, GPIO10 brightness +, GPIO11 brightness -, GPIO12 mode, GPIO8 INT_N, GPIO14 LED_EN",
        "GPIO5 = HB_A, GPIO0 = HB_B (H-bridge, both low = off), GPIO1 = LED_ISENSE (1.25 V/A), GPIO4 = VLED_SENSE (x 0.32)",
        "I2C: GPIO22 SDA, GPIO23 SCL. BQ25628E 0x6A, MAX17260 0x36, MCP4725A1 0x62, NT3H2111 0x55",
        "VLED = 4.99 V - V(DAC) - 0.383 x V(ISENSE) (4.5 V at 1 A); open load: 5.0 V; converter and sense amplifier on with LED_EN",
        "Charger: ILIM 931R = 2.69 A input limit in hardware; charge current/voltage set by the firmware (max. 1.76 A)",
        "TH1 (charger) and TH2 (gauge) sit on the bottom side under the cell holder; GPIO25 (strapping) is open",
        "GPIO2/3 = CC1/CC2 (ADC: 0.25-0.61 V default, 0.70-1.16 V 1.5 A, 1.31-2.04 V 3 A); GPIO13 = NFC_VCC, high only for writing",
        "No audible noise: U4 MODE = LED_EN (forced PWM while on), bridge PWM above 20 kHz",
        "U6 pin 5 (VBUS) stays open: connected, the pull-up on D+ would feed the USB socket while the cell supplies the board",
    ]
    for i, n in enumerate(notes):
        body.append(f'(text "{n}" (exclude_from_sim no) (at 400 {F(358 + i * 4)} 0) {eff(1.5, justify="left bottom")} (uuid "{U()}"))')

    out = (f'(kicad_sch (version 20250114) (generator "eeschema") (generator_version "9.0") (uuid "{ROOT}") (paper "User" 594 470)'
           f'(title_block (title "Matter driver for LED fairy lights, version 2") (date "2026-12-17") (rev "A")'
           f' (comment 1 "ESP32-H2 Thread/Matter, 1S Li-ion, BQ25628E, MAX17260, TPS63802, H-bridge") (comment 2 "Generated - run ERC/DRC before ordering"))'
           f'(lib_symbols {" ".join(libs)})\n' + "\n".join(body) +
           f'\n(sheet_instances (path "/" (page "1"))))\n')
    open(out_path, "w").write(out)
    # symbol library file for the project
    lib = '(kicad_symbol_lib (version 20241209) (generator "kicad_symbol_editor") (generator_version "9.0")\n'
    lib += "\n".join(esp_lib(False) if s == "ESP32-H2-MINI-1" else lib_symbol(s, False) for s in used)
    lib += "\n" + PWR_FLAG_LIB(False) + ")\n"
    open(os.path.join(os.path.dirname(out_path), f"{LIB}.kicad_sym"), "w").write(lib)
    return placed


if __name__ == "__main__":
    emit(sys.argv[1])
