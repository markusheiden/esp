"""Specctra export/import for Freerouting and post-processing after routing (board ledstrip2, 4 layers).

Layers: F.Cu signals + GND pour, In1.Cu solid GND plane (not routed), In2.Cu VSYS pour + signals, B.Cu signals + GND pour.
Run with KiCad's Python, e.g.
  PY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
  FR="java -Djava.awt.headless=true -jar freerouting-2.6.0.jar --gui.enabled=false --router.fanout.enabled=false
      --router.optimizer.enabled=false -mp 100 -mt 1"
  $PY dsn_ses.py prepare ledstrip2.kicad_pcb         # locked thermal vias (THERMAL) and supply tracks (power_routes)
  cp ledstrip2.kicad_pcb pre.kicad_pcb; cp ledstrip2.kicad_pro pre.kicad_pro   # the project file carries the net classes
  $PY dsn_ses.py export pre.kicad_pcb pass1.dsn      # + keepouts: edge, vias under silkscreen and in SMD pads
  $FR -de pass1.dsn -do pass1.ses --router.neck_width_um=200
  $PY dsn_ses.py import ledstrip2.kicad_pcb pass1.ses netlist.net
  (netlist.net: kicad-cli sch export netlist -o netlist.net ledstrip2.kicad_sch)
  $PY stitch_vias.py ledstrip2.kicad_pcb             # stitching vias outside the silkscreen, GND island vias
  $PY place_refs.py ledstrip2.kicad_pcb              # references, after routing: placed first, their via keepouts
                                                     # left 6 connections open; takes minutes
  $PY vias_out_of_pads.py ledstrip2.kicad_pcb        # safety net: move any via that still sits in an SMD pad
  $PY current_paths.py ledstrip2.kicad_pcb           # resistance and loss of the high-current paths
If DRC then still reports two items of one net unconnected (the router counts on the In2.Cu VSYS pour, which its
own tracks can cut apart: charger inductor L1 -> output capacitors in the shipped board), close it with
  $PY bridge.py in.kicad_pcb /VSYS "x,y;x,y" "x,y;x,y" F.Cu out.kicad_pcb   # widest straight or L-shaped track
(points of the one and of the other cluster; shipped board: 0.6 mm from 106.03,167.95 to 110.02,163.13).
A fixed 1 mm VSYS track placed before routing was tried instead and cost 3 to 9 connections.
Tried and not used, because signal connections stayed open (6 to 10): `power` (DSN with only the high-current
nets for a first pass) followed by `lock` or `keep` and a second pass. The rules (clearance 0.15 mm, net classes,
npth_inside_courtyard ignored) live in the committed ledstrip2.kicad_pro; the generator does not write it.
"""
import math, re
import sys

import pcbnew


EDGE_CLEARANCE = 0.5  # like "copper to edge" in the project rules; Freerouting does not know this rule
HOLE_CLEARANCE = 0.3  # copper to unplated holes (project rule 0.25 mm); Freerouting does not know this rule either


