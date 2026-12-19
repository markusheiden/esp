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

# Footprint sources (design.FP_SRC): the KiCad standard library, the version 1 project library, own footprints
KICAD_FP = os.environ.get("KICAD_FOOTPRINTS", "/Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints")
V1_FP = os.path.join(os.path.dirname(__file__), "..", "..", "..", "ledstrip", "kicad", "Ledstrip.pretty")
OWN_FP = os.path.join(os.path.dirname(__file__), "own.pretty")
LIB = "Ledstrip2"
PROJ = "ledstrip2"
# Board: one 18650 cell in an MPD BH-18650-PC holder on the bottom side (77.7 x 20.9 mm, pins 72.9 mm apart),
# placed as in version 1 (the cell ends ~11 mm below the top edge, no metal under the antenna). Same length as
# version 1: only the USB-C receptacle, its ESD protection and the charge LEDs sit beyond the plus pin; the
# charger is on the top side "behind" the holder, between the pins.
X0, Y0, W, H = 100.0, 100.0, 23.0, 97.5
XC = X0 + W / 2
YM = Y0 + H / 2             # middle of the long sides: buttons and strip connector are symmetric to it
U1_EDGE = 3.1
BOTTOM = {"BT1", "TH1", "TH2"}
BT_PLUS = (XC, Y0 + 86.4)
BT_MINUS = (XC, Y0 + 86.4 - 72.9)
# The holder's two unplated 3.2 mm mounting holes (MPD drawing rev. G: optional, for 2-56 screws or eyelets), as
# distances from the plus pin along the cell axis (version 1 footprint). LS_HOLES = none | minus | plus | both
# chooses which ones the board gets (default both; fall back to minus, then none, if the board does not route). "minus" is the hole near the cell's minus end, where nothing has to
# move; the one near the plus pin needs the place of the fuse and the reverse-polarity FET, which then go to
# HOLES_PLUS_ZONE. With both holes and the detector chip a 97.5 mm board did not route completely (2026-12-17).
HOLDER_HOLES = {"plus": 8.445, "minus": 64.055}
HOLES = {"none": (), "minus": ("minus",), "plus": ("plus",), "both": ("plus", "minus")}[os.environ.get("LS_HOLES", "both")]
HOLE_KEEPOUT = 1.6 + 0.25     # hole radius + hole clearance of the board rules
# Thermistors on the bottom side under the holder (owner 2026-12-19: the holder's floor is open at the left and at
# the right, so a part on the board can face the cell there). TH_SIDE is the distance from the cell axis to the
# middle of the opening (7 mm: confirmed by the owner on 2026-12-19); TH1_Y/TH2_Y, the positions along the board,
# are not confirmed and the MPD drawing does not show the openings: check on a holder that it sits flat. A cell of 18.6 mm diameter is 3.2 mm above the holder's floor line 7 mm beside its axis, the
# thermistor is 0.8 mm high (Murata NCU18): solder it before the holder.
TH_SIDE = 7.0
TH1_Y, TH2_Y = Y0 + 70.0, Y0 + 76.0

