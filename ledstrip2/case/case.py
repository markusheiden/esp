#!/usr/bin/env python3
"""Minimal two-part case for the ledstrip v2 board (23 x 99.0 mm, 18650 holder, USB-C and J3 on the bottom).

Counterpart of ../../ledstrip/case/case.py (v1). Run:
    python3 case.py [outdir] [--check] [--glb board.glb]
Writes case_top.stl, case_bottom.stl (print orientation: outer face down) and, with --check, interference
checks and preview.png. --glb takes a `kicad-cli pcb export glb` of ledstrip2.kicad_pcb and tests its vertices.

Coordinates (mm): x = board x - 111.5 (board centred, buttons on -x), y = 199.0 - board y (y = 0 at the
USB-C edge, antenna end at y = 99.0), z = 0 at the board's bottom face, component side +z, battery side -z.
All positions are read from kicad/ledstrip2.kicad_pcb as of 2026-12-29, commit 173284e (board not reviewed yet: re-check
after any board change).

Parts
- TOP (component side): tray that holds the board. Two stepped bosses press on the board top at the holder
  holes; M2 x 8 screws go from inside the holder through holder floor, board and boss into M2 nuts sunk into
  the outside. Four flex tongues in the left wall press the side buttons SW5/SW4/SW3/SW1 (mode, -, +, on/off).
  Locating pads on both long walls hold the board within +-0.1 mm across, so the tongues never preload a
  button. Holes for D2/D3 and the RESET pinhole; notches for USB-C and J3 (both on the battery side).
- BOTTOM (battery side): deep cover over holder and cell, notched for USB-C and J3. Its lip (left out at the
  connector end) slides into the top half, supports the board edges and snaps into grooves.

Unverified inputs: holder recess depth and floor thickness (screw length and head), J3 height (5.5 mm per
JLC, no JST drawing read), PTS845 actuator height (body 3.3 mm, actuator centre assumed 1.65 mm), holder
width (21.0 mm per footprint), protected cell length/diameter.
"""
import sys
import numpy as np
from manifold3d import Manifold, CrossSection, JoinType

SEG = 48

# ---- board (from ledstrip2.kicad_pcb, case coordinates) ----
BOARD_W, BOARD_L, PCB_T = 23.0, 99.0, 1.6
BOARD_X0, BOARD_Y0 = 111.5, 199.0           # board coordinates of the case origin (x), USB edge (y)
ANT_OVERHANG = 5.25                         # ESP32-H2-MINI-1 beyond the top edge (F.Fab to y 104.25)
HOLES_Y = (21.045, 76.655)                  # BT1 mounting holes (board y 177.955 / 122.345), x = 0
HOLDER_W, HOLDER_H = 21.0, 21.31            # MPD BH-18650-PC: footprint F.Fab width, drawing height
HOLDER_Y = (10.15, 87.95)                   # B.Fab ends along y
CELL_Y = 49.05                              # cell centre along y (hole midpoint + 0.2, as v1)
J1_X, J1_Z = 5.8, -1.7                      # USB-C on the bottom side: centre x, centre height (body 0 .. -3.4)
J3_X, J3_Z, J3_H = -6.5, -2.75, 5.5         # JST S2B-PH-SM4-TB on the bottom side; height 5.5 assumed
BUTTONS_Y = (32.25, 44.25, 56.25, 68.25)    # SW5 mode, SW4 -, SW3 +, SW1 on/off (BOOT); actuators at x -11.64
BTN_TIP_X = -11.59                          # actuator tip (F.Fab), 0.09 mm beyond the board edge
BTN_FRONT_X = -10.76                        # switch body front (F.Fab); actuator 2.0 mm wide in between
LEDS = ((-3.7, 2.0), (3.7, 2.0))            # D2 red, D3 green (shine up)
SW2 = (0.0, 40.65)                          # RESET

