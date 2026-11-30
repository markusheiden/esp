import os, sys, math, copy, uuid, shutil
sys.path.insert(0, os.path.dirname(__file__))
from design import P, FP_SRC
from kiutils.footprint import Footprint
from kiutils.board import Board
from kiutils.items.common import Net, Position
from kiutils.items.gritems import GrLine, GrText
from kiutils.items.zones import Zone, ZonePolygon, KeepoutSettings, FillSettings, Hatch
from kiutils.items.common import Effects, Font, Justify
from kiutils.items.fpitems import FpText

# KiCad and Espressif footprint libraries (subfolders per design.FP_SRC)
LIBS = os.environ.get("LICHTERKETTE_LIBS", os.path.join(os.path.dirname(__file__), "..", "libs"))
LIB = "Lichterkette"
# Board as large as the battery (LiPo 103450: 34 x 50 mm)
X0, Y0, W, H = 100.0, 100.0, 34.0, 50.0
# Antenna at the top: the module's antenna part overhangs the top edge (Espressif recommendation: no
# board and no battery under the antenna). Edge 3.1 mm above the module centre reference: topmost pads
# (y = -2.6) keep 0.5 mm edge clearance; only 0.2 mm of the antenna area (from y = -2.9) lies on the board.
U1_EDGE = 3.1

# ref: (x, y, rot)  — absolute mm, rot in degrees (KiCad CCW)
# top: module (antenna overhangs the top edge), left LDO/EN/battery sensing, top-right corner SW1
# middle: left battery connector + protection, right chain connector + low-side FET, boost in between
# bottom: USB-C centred on the bottom edge, charger IC left, charge LEDs right at the edge
PLACE = {
    "U1": (117.0, Y0 + U1_EDGE, 0),
    # left of the module (pins 3V3, EN, VBAT_SENSE)
    "U5": (103.0, 102.6, 0), "C7": (106.6, 102.6, 90), "C8": (108.9, 102.6, 90),
    # row pitch 3.1 mm: room below each part for its reference
    "R11": (103.0, 107.0, 0), "C9": (107.6, 107.0, 0), "C10": (103.0, 110.1, 0),
    "R14": (107.6, 110.1, 0), "R15": (103.0, 113.2, 0), "C11": (107.6, 113.2, 0),
    # right of the module
    "R12": (126.2, 109.2, 0), "R13": (130.6, 109.2, 0),
    # middle
    "J2": (105.2, 120.3, 270),
    "SW2": (117.0, 118.3, 0),  # RESET button exactly in the middle (x = X0 + W/2)
    "J3": (128.9, 120.3, 90),
    "Q1": (105.0, 127.8, 0), "U3": (104.0, 132.3, 0), "R6": (110.0, 132.3, 90), "C3": (112.4, 132.3, 90),
    "R7": (110.6, 127.8, 90),
    # Boost: U4 rotated by 90 degrees -> SW bottom left (to L1/D1), GND bottom middle, FB bottom right.
    # Divider R9/R8 directly right of the FB pin (high-impedance node, away from the SW node),
    # C5 directly at the cathode of D1.
    # TPS61023: left FB/EN/VIN, right VOUT/SW/GND. C4 directly below VIN/GND (input), L1 right at SW,
    # C5/C12 above VOUT (output), divider R8/R9 and EN pull-down R10 left at FB/EN
    "U4": (122.0, 129.5, 0), "C4": (122.0, 133.6, 0), "L1": (126.6, 131.1, 180),
    "C5": (121.9, 127.1, 0), "C12": (121.9, 125.0, 0),
    "R8": (118.6, 127.3, 0), "R9": (118.6, 129.0, 180), "R10": (118.6, 130.7, 180),
    "Q2": (131.8, 127.8, 0), "R18": (130.0, 132.4, 90), "R19": (132.2, 132.4, 90),
    # bottom
    "J1": (117.0, 146.325, 0),  # GCT USB4105: front flush with the edge (footprint marking "PCB Edge")
    # left of USB-C: charger IC, below it the charge LEDs upright at the edge, centred between
    # board edge (x = 100) and USB-C courtyard (x = 111.7)
    "U2": (105.0, 139.5, 0),  # MCP73833 DFN-10: left VDD/STAT/VSS, right VBAT/THERM/PROG
    "R4": (104.7, 144.6, 90), "R5": (107.0, 144.6, 90),
    "D2": (104.7, 148.2, 90), "D3": (107.0, 148.2, 90),
    # charger IC parts directly at the pins, not at the bottom edge: R3 right at the PROG pin,
    # C2 above the VBAT pin, C1 above the VBUS pin (gap below the protection circuit)
    "C1": (103.5, 136.6, 0), "C2": (107.3, 136.6, 0),  # C1 at VDD, C2 at VBAT
    "R20": (109.0, 139.0, 0), "R3": (109.0, 140.9, 0),  # THERM and PROG resistors right at the pins
    "R1": (113.0, 139.4, 0), "R2": (120.4, 139.4, 0), "U6": (117.0, 139.4, 90),  # U6 ESD right behind J1
    "Q3": (112.1, 123.3, 90),  # reverse-polarity protection between J2 and SW2
    "R16": (125.5, 142.2, 0), "R17": (130.0, 142.2, 0),
    # right of USB-C: SW1 side-actuated (pads 0.5 mm from the edge, actuator 0.35 mm beyond the edge)
    "SW1": (127.5, 148.25, 0),
}