# ---------------------------------------------------------------- placement
# Fixed parts: ref: (x, y, rot), absolute mm, rot in degrees (KiCad CCW). Everything else is packed into ZONES.
U4X, U4Y = 112.2, 131.2     # LED converter
U2X, U2Y = 112.8, 170.5     # charger, rotated 90
BTN_X = X0 + 1.75           # side-actuated buttons on the left edge, actuator 0.35 mm beyond the edge
YB = Y0 + H                 # bottom edge
J1X = 117.3                 # USB-C socket, 5.8 mm right of the centre line
FIXED = {
    "U1": (XC, Y0 + U1_EDGE, 0),
    "C9": (102.9, 102.5, 90), "R11": (102.9, 105.6, 90), "C10": (102.9, 108.7, 90),
    "R12": (120.2, 102.5, 90), "R13": (120.2, 105.6, 90), "R16": (120.2, 108.7, 90),
    # 3.3 V buck: input capacitor left, inductor and output capacitor right
    "U5": (104.4, 115.0, 0), "C7": (101.6, 115.0, 90), "L3": (107.6, 113.9, 0), "C8": (107.6, 116.0, 180),
    "R27": (104.4, 117.3, 0),
    # LED converter: inductor right (L1 pin up), input capacitor above, output capacitors below, feedback left
    "U4": (U4X, U4Y, 0), "L2": (U4X + 3.5, U4Y, 270), "C4": (U4X + 0.9, U4Y - 3.1, 0),
    "C5": (U4X + 0.9, U4Y + 3.1, 0), "C12": (U4X + 0.9, U4Y + 5.3, 0),
    "R10": (U4X - 3.5, U4Y - 2.4, 0), "R9": (U4X - 3.5, U4Y - 0.8, 0), "R8": (U4X - 3.5, U4Y + 0.8, 0),
    "C23": (U4X - 3.5, U4Y + 2.4, 0), "R22": (U4X - 6.7, U4Y - 0.8, 0), "R23": (U4X - 6.7, U4Y + 0.8, 0),
    # the four buttons on the left edge, symmetric to the middle
    "SW1": (BTN_X, YM - 18, 270), "SW3": (BTN_X, YM - 6, 270),
    "SW4": (BTN_X, YM + 6, 270), "SW5": (BTN_X, YM + 18, 270),
    # reset button centred between the long edges
    # (0.4 mm lower than before: the placement variant of 2026-12-19 that routed completely)
    "SW2": (XC, YM + 9.8, 0),
    # charger
    # (L1 1.5 mm higher than on the board of 2026-12-18: its courtyard then leaves the rows beside the charger's
    # left pins free. There, in pin order: C16 boot capacitor beside BTST and under the inductor's switch pad,
    # C17 beside REGN, then the two PMID capacitors C2/C15 upright below, PMID pads up: 1.6 mm from the pin
    # instead of 4.8 and 9.6 mm; TI's layout rule puts the PMID capacitor first)
    "U2": (U2X, U2Y, 90), "L1": (U2X - 6.3, U2Y - 4.0, 90),
    "C16": (U2X - 4.2, U2Y - 0.75, 180), "C17": (U2X - 4.5, U2Y + 0.83, 180),
    "C2": (U2X - 3.75, U2Y + 3.36, 270), "C15": (U2X - 5.85, U2Y + 3.36, 270),
    # VBUS capacitor directly below the VBUS pin (pin 1), the via to the bottom-layer VBUS track below its pad
    "C1": (U2X - 0.475, U2Y + 3.7, 0),
    "C18": (U2X - 1.0, U2Y - 4.1, 180), "C19": (U2X - 1.0, U2Y - 6.2, 180), "C20": (U2X + 3.2, U2Y - 4.1, 0),
    "R4": (U2X + 4.7, U2Y + 0.1, 0), "R20": (U2X + 4.7, U2Y - 1.5, 0),
    # bottom edge (owner request 2026-12-18): strip connector left, USB-C socket right. Side by side they need
    # 19.8 of the 23 mm, so the socket cannot stay centred. 2.4 mm between the courtyards for the two plugs.
    "J1": (J1X, YB - 3.675, 0), "J3": (105.0, YB - 5.1, 0),
    # USB ESD protection above the socket's data pins
    "U6": (120.6, YB - 11.55, 90),
    # ESD protection of the CC lines right of the plus pin (place of the former detector chip);
    # the gauge's regulator capacitor directly above its pin 11
    "U7": (116.4, BT_PLUS[1] - 1.2, 0), "C22": (103.3, BT_PLUS[1] - 9.7, 180),
    # charge LEDs on the button edge, centred between the "+" and "-" buttons (red = charging, green = finished),
    # their resistors beside them
    "D2": (101.95, YM - 1.0, 0), "D3": (101.95, YM + 1.0, 0), "R21": (106.1, YM - 1.0, 180), "R29": (106.1, YM + 1.0, 180),
    # pads for the two wires of the stick-on NFC coil, at the right edge
    "TP8": (117.6, YM + 3.2, 0), "TP9": (120.9, YM + 3.2, 0),
    "BT1": (BT_PLUS[0], BT_PLUS[1], 90),
    # bottom side, in the holder's floor openings: charger thermistor right, gauge thermistor left
    "TH1": (XC + TH_SIDE, TH1_Y, 90), "TH2": (XC - TH_SIDE, TH2_Y, 90),
}
# placement variants for routing trials: LS_VAR="U7:0.4,0;R21:0.5,0" shifts fixed parts by dx,dy
for _v in filter(None, os.environ.get("LS_VAR", "").split(";")):
    _r, _d = _v.split(":")
    _dx, _dy = map(float, _d.split(","))
    FIXED[_r] = (FIXED[_r][0] + _dx, FIXED[_r][1] + _dy, FIXED[_r][2])
