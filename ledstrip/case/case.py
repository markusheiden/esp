#!/usr/bin/env python3
"""Minimal two-part case for the ledstrip v1 board (23 x 97.5 mm, 18650 holder on the bottom).

Run:  python3 case.py [outdir]      (needs manifold3d, numpy; trimesh + matplotlib for the check/preview)
Writes case_top.stl, case_bottom.stl (both in print orientation: outer face down) and,
with --check, an interference check against the board envelope and a preview PNG.

Coordinates (mm): x = board x - 111.5 (board centred, J3 on +x), y = 197.5 - board y
(y = 0 at the USB-C edge, the antenna end at y = 97.5), z = 0 at the board's bottom face,
component side +z, battery side -z.

Parts
- TOP (component side): tray that holds the board. Two stepped bosses press on the board
  top at the two holder holes. M2 countersunk screws go from inside the holder (the holder
  has a 5.08 mm recess around each 3.2 mm hole, MPD asks for 2-56 screws) through holder
  floor, board and boss into an M2 nut sunk into the case outside. Openings: USB-C, SW1
  (plain slot, press with a fingernail or a pen tip), J3 plug/cable, LED holes D2/D3,
  RESET pinhole. The module antenna overhang (5.2 mm) sits in plastic with an air gap.
- BOTTOM (battery side): deep cover over holder and cell. Its inner lip slides into the top
  half, the lip top supports the board edges (no rocking about the screw line) and two
  ridges snap into grooves in the top half. A ledge with a 45 deg chamfer underneath ties the
  lip to the wall (prints without support).

Unverified inputs (measure before ordering): holder floor thickness at the screw recess
(sets the screw length), J3 height (JST S2B-PH-SM4-TB), holder width at the base vs. the
bottom lip, cell length/diameter of the protected cell (sets the bottom depth).
"""
import sys
import numpy as np
from manifold3d import Manifold, CrossSection, JoinType

SEG = 48

# ---- board (from ledstrip.kicad_pcb) ----
BOARD_W, BOARD_L, PCB_T = 23.0, 97.5, 1.6
ANT_OVERHANG = 5.2               # ESP32-H2-MINI-1 antenna beyond the top edge (y = 97.5)
HOLES_Y = (19.545, 75.155)       # BT1 mounting holes (board y 177.955 / 122.345), x = 0
J1_X, J1_H = 0.0, 3.31           # USB-C centre, height above PCB
SW1_X, SW1_Z = 8.5, (1.7, 2.8)   # side actuator, 0.35 mm beyond the edge
J3_Y = 45.5                      # J3 centre (board y 152), mating face at x = 10.8
LEDS = ((-9.9, 1.8), (-7.5, 1.8))  # D2, D3
SW2 = (0.0, 66.0)                # RESET
HOLDER_W, HOLDER_H = 20.9, 21.31   # MPD BH-18650-PC drawing (+-0.5)
HOLDER_Y = (7.91, 87.19)           # courtyard ends along y

# ---- case parameters ----
CLR = 0.35          # board to wall, each side (keeps 0.2 mm from lip to holder with LIP_GAP 0.2)
WALL = 1.8
TOP_SKIN = 2.0      # outer face thickness of both halves
CAV_TOP = 7.0       # free height above the PCB top face (J3 assumed <= 6.0)
CAV_BOT = 22.5      # free depth below the PCB bottom (holder 21.31, protected cell)
SPLIT = -3.0        # parting plane (below the board, so the board sits in the top half)
LIP_T, LIP_GAP = 1.0, 0.2       # gap per side between lip and top-half wall (FDM and MJF)
RIDGE_R = 0.4                    # snap ridge radius: 0.2 mm interference with LIP_GAP 0.2
LEAD_IN = 0.4                    # 45 deg chamfer on the top half's inner edge at the split
ANT_GAP = 0.6
R_OUT = 2.0