def rot(x, y, a):
    r = math.radians(a)
    return x * math.cos(r) + y * math.sin(r), -x * math.sin(r) + y * math.cos(r)


def _mod_usb_c(fp):
    # GCT USB4105: pads on the 0.5 mm pitch are 0.2 mm apart -> local clearance 0.15 mm (tracks next to them
    # keep the larger net class clearance). The GND pads A1/B12/A12/B1 end only 0.175 mm before the
    # locating holes; shortened by 0.08 mm on the hole side it is 0.255 mm (rule: 0.25 mm).
    fp.clearance = 0.15
    for pad in fp.pads:
        if str(pad.number) in ("A1", "B12", "A12", "B1"):
            pad.size.Y = round(pad.size.Y - 0.08, 3)
            pad.position.Y = round(pad.position.Y - 0.04, 3)
    # shield tabs: slots 0.6 -> 0.7 mm wide (AISLER: plated slots >= 0.7 mm), pad 1.0 -> 1.1 mm
    # (annular ring 0.2 mm). The connector's tabs are 0.5 mm wide, so they still fit.
    for pad in fp.pads:
        if str(pad.number) == "SH":
            pad.drill.diameter = 0.7
            pad.size.X = 1.1


def _mod_sot563(fp):
    # SOT-563 (TPS61023): pads per TI land pattern DRL0006A (6x 0.67 x 0.3 mm) instead of 0.675 x 0.35 mm;
    # this keeps 0.2 mm between the pads on the 0.5 mm pitch (net class clearance, no exception)
    for pad in fp.pads:
        pad.size.X, pad.size.Y = 0.67, 0.3


# Adjustments to library footprints; apply to the board and the project library alike
FP_MODS = {
    "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal": _mod_usb_c,
    "SOT-563": _mod_sot563,
}


def load_fp(name):
    fp = Footprint.from_file(os.path.join(LIBS, FP_SRC[name], name + ".kicad_mod"))
    if name in FP_MODS:
        FP_MODS[name](fp)
    return fp


def courtyard(fp):
    pts = []
    for g in fp.graphicItems:
        if getattr(g, "layer", "") == "F.CrtYd":
            for a in ("start", "end"):
                if getattr(g, a, None) is not None:
                    pts.append((getattr(g, a).X, getattr(g, a).Y))
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    return min(xs), min(ys), max(xs), max(ys)


def abs_rect(r, x, y, a):
    cs = [rot(cx, cy, a) for cx in (r[0], r[2]) for cy in (r[1], r[3])]
    return (x + min(c[0] for c in cs), y + min(c[1] for c in cs), x + max(c[0] for c in cs), y + max(c[1] for c in cs))