HOLES_PLUS_ZONE = (107.8, 179.9, 116.2, 184.5)   # fuse and FET with the hole near the plus pin in place
BTN_STRIP = 103.7  # x < this is reserved for the buttons between the first and the last button
# zones: (x0, y0, x1, y1), parts in packing order with rotation[, gap between courtyards]. First fit, row by
# row, on a 0.1 mm grid. The gap leaves routing channels: the autorouter needs them around fine-pitch parts.
ZONES = [
    ((100.4, 112.3, 109.4, 122.2), [("R17", 0), ("TP6", 0), ("TP1", 0), ("TP5", 0), ("C13", 0)]),
    ((113.6, 112.3, 122.6, 122.2), [("Q1", 0), ("Q2", 0), ("U3", 0), ("R6", 0), ("C3", 0), ("R7", 0)]),
    ((100.4, 122.4, 122.6, 127.2), [("U9", 0), ("C24", 0), ("R14", 0), ("R15", 0), ("C11", 0), ("TP7", 0), ("C14", 0)]),
    ((BTN_STRIP, 137.8, 122.6, YM + 5.4), [("Q4", 0), ("Q5", 0), ("R25", 0), ("R26", 0), ("Q8", 0), ("Q9", 0),
                                         ("Q6", 0), ("Q7", 0), ("R18", 0), ("R19", 0), ("RS2", 0), ("U10", 0), ("C25", 0), ("Q11", 0),
                                         ("R24", 0), ("C26", 0), ("TP4", 0)], 0.5),
    # beside the reset button
    ((BTN_STRIP, YM + 1.6, 116.0, YM + 12.4), [("R28", 0)], 0.4),
    # NFC tag below its coil pads (pins 1 and 8 face them), right of the reset button
    ((116.4, YM + 5.0, 122.6, YM + 13.4), [("U11", 0), ("R30", 90), ("C28", 90), ("C27", 90)], 0.4),
    # around the charger
    ((100.4, 170.0, 122.6, 177.8), [("R5", 90), ("TP3", 0)], 0.4),
    # fuel gauge with its sense resistor left of the plus pin, sensors right of it
    # (U8 kept 1.6 mm off the board edge: its left pin row has to escape towards the edge)
    ((102.0, 177.6, 109.4, 188.4), [("U8", 0), ("RS1", 0), ("C21", 0)], 0.6),
    # where the holder's mounting hole was: reverse-polarity FET, fuse (next to the plus pin)
    # (Q3 turned so that its drain pins face the fuse and the source pins the supply via above it)
    # (with the hole near the plus pin kept: both side by side between that hole and the pin, fuse lying)
    (HOLES_PLUS_ZONE, [("Q3", 180), ("F1", 180)], 0.3) if "plus" in HOLES else
    ((107.8, 176.3, 113.3, 184.5), [("Q3", 180), ("F1", 90)], 0.3),
    # right of the VBUS track that runs down on B.Cu at x = 113.9
    ((115.0, 174.0, 122.6, 182.2), [("R1", 90), ("R2", 90), ("R3", 90), ("R31", 90)], 0.5),
    ((106.9, 184.5, 109.6, 187.2), [("TP2", 0)], 0.0),
]
PACK_GAP = 0.25   # between courtyards of packed parts (room for tracks and reference texts)
# through-hole parts of the holder that take room on the top side: its two pins and the mounting holes kept
BT_KEEPOUT = [(BT_PLUS, 1.85), (BT_MINUS, 1.85)] + [((BT_PLUS[0], BT_PLUS[1] - HOLDER_HOLES[h]), HOLE_KEEPOUT)
                                                    for h in HOLES]