# fasteners: M2 x 10 countersunk (ISO 10642 / DIN 965) + M2 hex nut (DIN 934, 4.0 AF, 1.6)
SCREW_CLR = 2.4
NUT_AF, NUT_POCKET = 4.4, 4.0       # pocket from the outer face; nut seats 2.4 mm inside
BOSS_NECK_D, BOSS_NECK_H = 4.0, 1.6  # R3 courtyard is 2.21 mm from the lower hole
BOSS_D = 7.0

# derived interior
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
    # extrude along +z then rotate so the profile lies in x/z and depth runs along y
    return cs.extrude(y1 - y0).rotate((90, 0, 0)).translate((0, y1, 0))


def xslot(y0, y1, z0, z1, r, x0=IX1 - 0.5, x1=OX1 + 1):
    w, h = y1 - y0, z1 - z0
    r = min(r, w / 2 - 0.01, h / 2 - 0.01)
    cs = CrossSection.square((w - 2 * r, h - 2 * r)).translate((y0 + r, z0 + r)).offset(r, JoinType.Round, quality=SEG)
    return cs.extrude(x1 - x0).rotate((90, 0, 90)).translate((x0, 0, 0))


def ridge(y0, y1, z, side, r=0.35):
    """Half-round snap ridge along y on the lip's outer face (side = -1 or +1)."""
    x = (IX1 - LIP_GAP) if side > 0 else (IX0 + LIP_GAP)
    c = Manifold.cylinder(y1 - y0, r, r, 24).rotate((-90, 0, 0)).translate((x, y0, z))
    return c


def top_half():
    shell = rbox(OX0, OX1, OY0, OY1, SPLIT, Z_TOP_OUT, R_OUT)
    shell -= box(IX0, IX1, IY0, IY1, SPLIT - 1, Z_TOP_IN)
    for y in HOLES_Y:
        shell += cyl(0, y, PCB_T, PCB_T + BOSS_NECK_H, BOSS_NECK_D)
        shell += cyl(0, y, PCB_T + BOSS_NECK_H, Z_TOP_IN + 0.1, BOSS_D)
        shell -= cyl(0, y, PCB_T - 1, Z_TOP_OUT + 1, SCREW_CLR)
        shell -= hexprism(0, y, Z_TOP_OUT - NUT_POCKET, Z_TOP_OUT + 1, NUT_AF)
    # USB-C: room for the plug overmould (up to about 12.4 x 6.5)
    zc = PCB_T + J1_H / 2
    shell -= yslot(-6.6, 6.6, zc - 3.9, zc + 3.9, 1.5)
    # SW1: slot for the actuator plus an outer recess for a fingernail / pen tip
    shell -= yslot(SW1_X - 1.3, SW1_X + 1.3, SW1_Z[0] - 0.5, SW1_Z[1] + 0.5, 0.4)
    shell -= yslot(SW1_X - 2.2, SW1_X + 2.2, SW1_Z[0] - 1.2, SW1_Z[1] + 1.2, 1.0, y0=OY0 - 1, y1=OY0 + 1.0)
    # J3: PHR-2 plug (6.0 x 4.5) goes in through the side wall
    shell -= xslot(J3_Y - 3.6, J3_Y + 3.6, PCB_T - 0.4, PCB_T + 5.8, 0.8)
    # J1 and SW1 stick out 0.35-0.5 mm past the board edge (into the wall): channels below
    # their openings let the board drop straight in from the split
    shell -= box(-5.0, 5.0, IY0 - 0.5, IY0 + 0.01, SPLIT - 1, zc - 3.0)
    shell -= box(SW1_X - 1.3, SW1_X + 1.3, IY0 - 0.5, IY0 + 0.01, SPLIT - 1, SW1_Z[0])
    # lead-in chamfer for the bottom lip
    w, h = IX1 - IX0, IY1 - IY0
    lead = CrossSection.square((w + 2 * LEAD_IN, h + 2 * LEAD_IN), center=True).extrude(
        LEAD_IN, scale_top=(w / (w + 2 * LEAD_IN), h / (h + 2 * LEAD_IN)))
    shell -= lead.translate(((IX0 + IX1) / 2, (IY0 + IY1) / 2, SPLIT - 0.001))
    # LEDs and RESET
    for x, y in LEDS:
        shell -= cyl(x, y + 0.2, Z_TOP_IN - 1, Z_TOP_OUT + 1, 1.6)
    shell -= cyl(SW2[0], SW2[1], Z_TOP_IN - 1, Z_TOP_OUT + 1, 1.6)
    # snap grooves in the wall (mating with the bottom lip ridges)
    zr = SPLIT + 1.5
    for side in (-1, 1):
        x = IX1 if side > 0 else IX0
        shell -= Manifold.cylinder(20, 0.45, 0.45, 24).rotate((-90, 0, 0)).translate((x, 30, zr))
        shell -= Manifold.cylinder(20, 0.45, 0.45, 24).rotate((-90, 0, 0)).translate((x, 60, zr))
    return shell