def build(out_dir, check_only=False):
    nets = sorted({n for p in P for n in p["pins"].values() if n})
    netidx = {n: i + 1 for i, n in enumerate(nets)}
    b = Board.create_new()
    b.nets = [Net(0, "")] + [Net(netidx[n], "/" + n) for n in nets]
    rects = {}
    for p in P:
        x, y, a = PLACE[p["ref"]]
        fp = load_fp(p["fp"])
        fp.libId = f"{LIB}:{p['fp']}"
        fp.position = Position(X=x, Y=y, angle=a if a else None)
        fp.layer = "F.Cu"
        fp.tstamp = None
        fp.path = "/" + str(uuid.uuid5(uuid.NAMESPACE_URL, "lichterkette-sym-" + p["ref"]))
        fp.properties = {"MPN": p["mpn"]} if p["mpn"] else {}
        # Footprints in KiCad 10 format carry reference/value only as properties; for the board
        # (kiutils writes the older format) create them as fp_text, otherwise the reference is missing
        if not any(type(g).__name__ == "FpText" and g.type == "reference" for g in fp.graphicItems):
            top = courtyard(fp)[1]
            fp.graphicItems.append(FpText(type="reference", text=p["ref"], position=Position(0, top - 0.8),
                                          layer="F.SilkS", effects=Effects(font=Font(height=1.0, width=1.0, thickness=0.15))))
            fp.graphicItems.append(FpText(type="value", text=p["value"], position=Position(0, -top + 0.8),
                                          layer="F.Fab", effects=Effects(font=Font(height=1.0, width=1.0, thickness=0.15))))
        for g in fp.graphicItems:
            if type(g).__name__ == "FpText":
                if g.type == "reference":
                    g.text = p["ref"]
                elif g.type == "value":
                    g.text = p["value"]
                g.position.angle = ((g.position.angle or 0) + a) % 360 or None
            if type(g).__name__ == "FpText" and g.text == "${REFERENCE}" and g.layer == "F.Fab":
                pass
        for pad in fp.pads:
            num = str(pad.number)
            pad.number = num
            pad.position.angle = ((pad.position.angle or 0) + a) % 360 or None
            if num and num in p["pins"]:
                n = p["pins"][num]
                if n:
                    pad.net = Net(netidx[n], "/" + n)
            elif num:
                raise SystemExit(f"{p['ref']}: pad {num} has no pin mapping")
        # footprint zones are stored in absolute coords on a board
        for z in fp.zones:
            for poly in z.polygons:
                for c in poly.coordinates:
                    rx, ry = rot(c.X, c.Y, a)
                    c.X, c.Y = round(x + rx, 4), round(y + ry, 4)
        # sanity: every symbol pin has a pad
        padnums = {str(pp.number) for pp in fp.pads}
        for pin in p["pins"]:
            if pin not in padnums:
                raise SystemExit(f"{p['ref']}: pin {pin} has no pad")
        b.footprints.append(fp)
        rects[p["ref"]] = abs_rect(courtyard(fp), x, y, a)
    # overlap + board bounds check
    probs = []
    refs = list(rects)
    for i, r1 in enumerate(refs):
        A = rects[r1]
        if A[0] < X0 - 1.2 or A[1] < Y0 - 0.1 or A[2] > X0 + W + 1.2 or A[3] > Y0 + H + 1.2:
            if r1 != "U1" or A[1] >= Y0 - 0.1:  # U1 intentionally overhangs the top with its antenna
                probs.append(f"{r1} outside board {tuple(round(v, 2) for v in A)}")
        for r2 in refs[i + 1:]:
            B = rects[r2]
            if A[0] < B[2] and B[0] < A[2] and A[1] < B[3] and B[1] < A[3]:
                probs.append(f"courtyard overlap {r1}/{r2}")
    if check_only:
        return b, rects, probs
    # outline
    corners = [(X0, Y0), (X0 + W, Y0), (X0 + W, Y0 + H), (X0, Y0 + H)]
    for i in range(4):
        s, e = corners[i], corners[(i + 1) % 4]
        b.graphicItems.append(GrLine(start=Position(*s), end=Position(*e), layer="Edge.Cuts", width=0.1))
    # No separate antenna keepout any more: the antenna lies outside, the zone in the module footprint suffices
    # Boost loop U4 (SW -> VOUT) -> C5/C12 -> GND: no tracks below it on B.Cu, so that the GND fill
    # stays continuous as the return path directly under the loop (vias allowed for the GND connection)
    ko = Zone(netName="", layers=["B.Cu"], hatch=Hatch("edge", 0.5), name="Boost return path",
              keepoutSettings=KeepoutSettings("not_allowed", "allowed", "allowed", "allowed", "allowed"))
    ko.polygons = [ZonePolygon(coordinates=[Position(120.0, 126.0), Position(129.2, 126.0),
                                            Position(129.2, 134.7), Position(120.0, 134.7)])]
    ko.connectPads = None
    b.zones.append(ko)
    # GND pours on both layers (fill with 'B' in KiCad)
    for layer in ("F.Cu", "B.Cu"):
        z = Zone(net=netidx["GND"], netName="/GND", layers=[layer], hatch=Hatch("edge", 0.5), minThickness=0.2,
                 fillSettings=FillSettings(yes=False, thermalGap=0.3, thermalBridgeWidth=0.4))
        z.connectPads = None
        z.clearance = 0.25  # GND fill to other nets (JLCPCB: 0.1 mm; 0.3 splits the fill)
        z.polygons = [ZonePolygon(coordinates=[Position(X0, Y0), Position(X0 + W, Y0),
                                               Position(X0 + W, Y0 + H), Position(X0, Y0 + H)])]
        b.zones.append(z)
    # connector polarity: "+" behind pin 1 (away from the mating opening, towards the board centre)
    for fp in b.footprints:
        ref = [g.text for g in fp.graphicItems if type(g).__name__ == "FpText" and g.type == "reference"][0]
        if ref in ("J2", "J3"):
            fx, fy, fa = PLACE[ref]
            p1 = [pd.position for pd in fp.pads if str(pd.number) == "1"][0]
            mp = [pd.position for pd in fp.pads if str(pd.number) == "MP"]
            x1, y1 = rot(p1.X, p1.Y, fa)
            mx, my = rot(sum(q.X for q in mp) / len(mp), sum(q.Y for q in mp) / len(mp), fa)
            dx, dy = x1 - mx, y1 - my  # from the mounting tabs (opening) to the signal pins
            n = math.hypot(dx, dy)
            b.graphicItems.append(GrText(text="+", position=Position(fx + x1 + dx / n * 2.6, fy + y1 + dy / n * 2.6),
                                         layer="F.SilkS", effects=Effects(font=Font(height=1.2, width=1.2, thickness=0.2))))
    # version text on the back side (no room on top), mirrored
    b.graphicItems.append(GrText(text="Lichterkette-Matter v0.1", position=Position(X0 + W / 2, Y0 + H / 2),
                                 layer="B.SilkS",
                                 effects=Effects(font=Font(height=1.5, width=1.5, thickness=0.2),
                                                 justify=Justify(mirror=True))))
    b.setup.padToMaskClearance = 0
    pcb = os.path.join(out_dir, "lichterkette.kicad_pcb")
    b.to_file(pcb)
    # kiutils writes footprint zones on all copper layers as (layer "*.Cu"); KiCad 10 does not load that
    with open(pcb) as f:
        txt = f.read()
    with open(pcb, "w") as f:
        f.write(txt.replace('(layer "*.Cu")', '(layers "F.Cu" "B.Cu")'))
    # project-local footprint library
    lib_dir = os.path.join(out_dir, f"{LIB}.pretty")
    os.makedirs(lib_dir, exist_ok=True)
    for name, src in FP_SRC.items():
        if name in FP_MODS:
            load_fp(name).to_file(os.path.join(lib_dir, name + ".kicad_mod"))
        else:
            shutil.copy(os.path.join(LIBS, src, name + ".kicad_mod"), lib_dir)
    return b, rects, probs


if __name__ == "__main__":
    b, rects, probs = build(sys.argv[1], check_only=len(sys.argv) > 2)
    print("\n".join(probs) or "no placement problems")