def _pack():
    """returns PLACE = FIXED + packed parts"""
    fpn = {p["ref"]: p["fp"] for p in P}
    place = dict(FIXED)
    occ = []
    for ref, (x, y, a) in FIXED.items():
        if ref in BOTTOM:
            continue
        occ.append(abs_rect(courtyard(load_fp(fpn[ref])), x, y, a))
    for (kx, ky), kr in BT_KEEPOUT:
        occ.append((kx - kr, ky - kr, kx + kr, ky + kr))
    for zone in ZONES:
        (zx0, zy0, zx1, zy1), parts = zone[0], zone[1]
        gap = zone[2] if len(zone) > 2 else PACK_GAP
        for ref, a in parts:
            c = courtyard(load_fp(fpn[ref]))
            r0 = abs_rect(c, 0, 0, a)
            done = False
            y = zy0 - r0[1]
            while y + r0[3] <= zy1 + 1e-6 and not done:
                x = zx0 - r0[0]
                while x + r0[2] <= zx1 + 1e-6:
                    A = (x + r0[0] - gap, y + r0[1] - gap, x + r0[2] + gap, y + r0[3] + gap)
                    if not any(A[0] < B[2] and B[0] < A[2] and A[1] < B[3] and B[1] < A[3] for B in occ):
                        place[ref] = (round(x, 2), round(y, 2), a)
                        occ.append((x + r0[0], y + r0[1], x + r0[2], y + r0[3]))
                        done = True
                        break
                    x += 0.1
                y += 0.1
            if not done:
                raise SystemExit(f"no room for {ref} in zone {(zx0, zy0, zx1, zy1)}")
    return place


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


def _mod_tsot8(fp):
    # TSOT-23-8 (INA190 DDF): pads 0.5 mm wide on the 0.65 mm pitch are 0.15 mm apart -> local clearance
    fp.clearance = 0.15


def _mod_holder(fp):
    # BH-18650-PC: keep only the mounting holes named in HOLES (see there). Without them the holder is held by its
    # two solder pins only.
    keep = [HOLDER_HOLES[h] for h in HOLES]
    fp.pads = [p for p in fp.pads if p.type != "np_thru_hole" or any(abs(p.position.X - k) < 0.01 for k in keep)]
    # "+" mark beside the board end instead of on the axis: the USB-C socket's shield pin comes out there
    for g in fp.graphicItems:
        if type(g).__name__ == "FpText" and g.text == "+" and g.layer == "F.SilkS":
            g.position.Y = HOLDER_PLUS_Y


HOLDER_PLUS_Y = -1.7


def _mod_tssop8(fp):
    # TSSOP-8 (NT3H2111): the library footprint asks for 0.2 mm; its pads are 0.2 mm apart, tracks leave at 0.15 mm
    fp.clearance = 0.15


# Adjustments to library footprints; apply to the board and the project library alike
FP_MODS = {
    "BatteryHolder_MPD_BH-18650-PC": _mod_holder,
    "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal": _mod_usb_c,
    "TSOT-23-8": _mod_tsot8,
    "TSSOP-8_3x3mm_P0.65mm": _mod_tssop8,
}


def fp_path(name):
    src = FP_SRC[name]
    d = V1_FP if src == "v1" else OWN_FP if src == "own" else os.path.join(KICAD_FP, src[len("kicad/"):] + ".pretty")
    return os.path.join(d, name + ".kicad_mod")