def bottom_half():
    shell = rbox(OX0, OX1, OY0, OY1, Z_BOT_OUT, SPLIT, R_OUT)
    shell -= box(IX0, IX1, IY0, IY1, Z_BOT_IN, SPLIT + 1)
    # lip: slides into the top half, its top supports the board edges
    lx0, lx1, ly0, ly1 = IX0 + LIP_GAP, IX1 - LIP_GAP, IY0 + LIP_GAP, IY1 - LIP_GAP
    lip = box(lx0, lx1, ly0, ly1, SPLIT - 0.5, -LIP_GAP) - box(lx0 + LIP_T, lx1 - LIP_T, ly0 + LIP_T, ly1 - LIP_T, SPLIT - 1, 0)
    shell += lip
    # ledge that ties the lip to the wall: 45 deg chamfer underneath, prints without support
    lz1 = SPLIT - 0.5
    lz0 = lz1 - (LIP_GAP + LIP_T)
    w, h = IX1 - IX0, IY1 - IY0
    wi, hi = lx1 - lx0 - 2 * LIP_T, ly1 - ly0 - 2 * LIP_T
    taper = CrossSection.square((w, h), center=True).extrude(lz1 - lz0, scale_top=(wi / w, hi / h))
    taper = taper.translate(((IX0 + IX1) / 2, (IY0 + IY1) / 2, lz0))
    taper += box(lx0 + LIP_T, lx1 - LIP_T, ly0 + LIP_T, ly1 - LIP_T, lz1 - 0.01, lz1 + 0.1)
    shell += box(IX0 - 0.01, IX1 + 0.01, IY0 - 0.01, IY1 + 0.01, lz0, lz1 + 0.01) - taper
    zr = SPLIT + 1.5
    for side in (-1, 1):
        for y in (30.5, 60.5):
            shell += ridge(y, y + 19, zr, side, RIDGE_R)
    return shell


def to_trimesh(m):
    import trimesh
    mesh = m.to_mesh()
    return trimesh.Trimesh(np.asarray(mesh.vert_properties)[:, :3], np.asarray(mesh.tri_verts), process=True)


def envelope():
    """Keep-out volumes: board, parts without 3D models, cell, plugs (case coordinates)."""
    e = box(-BOARD_W / 2, BOARD_W / 2, 0, BOARD_L, 0, PCB_T)
    e += box(-HOLDER_W / 2, HOLDER_W / 2, HOLDER_Y[0], HOLDER_Y[1], -HOLDER_H, 0)          # holder
    cell = Manifold.cylinder(69.5, 9.3, 9.3, SEG).rotate((-90, 0, 0)).translate((0, 47.55 - 69.5 / 2, -0.5 - 9.3))
    e += cell
    e += box(-6.6, 6.6, BOARD_L - 11.4, BOARD_L + ANT_OVERHANG, PCB_T, PCB_T + 2.4)        # ESP32-H2-MINI-1 (13.2 x 16.6 x 2.4)
    e += box(1.3, 10.8, J3_Y - 3.95, J3_Y + 3.95, PCB_T, PCB_T + 6.0)                      # J3 receptacle (height assumed)
    e += box(-2.6, 2.6, 63.4, 68.6, PCB_T, PCB_T + 2.5)                                    # SW2
    e += box(-4.5, 4.5, -0.35, 8.5, PCB_T, PCB_T + J1_H)                                   # J1
    e += box(SW1_X - 0.85, SW1_X + 0.85, -0.35, 3.5, PCB_T + 0.1, PCB_T + 1.4)             # SW1
    plug = box(-6.2, 6.2, -30, -0.6 - 1.0, PCB_T + J1_H / 2 - 3.25, PCB_T + J1_H / 2 + 3.25)  # USB overmould, 1 mm from the receptacle face
    plug += box(-4.2, 4.2, -2.0, -0.3, PCB_T + 0.4, PCB_T + 2.9)                           # USB plug shell
    jst = box(10.8, 30, J3_Y - 3.0, J3_Y + 3.0, PCB_T + 0.3, PCB_T + 4.8)                  # PHR-2 plug + cable
    return e, plug + jst