def edge_keepouts(b):
    """Keepout strips for tracks/vias along the board edge (only for the DSN export)."""
    e = b.GetBoardEdgesBoundingBox()
    x0, y0, x1, y1 = e.GetLeft(), e.GetTop(), e.GetRight(), e.GetBottom()
    d = pcbnew.FromMM(EDGE_CLEARANCE)
    for (ax, ay, bx, by) in ((x0, y0, x1, y0 + d), (x0, y1 - d, x1, y1), (x0, y0, x0 + d, y1), (x1 - d, y0, x1, y1)):
        z = pcbnew.ZONE(b)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowTracks(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowZoneFills(False)
        z.SetDoNotAllowFootprints(False)
        z.SetLayerSet(pcbnew.LSET.AllCuMask())
        o = z.Outline()
        o.NewOutline()
        for px, py in ((ax, ay), (bx, ay), (bx, by), (ax, by)):
            o.Append(px, py)
        b.Add(z)


# Thermal vias in exposed pads (heat into the ground plane): (part, pad, via offsets from the pad centre in mm)
THERMAL = [("U2", "25", [(dx, dy) for dx in (-0.85, 0.0, 0.85) for dy in (-0.85, 0.0, 0.85)]),  # BQ25895, 2.7 x 2.7 mm
           ("U8", "15", [(dx, dy) for dx in (-0.4, 0.4) for dy in (-0.65, 0.65)])]             # MAX17260, 1.78 x 2.35 mm


def thermal_vias(b):
    """Place before routing (locked), so that Freerouting does not route under the pads on B.Cu."""
    for ref, num, offs in THERMAL:
        ep = [p for p in b.FindFootprintByReference(ref).Pads() if p.GetNumber() == num][0]
        c = ep.GetPosition()
        for t in list(b.GetTracks()):  # do not place twice on a repeated export
            if t.GetClass() == "PCB_VIA" and ep.GetBoundingBox().Contains(t.GetPosition()):
                b.Remove(t)
        for dx, dy in offs:
            v = pcbnew.PCB_VIA(b)
            v.SetPosition(pcbnew.VECTOR2I(c.x + pcbnew.FromMM(dx), c.y + pcbnew.FromMM(dy)))
            v.SetWidth(pcbnew.FromMM(0.6))  # annular ring 0.15 mm
            v.SetDrill(pcbnew.FromMM(0.3))
            v.SetNet(ep.GetNet())
            v.SetLocked(True)
            b.Add(v)


# Extra GND vias at ground pins: (part, pad, dx, dy in mm)
# LED converter: its input and output capacitors (the plane was 7 mm away through the top pour only);
# charger: the two PMID capacitors
# (C2 shares C15's via: a via of its own below it would sit on the VBAT_CHG track of the bottom layer)
GND_VIAS = [("C4", "2", 1.0, 0.0), ("C5", "2", 1.0, 0.0), ("C12", "2", 1.0, 0.0), ("C15", "2", 0.0, 1.0)]


def gnd_vias(b):
    for ref, num, dx, dy in GND_VIAS:  # via offset from the pad centre in mm
        fp = b.FindFootprintByReference(ref)
        pad = [p for p in fp.Pads() if p.GetNumber() == num][0]
        p0 = pad.GetPosition()
        pos = pcbnew.VECTOR2I(p0.x + pcbnew.FromMM(dx), p0.y + pcbnew.FromMM(dy))
        for t in list(b.GetTracks()):  # do not place twice on a repeated export
            if t.GetClass() == "PCB_VIA" and (t.GetPosition() - pos).EuclideanNorm() < pcbnew.FromMM(0.05):
                b.Remove(t)
        v = pcbnew.PCB_VIA(b)
        v.SetPosition(pos)
        v.SetWidth(pcbnew.FromMM(0.6))
        v.SetDrill(pcbnew.FromMM(0.3))
        v.SetNet(pad.GetNet())
        v.SetLocked(True)
        b.Add(v)


def silk_via_keepouts(b):
    """No vias under silkscreen lines and board texts (the hole would interrupt the print).
    Only in memory for the DSN export; tracks may still run there."""
    d = pcbnew.FromMM(0.3 + 0.15)  # via radius + clearance
    items = [g for fp in b.GetFootprints() for g in fp.GraphicalItems()
             if g.GetLayer() == pcbnew.F_SilkS and not isinstance(g, pcbnew.PCB_TEXT)]
    items += [g for g in b.GetDrawings() if g.GetLayer() == pcbnew.F_SilkS]
    # references are already placed (place_refs.py runs before the export)
    items += [fp.Reference() for fp in b.GetFootprints()
              if fp.Reference().IsVisible() and fp.Reference().GetLayer() == pcbnew.F_SilkS]
    for g in items:
        bb = g.GetBoundingBox()
        if isinstance(g, (pcbnew.PCB_TEXT, pcbnew.PCB_FIELD)):
            bb = g.GetEffectiveTextShape().BBox()
        bb.Inflate(d)
        z = pcbnew.ZONE(b)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowTracks(False)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowZoneFills(False)
        z.SetDoNotAllowFootprints(False)
        z.SetLayerSet(pcbnew.LSET.AllCuMask())
        o = z.Outline()
        o.NewOutline()
        for px, py in ((bb.GetLeft(), bb.GetTop()), (bb.GetRight(), bb.GetTop()),
                       (bb.GetRight(), bb.GetBottom()), (bb.GetLeft(), bb.GetBottom())):
            o.Append(px, py)
        b.Add(z)


# Exposed pads where vias are intended (thermal vias, placed by prepare)
VIA_PADS = {(ref, num) for ref, num, _ in THERMAL}
# The keepout is the pad shrunk by PAD_VIA_INSET: a via (0.6/0.3 mm) may overlap the pad rim, but its drill hole
# stays at least 0.05 mm outside the pad. Vias are tented, so a hole outside the pad cannot wick solder. Keepouts
# the size of the whole pad (plus a gap) left Freerouting with unrouted connections in every run.
PAD_VIA_INSET = 0.1


def pad_via_keepouts(b):
    """No vias in or at SMD pads: with hand assembly (paste + hot air) the hole would wick solder away from the
    joint. Freerouting ignores `(control (via_at_smd off))` in its optimiser, but respects via keepouts.
    Only in memory for the DSN export. vias_out_of_pads.py moves any via that still lands in a pad."""
    d = pcbnew.FromMM(PAD_VIA_INSET)
    for fp in b.GetFootprints():
        for p in fp.Pads():
            if p.HasHole() or (fp.GetReference(), p.GetNumber()) in VIA_PADS:
                continue
            bb = p.GetBoundingBox()
            if min(bb.GetWidth(), bb.GetHeight()) <= 2 * d + pcbnew.FromMM(0.05):
                continue  # too narrow to shrink (U2's DFN pins, 0.25 mm); vias_out_of_pads.py covers them
            bb.Inflate(-d)
            z = pcbnew.ZONE(b)
            z.SetIsRuleArea(True)
            z.SetDoNotAllowVias(True)
            z.SetDoNotAllowTracks(False)
            z.SetDoNotAllowPads(False)
            z.SetDoNotAllowZoneFills(False)
            z.SetDoNotAllowFootprints(False)
            z.SetLayerSet(pcbnew.LSET.AllCuMask())
            o = z.Outline()
            o.NewOutline()
            for px, py in ((bb.GetLeft(), bb.GetTop()), (bb.GetRight(), bb.GetTop()),
                           (bb.GetRight(), bb.GetBottom()), (bb.GetLeft(), bb.GetBottom())):
                o.Append(px, py)
            b.Add(z)


# Connect a pin directly to the thermal pad of the same net (part, pin, thermal pad, width in mm):
# U2 VSS (pin 5) otherwise connects to GND only via a narrow fill neck
PAD_TIES = []


def pad_ties(b):
    for ref, num, ep, width in PAD_TIES:
        fp = b.FindFootprintByReference(ref)
        pads = {p.GetNumber(): p for p in fp.Pads()}
        a, e = pads[num], pads[ep]
        assert a.GetNetCode() == e.GetNetCode()
        p0, bb = a.GetPosition(), e.GetBoundingBox()
        # horizontally or vertically from the pin to 0.3 mm into the thermal pad
        if bb.GetTop() <= p0.y <= bb.GetBottom():
            x = bb.GetLeft() + pcbnew.FromMM(0.3) if p0.x < bb.GetLeft() else bb.GetRight() - pcbnew.FromMM(0.3)
            end = pcbnew.VECTOR2I(x, p0.y)
        else:
            y = bb.GetTop() + pcbnew.FromMM(0.3) if p0.y < bb.GetTop() else bb.GetBottom() - pcbnew.FromMM(0.3)
            end = pcbnew.VECTOR2I(p0.x, y)
        for t in list(b.GetTracks()):  # do not place twice on a repeated run
            if t.GetClass() == "PCB_TRACK" and t.GetStart() == p0 and t.GetEnd() == end:
                b.Remove(t)
        t = pcbnew.PCB_TRACK(b)
        t.SetLayer(a.GetPrincipalLayer())
        t.SetNet(a.GetNet())
        t.SetWidth(pcbnew.FromMM(width))
        t.SetStart(p0)
        t.SetEnd(end)
        t.SetLocked(True)
        b.Add(t)


# Fixed GND tracks (locked, 0.4 mm): (part, pad) -> (part, pad) or -> offset (dx, dy) to the GND via
# R9/R10: GND pads sit in a small pocket between VBAT and the boost cell; the fill alone is too narrow there
GND_TIES = []


def gnd_ties(b):
    def pad(ref, num):
        return [p for p in b.FindFootprintByReference(ref).Pads() if p.GetNumber() == num][0]
    for (r1, n1), dst in GND_TIES:
        a = pad(r1, n1)
        p0 = a.GetPosition()
        if isinstance(dst[0], str):
            p1 = pad(*dst).GetPosition()
        else:
            p1 = pcbnew.VECTOR2I(p0.x + pcbnew.FromMM(dst[0]), p0.y + pcbnew.FromMM(dst[1]))
        for t in list(b.GetTracks()):
            if t.GetClass() == "PCB_TRACK" and t.GetStart() == p0 and t.GetEnd() == p1:
                b.Remove(t)
        t = pcbnew.PCB_TRACK(b)
        t.SetLayer(pcbnew.F_Cu); t.SetNet(a.GetNet()); t.SetWidth(pcbnew.FromMM(0.4))
        t.SetStart(p0); t.SetEnd(p1); t.SetLocked(True)
        b.Add(t)


# Fixed supply tracks (locked): from the first pad a short neck (pad width), then an L to the second pad:
# (net, (ref, pad), (ref, pad), width, neck width, neck length, "v" = vertical leg first / "h" = horizontal first).
# VLED spine from the VOUT pin of U4 over the output capacitors C5/C12 to the chain connector J3: Freerouting
# otherwise squeezes it to 0.2 mm between C5 and L1, and the chain may draw up to 1 A.
POWER_TIES = []


def power_ties(b):
    def pad(ref, num):
        return [p for p in b.FindFootprintByReference(ref).Pads() if p.GetNumber() == num][0]
    for net, (r1, n1), (r2, n2), width, neck_w, neck_l, first in POWER_TIES:
        a, z = pad(r1, n1), pad(r2, n2)
        assert a.GetNetname() == z.GetNetname() == "/" + net
        p0, p3 = a.GetPosition(), z.GetPosition()
        if first == "v":  # neck and first leg vertical, then horizontal
            d = -1 if p3.y < p0.y else 1
            p1 = pcbnew.VECTOR2I(p0.x, p0.y + d * pcbnew.FromMM(neck_l))
            p2 = pcbnew.VECTOR2I(p0.x, p3.y)
        else:  # neck and first leg horizontal, then vertical
            d = -1 if p3.x < p0.x else 1
            p1 = pcbnew.VECTOR2I(p0.x + d * pcbnew.FromMM(neck_l), p0.y)
            p2 = pcbnew.VECTOR2I(p3.x, p0.y)
        for s_, e_, w_ in ((p0, p1, neck_w), (p1, p2, width), (p2, p3, width)):
            for t in list(b.GetTracks()):
                if t.GetClass() == "PCB_TRACK" and t.GetStart() == s_ and t.GetEnd() == e_:
                    b.Remove(t)
            t = pcbnew.PCB_TRACK(b)
            t.SetLayer(pcbnew.F_Cu); t.SetNet(a.GetNet()); t.SetWidth(pcbnew.FromMM(w_))
            t.SetStart(s_); t.SetEnd(e_); t.SetLocked(True)
            b.Add(t)


def power_routes(b):
    """Hand-defined supply tracks, locked, placed before routing. The autorouter necks supply nets down to 0.2 mm
    over long stretches (22 mm of the 3 A USB input in one run); these paths are too long and carry too much
    current for that. They run on B.Cu, where only the cell holder sits, and change layer through one
    1.0/0.45 mm via per end. Coordinates are derived from the pads, see gen_pcb.FIXED for the parts."""
    def P(ref, num):
        p = [p for p in b.FindFootprintByReference(ref).Pads() if p.GetNumber() == num][0].GetPosition()
        return (pcbnew.ToMM(p.x), pcbnew.ToMM(p.y))

    def track(net, layer, width, pts):
        ni = b.FindNet("/" + net)
        for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
            t = pcbnew.PCB_TRACK(b)
            t.SetLayer(layer); t.SetNet(ni); t.SetWidth(pcbnew.FromMM(width))
            t.SetStart(pcbnew.VECTOR2I(pcbnew.FromMM(x1), pcbnew.FromMM(y1)))
            t.SetEnd(pcbnew.VECTOR2I(pcbnew.FromMM(x2), pcbnew.FromMM(y2)))
            t.SetLocked(True)
            b.Add(t)

    def via(net, x, y, dia=1.0, drill=0.45):
        v = pcbnew.PCB_VIA(b)
        v.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(x), pcbnew.FromMM(y)))
        v.SetWidth(pcbnew.F_Cu, pcbnew.FromMM(dia)); v.SetDrill(pcbnew.FromMM(drill))
        v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
        v.SetNet(b.FindNet("/" + net)); v.SetLocked(True)
        b.Add(v)

    F, B = pcbnew.F_Cu, pcbnew.B_Cu
    # VBUS: USB-C socket -> charger pin 1 (3 A). Both VBUS pad pairs of J1 get a via just above the pads.
    u2 = P("U2", "1")
    c1 = P("C1", "1")
    a4, a9 = P("J1", "A4"), P("J1", "A9")
    vy = a4[1] - 1.25                      # via row above the J1 pads
    vc1 = (c1[0], c1[1] + 1.3)             # via below C1 pad 1 (clear of the holder's mounting hole below it)
    xr = 113.9                             # vertical run right of the plus pin (0.4 mm from its pad)
    xe = a4[0] if abs(a4[0] - xr) > abs(a9[0] - xr) else a9[0]   # the VBUS pad pair farther from the run
    track("VBUS", F, 0.25, [u2, (u2[0], c1[1])])
    track("VBUS", F, 0.8, [c1, vc1])
    via("VBUS", *vc1)
    track("VBUS", B, 1.0, [vc1, (xr, vc1[1]), (xr, vy), (xe, vy)])
    # Charger, left pin column (top to bottom SW, SW, BTST, REGN, PMID): capacitors directly beside their pins.
    # SW: both pins up and across to the inductor pad, the boot capacitor's other end straight up into that pad.
    sw19, sw20, bt, rg, pm = P("U2", "19"), P("U2", "20"), P("U2", "21"), P("U2", "22"), P("U2", "23")
    l1 = P("L1", "1")
    xs = sw19[0] - 0.64                    # 0.2 mm right of the boot capacitor's pad, 0.05 mm left of the pin pads
    ys = l1[1] + 0.75                      # level of the cross track, in the lower half of the inductor pad...
    ys = min(ys, sw19[1] - 0.65)
    track("CHG_SW", F, 0.25, [sw19, (xs, sw19[1])])
    track("CHG_SW", F, 0.25, [sw20, (xs, sw20[1])])
    track("CHG_SW", F, 0.35, [(xs, sw20[1]), (xs, ys)])
    track("CHG_SW", F, 0.8, [(xs, ys), (l1[0] + 1.2, ys)])
    c16a, c16b = P("C16", "1"), P("C16", "2")
    track("CHG_SW", F, 0.5, [c16b, (c16b[0], ys)])
    track("CHG_BTST", F, 0.2, [bt, (c16a[0] + 0.5, bt[1]), (c16a[0] + 0.2, c16a[1] + 0.25)])
    c17a = P("C17", "1")
    track("CHG_REGN", F, 0.2, [rg, (c17a[0] + 0.85, rg[1]), (c17a[0] + 0.35, c17a[1] - 0.2)])
    # PMID (input ripple, about 1.2 A RMS at 3 A): down past the REGN capacitor into C2, on to C15
    c2a, c15a = P("C2", "1"), P("C15", "1")
    xp = pm[0] - 0.74
    track("CHG_PMID", F, 0.25, [pm, (xp, pm[1])])
    track("CHG_PMID", F, 0.3, [(xp, pm[1]), (xp, c2a[1] - 0.2), (c2a[0] + 0.5, c2a[1])])
    track("CHG_PMID", F, 0.9, [c2a, c15a])
    # VSYS: charger output capacitors -> LED converter input capacitor (up to 1.7 A at 1 A strip current). The
    # inner VSYS pour is cut up by signal tracks; this is the one low-resistance path. B.Cu, under the cell.
    c19, c4 = P("C19", "1"), P("C4", "1")
    va, vb = (c19[0], c19[1] - 1.45), (c4[0], c4[1] - 1.5)
    track("VSYS", F, 0.8, [c19, va])
    via("VSYS", *va)
    track("VSYS", B, 1.0, [va, (va[0], vb[1] + 1.0), vb])
    via("VSYS", *vb)
    track("VSYS", F, 0.8, [vb, c4])
    track("VSYS", F, 0.5, [c4, (c4[0], P("U4", "10")[1])])
    track("VSYS", F, 0.4, [(c4[0], P("U4", "10")[1]), P("U4", "10")])
    # USB data lines as a pair (owner requirement 2026-12-19): from the ESD protection U6 to the module on B.Cu
    # along the right edge, 0.2 mm wide, 0.2 mm apart, one via per line at each end.
    dn6, dp4 = P("U6", "6"), P("U6", "4")
    mdn, mdp = P("U1", "26"), P("U1", "27")
    xdp, xdn = 121.9, 121.5
    yv6 = dn6[1] - 1.5
    track("USB_DN", F, 0.2, [(dn6[0], dn6[1] - 0.5), (xdn - 0.6, yv6)])
    track("USB_DP", F, 0.2, [(dp4[0], dp4[1] - 0.5), (xdp, yv6)])
    via("USB_DN", xdn - 0.6, yv6, 0.6, 0.3)
    via("USB_DP", xdp, yv6, 0.6, 0.3)
    xm = mdn[0] + 1.2                      # via column right of the module pads
    track("USB_DN", B, 0.2, [(xdn - 0.6, yv6), (xdn, yv6 - 0.6), (xdn, mdn[1]), (xm, mdn[1])])
    track("USB_DP", B, 0.2, [(xdp, yv6), (xdp, mdn[1] - 0.4), (xm + 0.8, mdn[1] - 0.4), (xm + 0.4, mdp[1]), (xm, mdp[1])])
    via("USB_DN", xm, mdn[1], 0.6, 0.3)
    via("USB_DP", xm, mdp[1], 0.6, 0.3)
    track("USB_DN", F, 0.2, [(xm, mdn[1]), mdn])
    track("USB_DP", F, 0.2, [(xm, mdp[1]), mdp])
    for p in (a4, a9):
        via("VBUS", p[0], vy)
        track("VBUS", F, 0.6, [p, (p[0], vy)])
    # VBAT_CHG: charger BAT pins (via C20) -> sense resistor RS1 (charge 1.75 A, discharge up to ~3 A)
    c20 = P("C20", "1")
    rs2 = P("RS1", "2")
    yt = c20[1] - 1.75
    xl = 107.9                             # vertical run between the fuel gauge and the fuse
    vc = (rs2[0] + 1.4, rs2[1])            # via right of RS1 pad 2, clear of the fuse pad
    track("VBAT_CHG", F, 0.25, [P("U2", "14"), (P("U2", "14")[0], c20[1] + 0.5), (c20[0], c20[1] + 0.5)])
    track("VBAT_CHG", F, 0.25, [P("U2", "13"), (P("U2", "13")[0], c20[1] + 0.9), (c20[0], c20[1] + 0.5)])
    track("VBAT_CHG", F, 0.8, [c20, (c20[0], yt)])
    via("VBAT_CHG", c20[0], yt)
    track("VBAT_CHG", B, 1.0, [(c20[0], yt), (xl, yt), (xl, vc[1] - 1.2), vc])
    via("VBAT_CHG", *vc)
    track("VBAT_CHG", F, 0.8, [rs2, vc])
    # VBAT: sense resistor RS1 -> reverse-polarity FET Q3 (same current). Q3 is turned by 180 degrees: its source
    # pins 4 and 8 face up, the via sits just above pin 4. The B.Cu track passes below the VBAT_CHG via and runs
    # up between the VBAT_CHG track and the plus pin, under the fuse.
    rs1 = P("RS1", "1")
    q4, q8 = P("Q3", "4"), P("Q3", "8")
    yv = rs1[1] + 1.7
    xq = 109.3
    qv = (xq, q4[1] - 0.9)
    track("VBAT", F, 0.8, [rs1, (rs1[0], yv)])
    via("VBAT", rs1[0], yv)
    track("VBAT", B, 0.8, [(rs1[0], yv), (xq, yv), qv])
    via("VBAT", *qv)
    track("VBAT", F, 0.4, [qv, q4, q8])
    tp = P("TP2", "1")                     # test point above the B.Cu track: a via in its pad (nothing is soldered there)
    via("VBAT", tp[0], tp[1], 0.6, 0.3)
    track("VBAT", B, 0.4, [(tp[0], yv), tp])
    # Strip outputs: H-bridge (middle of the board) -> J3 at the bottom edge, about 55 mm, 1 A. Everything on
    # B.Cu, where only the cell holder sits: a via beside each bridge FET's output pad, 1.0 mm tracks down the
    # button side right of the buttons' peg holes (hole edge 102.4), then below the last button 0.7 mm at the
    # edge, left of the VBAT via and the fuel gauge's thermal vias, and under J3's pads to a via below each pad.
    j1, j2 = P("J3", "1"), P("J3", "2")
    xa, xb = 103.25, 104.45                # upper run: OUT_A outside, OUT_B inside
    xa2, xb2 = 100.85, 101.75              # lower run
    WU, WL = 1.0, 0.7
    ye = j1[1] + 1.75 + 0.55               # end vias just below the J3 pads
    import os
    trunk = os.environ.get("LS_TRUNK", "full")   # full | none
    if trunk == "full":
        q4, q5, q6, q7 = P("Q4", "1"), P("Q5", "6"), P("Q6", "3"), P("Q7", "3")
        q4m, q5m = (P("Q4", "1")[1] + P("Q4", "2")[1]) / 2, (P("Q5", "5")[1] + P("Q5", "6")[1]) / 2
        # Q5's via sits above its output pads: the gap between Q5 and Q8 belongs to VLED (below)
        p7 = P("Q5", "7")
        v4, v5 = (q4[0] - 0.85, q4m), (q5[0] - 0.14, p7[1] - 1.27)
        v6, v7 = (q6[0] + 0.9, q6[1]), (q7[0] - 0.7, q7[1] + 1.0)
        for net, v, pads in (("OUT_A", v4, [P("Q4", "1"), P("Q4", "2")]), ("OUT_B", v5, [(p7[0] + 0.4, p7[1] - 0.3)]),
                             ("OUT_A", v6, [q6]), ("OUT_B", v7, [(q7[0] - 0.3, q7[1] + 0.3)])):
            via(net, v[0], v[1], 0.6, 0.3)
            for pd in pads:
                track(net, F, 0.4, [v, pd])
        yb1 = v7[1] + 1.4                  # OUT_B crosses to its run below the bridge
        track("OUT_A", B, WU, [v6, (xa, v6[1])])
        track("OUT_A", B, WU, [v4, (xa, v4[1] + 0.8), (xa, 170.2)])
        track("OUT_A", B, WL, [(xa, 170.2), (xa2, 170.2), (xa2, ye), (j1[0], ye)])
        xo = q5[0] + 0.71
        track("OUT_B", B, WU, [v5, (xo, v5[1] + 0.85), (xo, v7[1] - 0.4), v7, (v7[0], yb1), (xb, yb1), (xb, 171.5)])
        # VLED: output capacitor C12 -> both high-side FETs, 1 A (the router left 0.2 mm for up to 9 mm here)
        c12, q5p4, q5p8, q4p4 = P("C12", "1"), P("Q5", "4"), P("Q5", "8"), P("Q4", "4")
        xv = q5p4[0] + 0.81
        track("VLED", F, 0.6, [(c12[0] - 0.25, c12[1] + 0.5), (xv, c12[1] + 1.45), (xv, q5p4[1])])
        track("VLED", F, 0.4, [(xv, q5p4[1]), q5p4, q5p8])
        track("VLED", F, 0.5, [q5p8, (q5p8[0], q5p8[1] + 0.75), (q4p4[0], q5p8[1] + 0.75)])
        track("VLED", F, 0.4, [(q4p4[0], q5p8[1] + 0.75), q4p4])
        track("OUT_B", B, WL, [(xb, 171.5), (xb2, 171.5), (xb2, ye - 0.95), (j2[0], ye - 0.95), (j2[0], ye)])
        for net, j in (("OUT_A", j1), ("OUT_B", j2)):
            via(net, j[0], ye, 0.6, 0.3)
            track(net, F, 0.5, [(j[0], ye), (j[0], j[1] + 1.0)])
    # Cell minus: holder pin -> protection FET Q1 (the router left a 0.2 mm neck here)
    bn, q1 = P("BT1", "2"), P("Q1", "2")
    track("BAT_N", F, 0.8, [bn, (q1[0] - 1.5, q1[1]), q1])
    # LED converter: switch pins straight across to the inductor (pad width, 1.2 mm), not around the block
    for net, pin, lpad in (("LED_L1", "9", "1"), ("LED_L2", "7", "2")):
        u, l = P("U4", pin), P("L2", lpad)
        track(net, F, 0.25, [u, (l[0], u[1]), l])