# ---- case parameters ----
CLR = 0.35          # board to wall, each side (keeps 0.15 mm from lip to holder)
WALL = 1.8
TOP_SKIN = 2.0
CAV_TOP = 4.3       # free height above the board top: PTS845 3.3 mm + 1.0
CAV_BOT = 22.5      # free depth below the board bottom (holder 21.31, protected cell)
SPLIT = -3.0        # parting plane, below the board; the connector notches cross it
LIP_T, LIP_GAP = 1.0, 0.2
LIP_Y0 = 10.5       # no lip at the connector end (J1, J3 hang below the board there)
RIDGE_R = 0.4
LEAD_IN = 0.4
ANT_GAP = 0.6
R_OUT = 2.0
PAD_T, PAD_Y = 0.25, ((14.0, 18.0), (82.0, 86.0))  # locating pads: board edge to pad 0.1 mm
# side buttons: separate plungers (stem through the wall, flange in a pocket on the inside).
# Flex tongues in the wall were tried: in print orientation their underside is a 10 mm cantilever.
BTN_Z = PCB_T + 1.65            # assumed actuator centre (PTS845 body 3.3 mm)
STEM = (2.6, 2.2, 0.5)          # plunger stem y x z, corner radius
FLANGE = (4.6, 3.4, 0.6)        # flange y x z x thickness
NUB = (1.6, 1.2, 0.45)          # contact nub on the flange: y x z x length; only the nub crosses the board edge
PLAY, PLAY_Z = 0.2, 0.3         # per side: across, and vertically (the hole roofs are bridges)
POCKET_D = 1.05                 # pocket depth into the 1.8 mm wall (0.75 mm left)
STICK_OUT = 1.5                 # stem beyond the outer face at rest

# fasteners: M2 x 8 (button head ISO 7380 or countersunk ISO 10642) + M2 hex nut (DIN 934, 4.0 AF, 1.6)
SCREW_CLR = 2.4
NUT_AF, NUT_POCKET = 4.4, 4.0
BOSS_NECK_D, BOSS_NECK_H = 4.0, 2.0  # taller neck: U3 (1.56 mm) sits under the shoulder near the upper hole
BOSS_D = 7.0

IX0, IX1 = -BOARD_W / 2 - CLR, BOARD_W / 2 + CLR
IY0, IY1 = -0.2, BOARD_L + ANT_OVERHANG + ANT_GAP
Z_TOP_IN = PCB_T + CAV_TOP
Z_TOP_OUT = Z_TOP_IN + TOP_SKIN
Z_BOT_IN = -CAV_BOT
Z_BOT_OUT = Z_BOT_IN - TOP_SKIN
OX0, OX1, OY0, OY1 = IX0 - WALL, IX1 + WALL, IY0 - WALL, IY1 + WALL


def box(x0, x1, y0, y1, z0, z1):
    return Manifold.cube((x1 - x0, y1 - y0, z1 - z0)).translate((x0, y0, z0))


def rbox(x0, x1, y0, y1, z0, z1, r):
    """Box rounded about the z axis."""
    r = min(r, (x1 - x0) / 2 - 0.01, (y1 - y0) / 2 - 0.01)
    cs = CrossSection.square((x1 - x0 - 2 * r, y1 - y0 - 2 * r)).translate((x0 + r, y0 + r))
    if r > 0:
        cs = cs.offset(r, JoinType.Round, quality=SEG)
    return cs.extrude(z1 - z0).translate((0, 0, z0))


def cyl(x, y, z0, z1, d, d2=None):
    return Manifold.cylinder(z1 - z0, d / 2, (d2 or d) / 2, SEG).translate((x, y, z0))


def hexprism(x, y, z0, z1, af):
    return Manifold.cylinder(z1 - z0, af / np.sqrt(3), af / np.sqrt(3), 6).translate((x, y, z0))


def yslot(x0, x1, z0, z1, r, y0=OY0 - 1, y1=IY0 + 0.5):
    """Rounded opening through the USB-end wall (normal along y)."""
    w, h = x1 - x0, z1 - z0
    r = min(r, w / 2 - 0.01, h / 2 - 0.01)
    cs = CrossSection.square((w - 2 * r, h - 2 * r)).translate((x0 + r, z0 + r)).offset(r, JoinType.Round, quality=SEG)
    return cs.extrude(y1 - y0).rotate((90, 0, 0)).translate((0, y1, 0))


def ridge(y0, y1, z, side, r):
    """Half-round snap ridge along y on the lip's outer face (side = -1 or +1)."""
    x = (IX1 - LIP_GAP) if side > 0 else (IX0 + LIP_GAP)
    return Manifold.cylinder(y1 - y0, r, r, 24).rotate((-90, 0, 0)).translate((x, y0, z))


def connector_notches():
    """USB-C and PHR-2 openings in the USB-end wall; they cross the split, so both halves get them."""
    usb = yslot(J1_X - 6.4, J1_X + 6.4, J1_Z - 3.9, J1_Z + 3.9, 1.5)   # overmould up to 12.0 x 6.5
    jst = yslot(J3_X - 3.6, J3_X + 3.6, J3_Z - 3.1, J3_Z + 3.1, 0.8)   # PHR-2 6.0 x 4.5 + latch
    return usb + jst


