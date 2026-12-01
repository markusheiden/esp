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
# Board: one 18650 cell in an MPD BH-18650-PC holder on the bottom side (77.7 x 20.9 mm, pins 72.9 mm apart).
# The cell ends ~11 mm below the top edge, so there is no metal under the module's antenna end; at the bottom
# the holder ends above the through-hole shield tabs of the USB-C receptacle.
X0, Y0, W, H = 100.0, 100.0, 23.0, 97.5
XC = X0 + W / 2
# Antenna at the top: the module's antenna part overhangs the top edge (Espressif recommendation: no
# board and no battery under the antenna). Edge 3.1 mm above the module centre reference: topmost pads
# (y = -2.6) keep 0.5 mm edge clearance; only 0.2 mm of the antenna area (from y = -2.9) lies on the board.
U1_EDGE = 3.1
# parts mounted on the bottom side
BOTTOM = {"BT1"}
# holder pins: plus (pin 1) at the bottom end, minus (pin 2) 72.9 mm above it, just below the module
BT_PLUS = (XC, Y0 + 86.4)
BT_MINUS = (XC, Y0 + 86.4 - 72.9)
# boost cell (same arrangement as on the 34 x 50 mm board, moved as a block)
BX, BY = -8.6, 38.0

# ref: (x, y, rot)  — absolute mm, rot in degrees (KiCad CCW)
PLACE = {
    "U1": (XC, Y0 + U1_EDGE, 0),
    # left of the module: 3V3 decoupling and EN (pins 3 and 8 are on the left side)
    "C9": (102.9, 102.5, 90), "R11": (102.9, 106.0, 90), "C10": (102.9, 109.5, 90),
    # right of the module: pull-ups BOOT/GPIO8
    "R12": (120.2, 106.0, 90), "R13": (120.2, 109.5, 90),
    # battery minus pin (BT1 pin 2) at (XC, 113.5): left LDO + battery voltage divider, right the protection
    "U5": (104.0, 115.8, 0), "C7": (107.8, 115.8, 90), "C8": (104.0, 119.6, 0),
    "R14": (104.0, 122.6, 0), "R15": (104.0, 125.6, 0), "C11": (107.8, 124.1, 90),
    "Q1": (117.7, 116.5, 0), "U3": (117.4, 121.6, 0), "R7": (121.7, 121.6, 90),
    "R6": (116.0, 125.6, 0), "C3": (120.5, 125.6, 0),
    "SW2": (XC, 131.5, 0),  # RESET button exactly in the middle
    "TH1": (103.5, 140.0, 0),  # NTC above the cell, away from charger and boost
    # chain connector at the right edge, low-side FET left of it
    "J3": (117.9, 152.0, 90),
    "Q2": (108.5, 154.0, 0), "R18": (108.5, 150.3, 0), "R19": (108.5, 157.7, 0),
    # boost cell: TPS61023 left FB/EN/VIN, right VOUT/SW/GND. C4 below VIN/GND (input), L1 right at SW,
    # C5/C12 above VOUT (output), divider R8/R9 and EN pull-down R10 left at FB/EN
    "U4": (122.0 + BX, 129.5 + BY, 0), "C4": (122.0 + BX, 133.6 + BY, 0), "L1": (126.6 + BX, 131.1 + BY, 180),
    # C5/C12 rotated: VLED pad on the right, straight above the VOUT pin (one 0.6 mm VLED spine to J3)
    "C5": (121.9 + BX, 127.1 + BY, 180), "C12": (121.9 + BX, 125.0 + BY, 180),
    "R8": (118.6 + BX, 127.3 + BY, 0), "R9": (118.6 + BX, 129.0 + BY, 180), "R10": (118.6 + BX, 130.7 + BY, 180),
    # charger: MCP73833 DFN-10 (left VDD/STAT/VSS, right VBAT/THERM/PROG), C1 at VDD, C2 at VBAT, R3 at PROG
    "U2": (104.0, 178.0, 0), "C1": (102.7, 174.6, 0), "C2": (106.6, 174.6, 0), "R3": (107.9, 179.5, 0),
    # STAT diodes for the ESP below the charger, towards the LEDs
    "D4": (102.6, 182.5, 0), "D5": (102.6, 184.8, 0),
    # battery plus pin (BT1 pin 1) at (XC, 186.4): reverse-polarity FET left, USB ESD right
    "Q3": (106.5, 186.4, 0), "U6": (115.8, 186.4, 90),
    "R1": (119.6, 186.4, 90), "R2": (121.8, 186.4, 90),
    "R16": (119.6, 181.8, 90), "R17": (121.8, 181.8, 90),
    # bottom edge: USB-C centred (front flush with the edge), charge LEDs left, SW1 right (side-actuated)
    "J1": (XC, Y0 + H - 3.675, 0),
    "R4": (101.6, 190.4, 90), "R5": (104.0, 190.4, 90),
    "D2": (101.6, 195.7, 90), "D3": (104.0, 195.7, 90),
    "SW1": (120.0, Y0 + H - 1.75, 0),
    # battery holder on the bottom side, anchor = pin 1 (plus); rotated so that pin 2 (minus) points up
    "BT1": (BT_PLUS[0], BT_PLUS[1], 90),
}
# keep-outs on the top side for the holder's through-hole pins and locating holes (centre, radius)
BT_KEEPOUT = [(BT_PLUS, 1.85), (BT_MINUS, 1.85), ((XC, BT_PLUS[1] - 8.445), 2.0), ((XC, BT_PLUS[1] - 64.055), 2.0)]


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