def tab_keepouts(b):
    """Keepout along the line between the two mounting tabs (MP) of J3 on F.Cu (only for the DSN export):
    import_() connects the tabs there with a track."""
    for ref in ("J3",):
        mp = [p.GetPosition() for p in b.FindFootprintByReference(ref).Pads() if p.GetNumber() == "MP"]
        d = pcbnew.FromMM(0.2 + 0.25)  # half the track width + clearance
        x0, x1 = min(mp[0].x, mp[1].x) - d, max(mp[0].x, mp[1].x) + d
        y0, y1 = min(mp[0].y, mp[1].y) - d, max(mp[0].y, mp[1].y) + d
        z = pcbnew.ZONE(b)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowTracks(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowZoneFills(False)
        z.SetDoNotAllowFootprints(False)
        z.SetLayer(pcbnew.F_Cu)
        o = z.Outline()
        o.NewOutline()
        for px, py in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
            o.Append(px, py)
        b.Add(z)


def prepare(pcb):
    """Place locked thermal and GND vias and pin-to-thermal-pad tracks; then place_refs.py, then export."""
    b = pcbnew.LoadBoard(pcb)
    thermal_vias(b)
    gnd_vias(b)
    pad_ties(b)
    gnd_ties(b)
    power_ties(b)
    power_routes(b)
    b.Save(pcb)


def npth_keepouts(b):
    """Keepouts for tracks/vias around unplated holes on all copper layers (only for the DSN export)."""
    d = pcbnew.FromMM(HOLE_CLEARANCE)
    for fp in b.GetFootprints():
        for p in fp.Pads():
            if p.GetAttribute() != pcbnew.PAD_ATTRIB_NPTH:
                continue
            bb = p.GetBoundingBox()
            bb.Inflate(d)
            z = pcbnew.ZONE(b)
            z.SetIsRuleArea(True)
            z.SetDoNotAllowTracks(True)
            z.SetDoNotAllowVias(True)
            z.SetDoNotAllowPads(False)
            z.SetDoNotAllowZoneFills(False)
            z.SetDoNotAllowFootprints(False)
            z.SetLayerSet(pcbnew.LSET.AllCuMask())
            o = z.Outline()
            o.NewOutline()
            for px, py in ((bb.GetLeft(), bb.GetTop()), (bb.GetRight(), bb.GetTop()), (bb.GetRight(), bb.GetBottom()),
                           (bb.GetLeft(), bb.GetBottom())):
                o.Append(px, py)
            b.Add(z)


def export(pcb, dsn):
    b = pcbnew.LoadBoard(pcb)
    edge_keepouts(b)  # in memory only, the board file stays unchanged
    npth_keepouts(b)  # also in memory only
    tab_keepouts(b)  # also in memory only
    # The GND pours on the outer layers are not exported: Freerouting would take every GND pad on them as
    # connected, but the pours break up into pockets between the tracks. Without them it ties each GND pad to
    # the solid inner plane (In1.Cu) with a via or to another GND pad with a track.
    for z in [z for z in b.Zones() if not z.GetIsRuleArea() and z.GetNetname() == "/GND"
              and (z.IsOnLayer(pcbnew.F_Cu) or z.IsOnLayer(pcbnew.B_Cu))]:
        b.Remove(z)
    silk_via_keepouts(b)  # also in memory only
    pad_via_keepouts(b)  # also in memory only
    assert pcbnew.ExportSpecctraDSN(b, dsn)
    # no vias in SMD pads (Freerouting allows them by default; for hand soldering solder would wick into them)
    txt = open(dsn).read()
    if "via_at_smd" not in txt:
        txt = txt.replace("(structure", "(structure\n    (control (via_at_smd off))", 1)
        open(dsn, "w").write(txt)


class Fit:
    """Checks whether a track of a given width still keeps clearance to everything foreign (pads, tracks, vias
    of other nets, board edge, track keepouts)."""

    def __init__(self, b, clearance, boxes=True):
        self.c = pcbnew.FromMM(clearance)
        self.copper = []  # (net, layer, shape) of all pads
        for fp in b.GetFootprints():
            for p in fp.Pads():
                for L in (pcbnew.F_Cu, pcbnew.B_Cu):
                    if p.IsOnLayer(L):
                        # through-hole pads: full pad on both layers (an unused-layer ring may be restored later)
                        shape = p.GetEffectiveShape(pcbnew.F_Cu if p.HasHole() else L)
                        self.copper.append((p.GetNetCode(), L, shape))
        # Pads with a hole additionally as boxes (conservative): the shape test above missed the cell holder's
        # through-hole pads. Unplated holes keep the board's hole clearance.
        self.holes = []  # (net, layer or None for all layers, box)
        for fp in b.GetFootprints():
            for p in fp.Pads():
                npth = p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH
                bb = p.GetBoundingBox()
                bb.Inflate(pcbnew.FromMM(HOLE_CLEARANCE) if npth else self.c)
                if p.HasHole():
                    self.holes.append((-1 if npth else p.GetNetCode(), None, bb))
        if not boxes:
            self.holes = []
        self.b = b
        e = b.GetBoardEdgesBoundingBox()  # includes half the width of the outline (0.05 mm)
        e.Inflate(-pcbnew.FromMM(EDGE_CLEARANCE + 0.07))
        self.inner = e
        self.keepouts = [z for z in b.Zones() if z.GetIsRuleArea() and z.GetDoNotAllowTracks()]

    def ok(self, t):
        L, c = t.GetLayer(), self.c
        shape = t.GetEffectiveShape(L)
        bb = t.GetBoundingBox()
        if not self.inner.Contains(bb):
            return False
        if any(n != t.GetNetCode() and (hl is None or hl == L) and hb.Intersects(bb) for n, hl, hb in self.holes):
            return False
        for z in self.keepouts:
            if z.IsOnLayer(L) and z.GetEffectiveShape(L).Collide(shape, 0):
                return False
        if any(n != t.GetNetCode() and lay == L and shape.Collide(o, c) for n, lay, o in self.copper):
            return False
        for o in self.b.GetTracks():
            if o is t or o.GetNetCode() == t.GetNetCode():
                continue
            if (o.GetClass() == "PCB_VIA" or o.GetLayer() == L) and shape.Collide(o.GetEffectiveShape(L), c):
                return False
        return True


def widen_necks(b, width, clearance, netclass=None):
    """Widen tracks narrower than width to width where clearance to all other nets remains afterwards
    (optionally only for nets of the net class netclass)."""
    w = pcbnew.FromMM(width)
    fit = Fit(b, clearance)
    widened = kept = 0
    for t in list(b.GetTracks()):
        if t.GetClass() != "PCB_TRACK" or t.GetWidth() >= w:
            continue
        if netclass and t.GetNetClassName() != netclass:
            continue
        old_w = t.GetWidth()
        t.SetWidth(w)
        if fit.ok(t):
            widened += 1
        else:
            t.SetWidth(old_w)
            kept += 1
    print("necks widened", widened, "kept", kept)


def widen_power(b, widths=(1.0, 0.8, 0.6, 0.5, 0.4, 0.3), piece=0.4, clearance=0.17):
    """Make necked-down supply tracks (net class Power) as wide as possible section by section: split long tracks
    into short pieces, widen each piece individually and merge neighbouring pieces of equal width again.
    This way a track stays narrow only where there really is an obstacle (e.g. a pad at the end), instead of
    along its whole length."""
    fit = Fit(b, clearance)
    full = pcbnew.FromMM(widths[0])
    groups = []
    for t in list(b.GetTracks()):
        if t.GetClass() != "PCB_TRACK" or t.GetNetClassName() != "Power" or t.GetWidth() >= full or t.IsLocked():
            continue
        s, e = t.GetStart(), t.GetEnd()
        n = max(1, int(pcbnew.ToMM(t.GetLength()) / piece))
        pts = [pcbnew.VECTOR2I(s.x + (e.x - s.x) * i // n, s.y + (e.y - s.y) * i // n) for i in range(n + 1)]
        segs = [t]
        t.SetEnd(pts[1])
        for i in range(1, n):
            u = pcbnew.PCB_TRACK(b)
            u.SetLayer(t.GetLayer()); u.SetNet(t.GetNet()); u.SetWidth(t.GetWidth())
            u.SetStart(pts[i]); u.SetEnd(pts[i + 1])
            b.Add(u)
            segs.append(u)
        groups.append(segs)
    for segs in groups:
        for u in segs:
            old = u.GetWidth()
            for w in widths:
                if pcbnew.FromMM(w) <= old:
                    break
                u.SetWidth(pcbnew.FromMM(w))
                if fit.ok(u):
                    break
                u.SetWidth(old)
    # merge consecutive pieces of equal width back into one track
    pieces = 0
    for segs in groups:
        run = segs[0]
        for u in segs[1:]:
            if u.GetWidth() == run.GetWidth():
                run.SetEnd(u.GetEnd())
                b.Remove(u)
            else:
                run = u
                pieces += 1
    print("power tracks", len(groups), "width steps", pieces)


def merge_ses(b, pcb, ses):
    """Add the wiring of a further session (2nd routing pass) to board b: the 2nd pass saw the 1st pass as fixed
    wiring and only outputs its new wires. Locked items (prepare) are already in b."""
    b2 = pcbnew.LoadBoard(pcb)
    assert pcbnew.ImportSpecctraSES(b2, ses)
    n = 0
    for t in b2.GetTracks():
        if t.IsLocked():
            continue
        if t.GetClass() == "PCB_VIA":
            u = pcbnew.PCB_VIA(b)
            u.SetPosition(t.GetPosition()); u.SetWidth(t.GetWidth(pcbnew.F_Cu)); u.SetDrill(t.GetDrill())
        else:
            u = pcbnew.PCB_TRACK(b)
            u.SetStart(t.GetStart()); u.SetEnd(t.GetEnd()); u.SetWidth(t.GetWidth()); u.SetLayer(t.GetLayer())
        u.SetNet(b.FindNet(t.GetNetname()))
        b.Add(u)
        n += 1
    print("2nd pass items merged", n)


def split_t_junctions(b):
    """Split tracks where another track of the same net ends on their middle (T-junction), so that every junction
    is a common endpoint (KiCad's dangling check does not count an end on the middle of a track). Zero-length
    tracks are removed."""
    TOL = 2000  # nm: Freerouting's coordinates differ from KiCad's by rounding (up to ~0.5 um)
    # All geometry on plain integers: pcbnew's Python wrappers fail after some 100,000 temporary objects in one
    # process (GetTracks() or GetStart() then return bare SwigPyObjects), and its lists go stale after Remove.
    V = pcbnew.VECTOR2I
    tracks = [t for t in b.GetTracks() if t.GetClass() == "PCB_TRACK"]
    data = []
    for t in tracks:
        s_, e_ = t.GetStart(), t.GetEnd()
        data.append([(t.GetNetCode(), t.GetLayer()), (s_.x, s_.y), (e_.x, e_.y)])
    # snap endpoints that lie within TOL of another endpoint of the same net and layer
    anchors = {}
    for d in data:
        for i in (1, 2):
            p = d[i]
            for q in anchors.setdefault(d[0], []):
                if p != q and math.hypot(p[0] - q[0], p[1] - q[1]) <= TOL:
                    d[i] = q
                    break
            else:
                anchors[d[0]].append(p)

    def dist(p, a, c):
        vx, vy, wx, wy = c[0] - a[0], c[1] - a[1], p[0] - a[0], p[1] - a[1]
        k = max(0.0, min(1.0, (vx * wx + vy * wy) / float(vx * vx + vy * vy)))
        return math.hypot(wx - k * vx, wy - k * vy)

    ends = {}
    for key, a, c in data:
        if a != c:
            ends.setdefault(key, set()).update((a, c))
    new, drop = [], []
    for t, (key, a, c) in zip(tracks, data):
        if a == c:
            drop.append(t)
            continue
        pts = sorted((p for p in ends[key] if p != a and p != c and dist(p, a, c) <= TOL),
                     key=lambda p: math.hypot(p[0] - a[0], p[1] - a[1]))
        chain = pts + [c]
        t.SetStart(V(*a)); t.SetEnd(V(*chain[0]))
        for p, q in zip(chain, chain[1:]):
            new.append((t.GetLayer(), t.GetNet(), t.GetWidth(), t.IsLocked(), p, q))
    for layer, net, width, locked, p, q in new:
        u = pcbnew.PCB_TRACK(b)
        u.SetLayer(layer); u.SetNet(net); u.SetWidth(width); u.SetLocked(locked)
        u.SetStart(V(*p)); u.SetEnd(V(*q))
        b.Add(u)
    for t in drop:
        b.Remove(t)
    n = len(new)
    print("T-junctions split", n)


def fix_rounded_widths(b, minimum=0.2):
    """Freerouting writes 0.2 mm as 199.8 um; KiCad then reports a track width violation."""
    m = pcbnew.FromMM(minimum)
    n = 0
    for t in b.GetTracks():
        if t.GetClass() == "PCB_TRACK" and m - pcbnew.FromMM(0.005) <= t.GetWidth() < m:
            t.SetWidth(m)
            n += 1
    print("track widths rounded up", n)


def narrow_violators(b, clearance=0.15, widths=(0.5, 0.4, 0.3, 0.25, 0.2)):
    """Freerouting sometimes leaves a short wide piece too close to a pad (e.g. at a T-junction next to
    U6). Narrow every track that violates the board clearance until it fits."""
    fit = Fit(b, clearance, boxes=False)
    fixed, left = 0, 0
    for t in list(b.GetTracks()):
        if t.GetClass() != "PCB_TRACK" or t.IsLocked() or fit.ok(t):
            continue
        old = t.GetWidth()
        for w in widths:
            if pcbnew.FromMM(w) >= old:
                continue
            t.SetWidth(pcbnew.FromMM(w))
            if fit.ok(t):
                fixed += 1
                break
        else:
            t.SetWidth(old)
            left += 1
            s = t.GetStart()
            print("  still too close: %s at %.2f, %.2f" % (t.GetNetname(), pcbnew.ToMM(s.x), pcbnew.ToMM(s.y)))
    print("tracks narrowed for clearance", fixed, "left", left)


def import_(pcb, ses, netlist):
    """ses: one session file, or "pass1.ses,pass2.ses" for two-pass routing (pass 1 with 0.4 mm neck width for
    the supply nets, pass 2 only for the remaining pin connections at fine-pitch ICs with 0.2 mm)."""
    sessions = ses.split(",")
    b = pcbnew.LoadBoard(pcb)
    assert pcbnew.ImportSpecctraSES(b, sessions[0])
    for extra in sessions[1:]:
        merge_ses(b, pcb, extra)
    # Freerouting necks tracks down between tight pads (e.g. CC2 at the USB-C to 0.125 mm).
    # Bring them to the signal width (0.25 mm), but only where 0.2 mm clearance to all other
    # nets remains afterwards (otherwise the neck stays, at least 0.2 mm per the project rules).
    # Supply nets (net class Power, 0.6 mm) as wide as possible: Freerouting necks them down in tight channels
    # to the neck width; step back up to 1.0 / 0.8 / 0.6 / 0.5 / 0.4 / 0.3 mm as far as clearance allows
    # (board clearance 0.15 mm, checked with 0.17 mm)
    widen_power(b)
    widen_necks(b, 0.25, 0.17)
    widen_necks(b, 0.2, 0.17)  # where 0.25 mm does not fit, at least the minimum width 0.2 mm
    # Remove remaining thin GND tracks (< 0.2 mm): GND runs via the fills on both layers.
    # Whether everything stays connected afterwards is checked by DRC (unconnected) and the neck test (zone minimum width).
    thin = [t for t in b.GetTracks() if t.GetClass() == "PCB_TRACK" and t.GetNetname() == "/GND"
            and t.GetWidth() < pcbnew.FromMM(0.2)]
    for t in thin:
        b.Remove(t)
    print("thin GND tracks removed", len(thin))
    # through-hole pads of the bottom-side holder keep their copper on both layers (KiCad's "remove unused layers" would leave only the
    # drill on an unrouted layer while the solder-mask opening stays: mask bridge to the GND fill)
    for fp in b.GetFootprints():
        if not fp.IsFlipped():
            continue  # only the holder (bottom side); top-side THT pads stay as in the library
        for p in fp.Pads():
            if p.HasHole() and p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH:
                p.SetRemoveUnconnected(False)
    # connect GND fills without thermal spokes (reflow at JLCPCB), otherwise DRC starved_thermal
    for z in b.Zones():
        if not z.GetIsRuleArea():
            z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
    # nets "unconnected-(...)" for open pins as with F8, otherwise the parity check reports net_conflict
    txt = open(netlist).read()
    for block in re.split(r"\(net\s*\(code", txt)[1:]:
        m = re.search(r'\(name "(unconnected-[^"]+)"\)', block)
        if not m:
            continue
        ni = b.FindNet(m.group(1))
        if ni is None:
            ni = pcbnew.NETINFO_ITEM(b, m.group(1))
            b.Add(ni)
        for ref, pin in re.findall(r'\(node\s*\(ref "([^"]+)"\)\s*\(pin "([^"]+)"', block):
            for pad in b.FindFootprintByReference(ref).Pads():
                if pad.GetNumber() == pin and pad.GetNetCode() == 0:
                    pad.SetNet(ni)
    # the two mounting tabs (MP) of J3 share a net: connect them with a short track (see tab_keepouts)
    for ref in ("J3",):
        mp = [p for p in b.FindFootprintByReference(ref).Pads() if p.GetNumber() == "MP"]
        t = pcbnew.PCB_TRACK(b)
        t.SetStart(mp[0].GetPosition())
        t.SetEnd(mp[1].GetPosition())
        t.SetWidth(pcbnew.FromMM(0.4))
        t.SetLayer(pcbnew.F_Cu)
        t.SetNet(mp[0].GetNet())
        b.Add(t)
    split_t_junctions(b)
    narrow_violators(b)
    fix_rounded_widths(b)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    b.Save(pcb)


def lock(pcb, ses, out, locked=True):
    """Import the pass-1 session. lock: all wiring locked, so pass 2 treats it as fixed. keep: wiring left
    unlocked, so pass 2 starts from it and rips up only what is in its way (its session then holds everything)."""
    b = pcbnew.LoadBoard(pcb)
    assert pcbnew.ImportSpecctraSES(b, ses)
    if locked:
        for t in b.GetTracks():
            t.SetLocked(True)
    b.Save(out)


# the paths that carry 1 A or more; the strip output (0.5 A) is routed with the signals
FIRST = ("VBUS", "VSYS", "VBAT", "VBAT_CHG", "BAT_P", "BAT_F", "BAT_N", "FET_D", "CHG_SW", "CHG_PMID", "LED_L1",
         "LED_L2")


def power_only(dsn, out):
    """Pass 1 of the power-first flow: a DSN with only the high-current nets (FIRST), so the router lays them
    direct and at full width before any signal is in the way. All other pads stay as obstacles."""
    txt = open(dsn).read()
    keep = {"/" + n for n in FIRST}
    a, z = txt.index("  (network"), txt.index("  (wiring")
    head, net, tail = txt[:a], txt[a:z], txt[z:]
    parts = re.split(r"(?m)^(?=    \((?:net|class) )", net)
    res = [parts[0]]
    for part in parts[1:]:
        if part.startswith("    (net "):
            if part.split()[1] in keep:
                res.append(part)
        else:  # class: drop the names of removed nets, keep the rules
            m = re.match(r"(    \(class \S+)(.*?)(\n      \(circuit.*)", part, re.S)
            names = [n for n in m.group(2).split() if n in keep]
            if names:
                res.append(m.group(1) + " " + " ".join(names) + m.group(3))
    open(out, "w").write(head + "".join(res) + tail)
    print("nets kept", sum(1 for p in res if p.startswith("    (net ")))


if __name__ == "__main__":
    if sys.argv[1] == "power":
        power_only(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "prepare":
        prepare(sys.argv[2])
    elif sys.argv[1] in ("lock", "keep"):
        lock(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[1] == "lock")
    elif sys.argv[1] == "export":
        export(sys.argv[2], sys.argv[3])
    else:
        import_(sys.argv[2], sys.argv[3], sys.argv[4])
