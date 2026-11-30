import os, sys, math, copy, uuid, shutil
sys.path.insert(0, os.path.dirname(__file__))
from design import P, FP_SRC
from kiutils.footprint import Footprint
from kiutils.board import Board
from kiutils.items.common import Net, Position
from kiutils.items.gritems import GrLine, GrText
from kiutils.items.zones import Zone, ZonePolygon, KeepoutSettings, FillSettings, Hatch
from kiutils.items.common import Effects, Font

# KiCad- und Espressif-Footprint-Libraries (Unterordner laut design.FP_SRC)
LIBS = os.environ.get("LICHTERKETTE_LIBS", os.path.join(os.path.dirname(__file__), "..", "libs"))
LIB = "Lichterkette"
X0, Y0, W, H = 100.0, 100.0, 66.0, 38.0

# ref: (x, y, rot)  — absolute mm, rot in degrees (KiCad CCW)
PLACE = {
    "U1": (108.5, 119.0, 90),
    # top row: buttons
    "SW2": (122.5, 104.2, 0), "SW1": (132.5, 104.2, 0),
    # USB + charger (top right)
    "J1": (162.35, 106.0, 90),
    "R1": (152.5, 103.0, 0), "R2": (152.5, 109.0, 0),
    "U2": (146.0, 110.5, 90),
    "C1": (152.5, 112.5, 0), "R3": (142.0, 115.0, 0), "C2": (146.0, 116.5, 0),
    "R4": (139.5, 103.0, 0), "D2": (143.5, 103.0, 180),
    "R5": (139.5, 105.5, 0), "D3": (143.5, 105.5, 180),
    "R16": (155.5, 115.5, 90), "R17": (157.5, 115.5, 90),
    # battery + protection (bottom middle)
    "J2": (134.0, 132.8, 0),  # MP-Pads 0,6 mm vom Rand
    "U3": (125.5, 130.5, 0), "Q1": (127.0, 125.0, 0),
    "R6": (121.0, 131.5, 90), "C3": (125.5, 134.5, 0), "R7": (121.0, 126.0, 90),
    "R14": (122.5, 113.0, 0), "R15": (122.5, 115.5, 0), "C11": (122.5, 118.0, 0),
    # boost + switch (right/bottom right)
    "J3": (160.8, 130.0, 90),  # MP-Pads 0,6 mm vom Rand
    "U4": (149.0, 126.5, 0), "L1": (143.0, 126.5, 0), "D1": (148.0, 132.8, 0),
    "C4": (143.0, 122.0, 0), "C5": (153.5, 135.0, 0),
    "R8": (152.9, 124.8, 90), "R9": (154.8, 124.8, 90), "R10": (146.5, 122.0, 0),
    "Q2": (154.5, 121.0, 0), "R18": (150.5, 121.0, 90), "R19": (158.5, 121.0, 90),
    # LDO + ESP support (near module)
    "U5": (130.5, 117.5, 0), "C7": (130.5, 121.0, 0), "C8": (134.5, 117.5, 90),
    "C9": (125.0, 121.0, 0), "R11": (120.5, 109.6, 90), "C10": (118.5, 109.6, 90),
    "R12": (127.5, 109.0, 90), "R13": (129.5, 109.0, 90),
}


def rot(x, y, a):
    r = math.radians(a)
    return x * math.cos(r) + y * math.sin(r), -x * math.sin(r) + y * math.cos(r)


def load_fp(name):
    return Footprint.from_file(os.path.join(LIBS, FP_SRC[name], name + ".kicad_mod"))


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
    # antenna keepout across full board height left of module pins
    ko = Zone(netName="", layers=["F.Cu", "B.Cu"], hatch=Hatch("edge", 0.5), name="Antenne",
              keepoutSettings=KeepoutSettings("not_allowed", "not_allowed", "not_allowed", "not_allowed", "allowed"))
    ko.polygons = [ZonePolygon(coordinates=[Position(X0 - 1, Y0 - 1), Position(X0 + 5.5, Y0 - 1),
                                            Position(X0 + 5.5, Y0 + H + 1), Position(X0 - 1, Y0 + H + 1)])]
    ko.connectPads = None
    b.zones.append(ko)
    # GND pours on both layers (fill with 'B' in KiCad)
    for layer in ("F.Cu", "B.Cu"):
        z = Zone(net=netidx["GND"], netName="/GND", layers=[layer], hatch=Hatch("edge", 0.5), minThickness=0.2,
                 fillSettings=FillSettings(yes=False, thermalGap=0.3, thermalBridgeWidth=0.4))
        z.connectPads = None
        z.clearance = 0.25
        z.polygons = [ZonePolygon(coordinates=[Position(X0, Y0), Position(X0 + W, Y0),
                                               Position(X0 + W, Y0 + H), Position(X0, Y0 + H)])]
        b.zones.append(z)
    # Text komplett innerhalb der Platine (Bestueckungsdruck-Abstand zum Rand)
    for txt, yy in (("Lichterkette-Matter v0.1", Y0 + H - 2.1),):
        b.graphicItems.append(GrText(text=txt, position=Position(X0 + 10.6, yy), layer="F.SilkS",
                                     effects=Effects(font=Font(height=1.0, width=1.0, thickness=0.15))))
    b.setup.padToMaskClearance = 0
    pcb = os.path.join(out_dir, "lichterkette.kicad_pcb")
    b.to_file(pcb)
    # kiutils schreibt Footprint-Zonen auf allen Kupferlagen als (layer "*.Cu"); KiCad 10 laedt das nicht
    with open(pcb) as f:
        txt = f.read()
    with open(pcb, "w") as f:
        f.write(txt.replace('(layer "*.Cu")', '(layers "F.Cu" "B.Cu")'))
    # project-local footprint library
    lib_dir = os.path.join(out_dir, f"{LIB}.pretty")
    os.makedirs(lib_dir, exist_ok=True)
    for name, src in FP_SRC.items():
        shutil.copy(os.path.join(LIBS, src, name + ".kicad_mod"), lib_dir)
    return b, rects, probs


if __name__ == "__main__":
    b, rects, probs = build(sys.argv[1], check_only=len(sys.argv) > 2)
    print("\n".join(probs) or "no placement problems")