def courtyard(fp, layer="F.CrtYd"):
    pts = []
    for g in fp.graphicItems:
        if getattr(g, "layer", "") == layer:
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
        if p["ref"] in BOTTOM:
            # mounted on the bottom side: move all layer-bound items to the back (the holder is symmetric about
            # its long axis, so no coordinate mirroring is needed)
            fp.layer = "B.Cu"
            for g in fp.graphicItems:
                if getattr(g, "layer", "").startswith("F."):
                    g.layer = "B." + g.layer[2:]
                    if type(g).__name__ == "FpText":
                        g.effects.justify = Justify(mirror=True)
            for pad in fp.pads:
                pad.layers = ["B." + l[2:] if l.startswith("F.") else l for l in pad.layers]
            b.footprints.append(fp)
            for i, ((kx, ky), kr) in enumerate(BT_KEEPOUT):
                rects[f"{p['ref']}.hole{i}"] = (kx - kr, ky - kr, kx + kr, ky + kr)
            continue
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
    ko.polygons = [ZonePolygon(coordinates=[Position(120.0 + BX, 126.0 + BY), Position(129.2 + BX, 126.0 + BY),
                                            Position(129.2 + BX, 134.7 + BY), Position(120.0 + BX, 134.7 + BY)])]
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
        if ref == "J3":
            fx, fy, fa = PLACE[ref]
            p1 = [pd.position for pd in fp.pads if str(pd.number) == "1"][0]
            mp = [pd.position for pd in fp.pads if str(pd.number) == "MP"]
            x1, y1 = rot(p1.X, p1.Y, fa)
            mx, my = rot(sum(q.X for q in mp) / len(mp), sum(q.Y for q in mp) / len(mp), fa)
            dx, dy = x1 - mx, y1 - my  # from the mounting tabs (opening) to the signal pins
            n = math.hypot(dx, dy)
            b.graphicItems.append(GrText(text="+", position=Position(fx + x1 + dx / n * 2.6, fy + y1 + dy / n * 2.6),
                                         layer="F.SilkS", effects=Effects(font=Font(height=1.2, width=1.2, thickness=0.2))))
    # battery holder polarity: the holder footprint carries its own "+" on the bottom silkscreen
    # no version/date/name text on the board (owner decision 2026-11-30)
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