def xprism(w, h, r, x0, x1, yc, zc):
    """Rounded rectangle w (y) x h (z) extruded along x from x0 to x1, centred at (yc, zc)."""
    r = min(r, w / 2 - 0.01, h / 2 - 0.01)
    cs = CrossSection.square((w - 2 * r, h - 2 * r), center=True).offset(r, JoinType.Round, quality=SEG)
    # (u, v, w) of the extrusion -> (y, z, x)
    return cs.extrude(x1 - x0).transform([[0, 0, 1, x0], [1, 0, 0, yc], [0, 1, 0, zc]])


def button_cut(yb):
    """Hole for the stem and pocket for the flange in the left wall."""
    sw, sh, sr = STEM
    fw, fh, ft = FLANGE
    c = xprism(sw + 2 * PLAY, sh + 2 * PLAY_Z, sr + PLAY, OX0 - 1, IX0 + 0.01, yb, BTN_Z)
    c += xprism(fw + 2 * PLAY, fh + 2 * PLAY_Z, 0.3, IX0 - POCKET_D, IX0 + 0.01, yb, BTN_Z)
    return c


def plunger(yb):
    """Plunger at rest (flange on the pocket floor), in case coordinates."""
    sw, sh, sr = STEM
    fw, fh, ft = FLANGE
    x_floor = IX0 - POCKET_D
    p = xprism(fw, fh, 0.3, x_floor, x_floor + ft, yb, BTN_Z)
    p += xprism(sw, sh, sr, OX0 - STICK_OUT, x_floor + 0.01, yb, BTN_Z)
    p += xprism(NUB[0], NUB[1], 0.3, x_floor + ft - 0.01, x_floor + ft + NUB[2], yb, BTN_Z)
    return p


def locating_pad(y0, y1, side):
    """Pad on a long wall at board-edge height, 45 deg lead-in towards the split."""
    xw = IX1 if side > 0 else IX0
    s = -1 if side > 0 else 1
    xa, xb = sorted((xw, xw + s * PAD_T))
    flat = box(min(xw, xw - s * 0.01), max(xw, xw - s * 0.01), y0, y1, 0.0, PCB_T + 0.3)
    full = box(xa, xb, y0, y1, PAD_T, PCB_T + 0.3)
    return (flat + full).hull()


def top_half():
    shell = rbox(OX0, OX1, OY0, OY1, SPLIT, Z_TOP_OUT, R_OUT)
    shell -= box(IX0, IX1, IY0, IY1, SPLIT - 1, Z_TOP_IN)
    for y in HOLES_Y:
        shell += cyl(0, y, PCB_T, PCB_T + BOSS_NECK_H, BOSS_NECK_D)
        shell += cyl(0, y, PCB_T + BOSS_NECK_H, Z_TOP_IN + 0.1, BOSS_D)
        shell -= cyl(0, y, PCB_T - 1, Z_TOP_OUT + 1, SCREW_CLR)
        shell -= hexprism(0, y, Z_TOP_OUT - NUT_POCKET, Z_TOP_OUT + 1, NUT_AF)
    for y0, y1 in PAD_Y:
        shell += locating_pad(y0, y1, -1) + locating_pad(y0, y1, +1)
    shell -= connector_notches()
    for yb in BUTTONS_Y:
        shell -= button_cut(yb)
    for x, y in LEDS:
        shell -= cyl(x, y, Z_TOP_IN - 1, Z_TOP_OUT + 1, 1.6)
    shell -= cyl(SW2[0], SW2[1], Z_TOP_IN - 1, Z_TOP_OUT + 1, 1.6)
    # snap grooves (mating with the bottom lip ridges)
    zr = SPLIT + 1.5
    for side in (-1, 1):
        x = IX1 if side > 0 else IX0
        for y in (30, 60):
            shell -= Manifold.cylinder(20, 0.45, 0.45, 24).rotate((-90, 0, 0)).translate((x, y, zr))
    # lead-in chamfer for the bottom lip
    w, h = IX1 - IX0, IY1 - IY0
    lead = CrossSection.square((w + 2 * LEAD_IN, h + 2 * LEAD_IN), center=True).extrude(
        LEAD_IN, scale_top=(w / (w + 2 * LEAD_IN), h / (h + 2 * LEAD_IN)))
    shell -= lead.translate(((IX0 + IX1) / 2, (IY0 + IY1) / 2, SPLIT - 0.001))
    return shell