def check(top, bot, outdir):
    import trimesh
    env, plugs = envelope()
    for name, part in (("top", top), ("bottom", bot)):
        v = (part ^ env).volume()
        w = (part ^ plugs).volume()
        print(f"{name}: volume {part.volume() / 1000:.1f} cm3, overlap with board/parts {v:.3f} mm3, with plugs {w:.3f} mm3")
    print("top/bottom overlap", round((top ^ bot).volume(), 3), "mm3")
    for name, part in (("top", top), ("bottom", bot)):
        n = len(part.decompose())
        print(f"{name}: {n} body" + ("" if n == 1 else "  <-- ERROR: loose pieces"))
    # vertices of the KiCad 3D export (parts that have models), mapped to case coordinates
    try:
        bm = trimesh.load(f"{outdir}/board_mm.stl")
        p = np.c_[bm.vertices[:, 0] - 111.5, 197.5 - bm.vertices[:, 2], bm.vertices[:, 1]]
        for name, part in (("top", top), ("bottom", bot)):
            inside = to_trimesh(part).contains(p)
            print(f"{name}: KiCad model vertices inside the case wall: {int(inside.sum())} of {len(p)}")
    except Exception as ex:  # board model optional
        print("board model check skipped:", ex)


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

    views = [(top, (0, 0, -1), (0, 1, 0), "top half: outer face (y up = antenna end)"),
             (top, (0, 0, 1), (0, 1, 0), "top half: inside, bosses"),
             (bot, (0, 0, -1), (0, 1, 0), "bottom half: inside, lip"),
             (top + bot, (0, 1, 0), (0, 0, 1), "closed, USB-C end (SW1 slot right)"),
             (top + bot, (-1, 0, 0), (0, 0, 1), "closed, J3 side")]
    fig, axs = plt.subplots(1, 5, figsize=(18, 9), gridspec_kw={"width_ratios": [1, 1, 1, 1.3, 3.6]})
    for ax, (m, d, up, title) in zip(axs, views):
        ax.imshow(render(m, d, up), cmap="gray", vmin=0, vmax=1, interpolation="lanczos")
        ax.set_title(title, fontsize=9); ax.set_axis_off()
    plt.tight_layout()
    plt.savefig(path, dpi=110)


def main():
    outdir = next((a for a in sys.argv[1:] if not a.startswith("--")), ".")
    top, bot = top_half(), bottom_half()
    assert top.status().name == "NoError" and bot.status().name == "NoError"
    print(f"outside {OX1 - OX0:.1f} x {OY1 - OY0:.1f} x {Z_TOP_OUT - Z_BOT_OUT:.1f} mm "
          f"(top half {Z_TOP_OUT - SPLIT:.1f}, bottom half {SPLIT - Z_BOT_OUT:.1f} + lip)")
    if "--check" in sys.argv:
        check(top, bot, outdir)
        preview(top, bot, f"{outdir}/preview.png")
    # print orientation: outer face on the bed
    to_trimesh(top.rotate((180, 0, 0))).export(f"{outdir}/case_top.stl")
    to_trimesh(bot).export(f"{outdir}/case_bottom.stl")


if __name__ == "__main__":
    main()