def load_fp(name):
    fp = Footprint.from_file(fp_path(name))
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
    for g in fp.graphicItems:  # circular courtyards (test points)
        if getattr(g, "layer", "") == layer and type(g).__name__ == "FpCircle":
            r = math.hypot(g.end.X - g.center.X, g.end.Y - g.center.Y)
            pts += [(g.center.X - r, g.center.Y - r), (g.center.X + r, g.center.Y + r)]
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    return min(xs), min(ys), max(xs), max(ys)


def abs_rect(r, x, y, a):
    cs = [rot(cx, cy, a) for cx in (r[0], r[2]) for cy in (r[1], r[3])]
    return (x + min(c[0] for c in cs), y + min(c[1] for c in cs), x + max(c[0] for c in cs), y + max(c[1] for c in cs))


PLACE = None


def build(out_dir, check_only=False):
    global PLACE
    PLACE = _pack()
    nets = sorted({n for p in P for n in p["pins"].values() if n})
    netidx = {n: i + 1 for i, n in enumerate(nets)}
    b = Board.create_new()
    # 4 copper layers (kiutils numbering: 0 F.Cu, 1 In1.Cu, 2 In2.Cu, 31 B.Cu)
    from kiutils.items.brditems import LayerToken
    i_b = [i for i, l in enumerate(b.layers) if l.name == "B.Cu"][0]
    b.layers[i_b:i_b] = [LayerToken(ordinal=1, name="In1.Cu", type="power"), LayerToken(ordinal=2, name="In2.Cu", type="signal")]
    b.nets = [Net(0, "")] + [Net(netidx[n], "/" + n) for n in nets]
    rects, rects_b = {}, {}
    for p in P:
        x, y, a = PLACE[p["ref"]]
        fp = load_fp(p["fp"])
        fp.libId = f"{LIB}:{p['fp']}"
        fp.position = Position(X=x, Y=y, angle=a if a else None)
        fp.layer = "F.Cu"
        fp.tstamp = None
        fp.path = "/" + str(uuid.uuid5(uuid.NAMESPACE_URL, "ledstrip2-sym-" + p["ref"]))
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
            if p["ref"] == "BT1":
                for i, ((kx, ky), kr) in enumerate(BT_KEEPOUT):
                    rects[f"{p['ref']}.hole{i}"] = (kx - kr, ky - kr, kx + kr, ky + kr)
            else:
                # other bottom-side parts: must clear the holder's pins and holes, and each other
                # (they sit inside the holder's courtyard on purpose: no courtyard of their own on the board)
                fp.graphicItems = [g for g in fp.graphicItems if getattr(g, "layer", "") != "B.CrtYd"]
                rects_b[p["ref"]] = abs_rect(courtyard(load_fp(p["fp"])), x, y, a)
            continue
        b.footprints.append(fp)
        rects[p["ref"]] = abs_rect(courtyard(fp), x, y, a)
    # overlap + board bounds check
    probs = []
    refs_b = list(rects_b)
    for i, r1 in enumerate(refs_b):
        A = rects_b[r1]
        for (kx, ky), kr in BT_KEEPOUT:
            if A[0] < kx + kr and kx - kr < A[2] and A[1] < ky + kr and ky - kr < A[3]:
                probs.append(f"{r1} (bottom) on a holder pin or hole")
        if any(A[0] < B[2] and B[0] < A[2] and A[1] < B[3] and B[1] < A[3] for B in (rects_b[r] for r in refs_b[i + 1:])):
            probs.append(f"courtyard overlap on the bottom side at {r1}")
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
    # The antenna lies outside the board; the keep-out zone in the module footprint suffices.
    # Copper zones: GND on top, inner layer 1 (solid plane) and bottom; inner layer 2 is the VSYS power plane
    # (charger SYS output: feeds the LED converter and the 3.3 V buck).
    outline = [Position(X0, Y0), Position(X0 + W, Y0), Position(X0 + W, Y0 + H), Position(X0, Y0 + H)]
    for layer, net in (("F.Cu", "GND"), ("In1.Cu", "GND"), ("In2.Cu", "VSYS"), ("B.Cu", "GND")):
        z = Zone(net=netidx[net], netName="/" + net, layers=[layer], hatch=Hatch("edge", 0.5), minThickness=0.2,
                 fillSettings=FillSettings(yes=False, thermalGap=0.3, thermalBridgeWidth=0.4))
        z.connectPads = None
        z.clearance = 0.25
        z.polygons = [ZonePolygon(coordinates=list(outline))]
        b.zones.append(z)
    # strip connector: "A" behind pin 1 (OUT_A); a normal strip may be plugged in either way round
    for fp in b.footprints:
        ref = [g.text for g in fp.graphicItems if type(g).__name__ == "FpText" and g.type == "reference"][0]
        if ref == "J3":
            fx, fy, fa = PLACE[ref]
            p1 = [pd.position for pd in fp.pads if str(pd.number) == "1"][0]
            mp = [pd.position for pd in fp.pads if str(pd.number) == "MP"]
            x1, y1 = rot(p1.X, p1.Y, fa)
            mx, my = rot(sum(q.X for q in mp) / len(mp), sum(q.Y for q in mp) / len(mp), fa)
            dx, dy = x1 - mx, y1 - my
            n = math.hypot(dx, dy)
            b.graphicItems.append(GrText(text="A", position=Position(fx + x1 + dx / n * 2.6 - 1.05, fy + y1 + dy / n * 2.6 + 0.3),
                                         layer="F.SilkS", effects=Effects(font=Font(height=1.0, width=1.0, thickness=0.15))))
    b.setup.padToMaskClearance = 0
    pcb = os.path.join(out_dir, PROJ + ".kicad_pcb")
    b.to_file(pcb)
    # kiutils writes footprint zones on all copper layers as (layer "*.Cu"); KiCad 10 does not load that
    with open(pcb) as f:
        txt = f.read()
    with open(pcb, "w") as f:
        f.write(txt.replace('(layer "*.Cu")', '(layers "F.Cu" "In1.Cu" "In2.Cu" "B.Cu")'))
    # project-local footprint library
    lib_dir = os.path.join(out_dir, f"{LIB}.pretty")
    os.makedirs(lib_dir, exist_ok=True)
    for name, src in FP_SRC.items():
        if FP_MODS.get(name) is _mod_holder:
            # library copy as text without the hole pads (written by kiutils, KiCad reports it as different
            # from the footprint on the board)
            with open(fp_path(name)) as f:
                txt = f.read()
            pos = 0
            while True:
                i = txt.find('np_thru_hole', pos)
                if i < 0:
                    break
                i = txt.rfind('(pad', 0, i)
                depth, j = 0, i
                while True:
                    depth += {'(': 1, ')': -1}.get(txt[j], 0)
                    j += 1
                    if depth == 0:
                        break
                if any(f"(at {HOLDER_HOLES[h]} 0)" in txt[i:j] for h in HOLES):
                    pos = j     # this hole stays
                    continue
                txt = txt[:i].rstrip(' \t') + txt[j:].lstrip('\n')
            old = '(fp_text user "+"\n\t\t(at -4.5 0.05 0)\n\t\t(layer "F.SilkS")'
            assert txt.count(old) == 1
            txt = txt.replace(old, old.replace("0.05", str(HOLDER_PLUS_Y)))
            with open(os.path.join(lib_dir, name + ".kicad_mod"), "w") as f:
                f.write(txt)
        elif name in FP_MODS:
            load_fp(name).to_file(os.path.join(lib_dir, name + ".kicad_mod"))
        else:
            shutil.copy(fp_path(name), lib_dir)
    return b, rects, probs


if __name__ == "__main__":
    b, rects, probs = build(sys.argv[1], check_only=len(sys.argv) > 2)
    print("\n".join(probs) or "no placement problems")