def bottom_half():
    shell = rbox(OX0, OX1, OY0, OY1, Z_BOT_OUT, SPLIT, R_OUT)
    shell -= box(IX0, IX1, IY0, IY1, Z_BOT_IN, SPLIT + 1)
    lx0, lx1, ly0, ly1 = IX0 + LIP_GAP, IX1 - LIP_GAP, IY0 + LIP_GAP, IY1 - LIP_GAP
    lip = box(lx0, lx1, ly0, ly1, SPLIT - 0.5, -LIP_GAP) - box(lx0 + LIP_T, lx1 - LIP_T, ly0 + LIP_T, ly1 - LIP_T, SPLIT - 1, 0)
    # ledge that ties the lip to the wall: 45 deg chamfer underneath
    lz1 = SPLIT - 0.5
    lz0 = lz1 - (LIP_GAP + LIP_T)
    w, h = IX1 - IX0, IY1 - IY0
    wi, hi = lx1 - lx0 - 2 * LIP_T, ly1 - ly0 - 2 * LIP_T
    taper = CrossSection.square((w, h), center=True).extrude(lz1 - lz0, scale_top=(wi / w, hi / h))
    taper = taper.translate(((IX0 + IX1) / 2, (IY0 + IY1) / 2, lz0))
    taper += box(lx0 + LIP_T, lx1 - LIP_T, ly0 + LIP_T, ly1 - LIP_T, lz1 - 0.01, lz1 + 0.1)
    ledge = box(IX0 - 0.01, IX1 + 0.01, IY0 - 0.01, IY1 + 0.01, lz0, lz1 + 0.01) - taper
    # leave both out at the connector end
    keep = box(OX0 - 1, OX1 + 1, LIP_Y0, OY1 + 1, Z_BOT_OUT - 1, 1)
    shell += (lip + ledge) ^ keep
    zr = SPLIT + 1.5
    for side in (-1, 1):
        for y in (30.5, 60.5):
            shell += ridge(y, y + 19, zr, side, RIDGE_R)
    shell -= connector_notches()
    return shell


def to_trimesh(m):
    import trimesh
    mesh = m.to_mesh()
    return trimesh.Trimesh(np.asarray(mesh.vert_properties)[:, :3], np.asarray(mesh.tri_verts), process=True)


def envelope():
    """Keep-out volumes (case coordinates): board, holder, cell, parts without usable 3D models, plugs."""
    t = PCB_T
    e = box(-BOARD_W / 2, BOARD_W / 2, 0, BOARD_L, 0, t)
    e += box(-HOLDER_W / 2, HOLDER_W / 2, HOLDER_Y[0], HOLDER_Y[1], -HOLDER_H, 0)
    e += Manifold.cylinder(69.5, 9.3, 9.3, SEG).rotate((-90, 0, 0)).translate((0, CELL_Y - 69.5 / 2, -0.5 - 9.3))
    e += box(-6.65, 6.65, 87.55, BOARD_L + ANT_OVERHANG, t, t + 2.4)       # ESP32-H2-MINI-1 (no model loaded)
    for yb in BUTTONS_Y:                                                    # PTS845: body, actuator (3.3 mm)
        e += box(BTN_FRONT_X, -8.15, yb - 2.3, yb + 2.3, t, t + 3.3)
        e += box(BTN_TIP_X, BTN_FRONT_X + 0.01, yb - 1.0, yb + 1.0, t, t + 3.3)
    e += box(-1.1, 2.43, 65.92, 69.68, t, t + 1.0)                          # U4 VSON-10 (no model)
    e += box(-3.25, 3.25, 38.0, 43.3, t, t + 1.6)                           # SW2 TL3342
    e += box(1.28, 10.32, -0.55, 7.40, -3.4, 0)                             # J1 (bottom side)
    e += box(-11.14, -1.86, -0.04, 8.35, -J3_H, 0)                          # J3 incl. pads (bottom side)
    for x0, x1, y0, y1 in ((-3.75, -0.86, 16.25, 18.84),                   # Q3 (UDFN, no model)
                           (0.25, 2.45, 57.25, 59.45),                    # U12 DRV8837 WSON-8 (no model)
                           (-9.55, -5.19, 17.35, 20.94)):                   # U8 (TDFN, no model)
        e += box(x0, x1, y0, y1, t, t + 0.8)
    plug = box(J1_X - 6.0, J1_X + 6.0, -30, -1.55, J1_Z - 3.25, J1_Z + 3.25)    # USB-C overmould
    plug += box(J1_X - 4.2, J1_X + 4.2, -2.0, -0.3, J1_Z - 1.25, J1_Z + 1.25)    # USB-C plug shell
    plug += box(J3_X - 3.0, J3_X + 3.0, -30, -0.05, J3_Z - 2.25, J3_Z + 2.25)    # PHR-2 plug + cable
    return e, plug


def board_vertices(glb):
    import trimesh
    s = trimesh.load(glb)
    vs = []
    for name in s.graph.nodes_geometry:
        T, g = s.graph[name]
        m = s.geometry[g].copy()
        m.apply_transform(T)
        vs.append(m.vertices)
    v = np.vstack(vs)
    if np.abs(v).max() < 1:      # metres
        v = v * 1000
    return np.c_[v[:, 0] - BOARD_X0, BOARD_Y0 - v[:, 2], v[:, 1]]


def check(top, bot, glb=None):
    env, plugs = envelope()
    ok = True
    for name, part in (("top", top), ("bottom", bot)):
        v, w = (part ^ env).volume(), (part ^ plugs).volume()
        n = len(part.decompose())
        ok &= v < 1e-3 and w < 1e-3 and n == 1
        print(f"{name}: volume {part.volume() / 1000:.1f} cm3, {n} body, overlap with board/parts {v:.3f} mm3, with plugs {w:.3f} mm3")
    tb = (top ^ bot).volume()
    ok &= tb < 1e-3
    print("top/bottom overlap", round(tb, 3), "mm3")
    # assembly: board (with holder and connectors) drops into the top half; bottom half closes from below
    worst_in = max((top ^ env.translate((0, 0, dz))).volume() for dz in np.arange(-26, 0.01, 0.25))
    worst_close = max((bot.translate((0, 0, -dz)) ^ env).volume() for dz in np.arange(0, 26.01, 0.25))
    ok &= worst_in < 1e-3 and worst_close < 1e-3
    print(f"drop-in sweep max overlap {worst_in:.3f} mm3, closing sweep max overlap {worst_close:.3f} mm3")
    # plungers: fit in their holes, clear of the switches at rest, still sticking out when pressed
    pl = plungers()
    v1, v2 = (pl ^ top).volume(), (pl ^ env).volume()
    pad_play = (IX1 - IX0 - 2 * PAD_T - BOARD_W) / 2
    tip = IX0 - POCKET_D + FLANGE[2] + NUB[2]
    gap = BTN_TIP_X - tip
    worst_press = gap + pad_play + 0.2 + 0.1          # + travel + tolerance
    print(f"plungers: overlap with top half {v1:.3f} mm3, with switches {v2:.3f} mm3; gap at rest "
          f"{gap - pad_play:.2f} .. {gap + pad_play:.2f} mm, stick out {STICK_OUT:.1f} mm vs. worst press {worst_press:.2f} mm")
    ok &= v1 < 1e-3 and v2 < 1e-3 and gap - pad_play > 0.1 and STICK_OUT > worst_press
    # pressed: actuator fully in (+ tolerance), board shifted either way, plunger anywhere in its vertical play;
    # only the actuator may be touched, never the board edge or the switch body
    hard = box(-BOARD_W / 2, BOARD_W / 2, 0, BOARD_L, 0, PCB_T)
    for yb in BUTTONS_Y:
        hard += box(BTN_FRONT_X, -8.15, yb - 2.3, yb + 2.3, PCB_T, PCB_T + 3.3)
    worst = 0.0
    for sx in (-pad_play, pad_play):
        push = gap + sx + 0.3
        for dz in (-PLAY_Z, 0, PLAY_Z):
            worst = max(worst, (pl.translate((push, 0, dz)) ^ hard.translate((sx, 0, 0))).volume())
    ok &= worst < 1e-3
    print(f"plungers pressed: overlap with board edge / switch body {worst:.3f} mm3")
    if glb:
        p = board_vertices(glb)
        for name, part in (("top", top), ("bottom", bot)):
            inside = int(to_trimesh(part).contains(p).sum())
            ok &= inside == 0
            print(f"{name}: KiCad model vertices inside the case: {inside} of {len(p)}")
    else:
        print("KiCad model check skipped (no --glb)")
    print("CHECK", "PASSED" if ok else "FAILED")
    return ok


def plungers():
    p = Manifold()
    for yb in BUTTONS_Y:
        p += plunger(yb)
    return p


def plungers_print():
    """The four plungers flange down, in a row."""
    out = Manifold()
    for i, yb in enumerate(BUTTONS_Y):
        p = plunger(yb).translate((0, -yb, -BTN_Z))          # axis along x through the origin
        p = p.rotate((0, 90, 0))                              # axis along z, flange end down
        p = p.translate((0, 0, -p.bounding_box()[2]))
        out += p.translate((i * 7.0, 0, 0))
    return out


def overhangs(m, flip):
    t = to_trimesh(m.rotate((180, 0, 0)) if flip else m)
    t.apply_translation((0, 0, -t.bounds[0][2]))
    down = (t.face_normals[:, 2] < -np.cos(np.radians(44))) & (t.triangles_center[:, 2] > 0.05)
    return t.area_faces[down].sum()


def preview(top, bot, path, px=0.12):
    """Orthographic ray-cast views (needs trimesh + rtree + matplotlib)."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    def render(m, d, up):
        t = to_trimesh(m)
        d = np.asarray(d, float); d /= np.linalg.norm(d)
        up = np.asarray(up, float); right = np.cross(d, up); right /= np.linalg.norm(right); up = np.cross(right, d)
        c = t.bounds.mean(0)
        pts = t.vertices - c
        u, v = pts @ right, pts @ up
        us = np.arange(u.min() - 1, u.max() + 1, px); vs = np.arange(v.min() - 1, v.max() + 1, px)
        U, V = np.meshgrid(us, vs[::-1])
        origins = c + U.reshape(-1, 1) * right + V.reshape(-1, 1) * up - d * 200
        dirs = np.tile(d, (len(origins), 1))
        loc, ray, tri = t.ray.intersects_location(origins, dirs, multiple_hits=False)
        img = np.ones(len(origins))
        light = -d + 0.5 * up - 0.3 * right; light /= np.linalg.norm(light)
        depth = (loc - origins[ray]) @ d
        depth = (depth - depth.min()) / max(np.ptp(depth), 1e-6)
        img[ray] = (0.35 + 0.65 * np.clip(t.face_normals[tri] @ light, 0, 1)) * (1 - 0.75 * depth)
        return img.reshape(U.shape)

    views = [(top, (0, 0, -1), (0, 1, 0), "top half: outer face"),
             (top, (0, 0, 1), (0, 1, 0), "top half: inside"),
             (bot, (0, 0, -1), (0, 1, 0), "bottom half: inside"),
             (top + bot, (0, 1, 0), (0, 0, 1), "closed, USB end (J3 left, USB-C right)"),
             (top + bot, (1, 0, 0), (0, 0, 1), "closed, button side")]
    fig, axs = plt.subplots(1, 5, figsize=(18, 9), gridspec_kw={"width_ratios": [1, 1, 1, 1.3, 3.6]})
    for ax, (m, d, up, title) in zip(axs, views):
        ax.imshow(render(m, d, up), cmap="gray", vmin=0, vmax=1, interpolation="lanczos")
        ax.set_title(title, fontsize=9); ax.set_axis_off()
    plt.tight_layout()
    plt.savefig(path, dpi=110)


def main():
    args = sys.argv[1:]
    glb = args[args.index("--glb") + 1] if "--glb" in args else None
    outdir = next((a for i, a in enumerate(args) if not a.startswith("--") and (i == 0 or args[i - 1] != "--glb")), ".")
    top, bot = top_half(), bottom_half()
    assert top.status().name == "NoError" and bot.status().name == "NoError"
    print(f"outside {OX1 - OX0:.1f} x {OY1 - OY0:.1f} x {Z_TOP_OUT - Z_BOT_OUT:.1f} mm "
          f"(top half {Z_TOP_OUT - SPLIT:.1f}, bottom half {SPLIT - Z_BOT_OUT:.1f} + lip)")
    if "--check" in args:
        ok = check(top, bot, glb)
        print(f"overhangs steeper than 45 deg in print orientation: top {overhangs(top, True):.1f} mm2, "
              f"bottom {overhangs(bot, False):.1f} mm2")
        preview(top, bot, f"{outdir}/preview.png")
        if not ok:
            sys.exit(1)
    to_trimesh(top.rotate((180, 0, 0))).export(f"{outdir}/case_top.stl")
    to_trimesh(bot).export(f"{outdir}/case_bottom.stl")
    to_trimesh(plungers_print()).export(f"{outdir}/case_buttons.stl")


if __name__ == "__main__":
    main()
