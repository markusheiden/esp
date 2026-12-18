"""Move vias out of SMD pads (last routing step, after stitch_vias.py).

Freerouting places some vias in or at SMD pads despite `(control (via_at_smd off))`, and the GND island vias of
stitch_vias.py may land in a GND pad because the pad is part of the GND fill. With hand assembly (paste + hot air)
such vias wick solder away from the joint. This script moves every via that touches an SMD pad to the nearest
spot where its copper keeps a gap to all SMD pads, clearance to all foreign copper, the board edge and keepouts,
and does not lie under silkscreen. The connection is kept by short stub tracks from the old via position to the new
one: on F.Cu always (the old position lies in the pad), on B.Cu where tracks ended at the old via.
The thermal vias in exposed pads (KEEP) stay where they are; there they are intended.
Limitation: stubs are only added on F.Cu and B.Cu; a moved via with a track on In2.Cu would lose it (check DRC).
Usage: python vias_out_of_pads.py ledstrip2.kicad_pcb
"""
import math
import sys

import pcbnew
from pcbnew import FromMM, ToMM, VECTOR2I

KEEP = {("U2", "25"), ("U8", "15")}  # exposed pads of charger and fuel gauge with their thermal vias
CLEARANCE = 0.2  # to foreign copper (project rule 0.15 mm)
PAD_GAP = 0.1  # new via position: copper gap to every SMD pad (solder mask web)
HOLE_GAP = 0.25  # via to other holes
EDGE = 0.5
MARGIN = 0.01  # against rounding of the DRC polygons
SILK_GAP = 0.15
MAX_DIST = 5.0
LAYERS = (pcbnew.F_Cu, pcbnew.B_Cu)


def main(board_file):
    b = pcbnew.LoadBoard(board_file)
    clr, gap = FromMM(CLEARANCE + MARGIN), FromMM(PAD_GAP)
    hgap = FromMM(HOLE_GAP + MARGIN)
    smd = [p for fp in b.GetFootprints() for p in fp.Pads() if not p.HasHole()]
    tht = [p for fp in b.GetFootprints() for p in fp.Pads() if p.HasHole()]
    inner = b.GetBoardEdgesBoundingBox()
    inner.Inflate(-FromMM(EDGE))
    via_keep = [z for z in b.Zones() if z.GetIsRuleArea() and z.GetDoNotAllowVias()]
    track_keep = [z for z in b.Zones() if z.GetIsRuleArea() and z.GetDoNotAllowTracks()]

    silk_boxes, silk_lines = [], []
    silk_layers = (pcbnew.F_SilkS, pcbnew.B_SilkS)
    for fp in b.GetFootprints():
        if fp.Reference().IsVisible() and fp.Reference().GetLayer() in silk_layers:
            silk_boxes.append(fp.Reference().GetEffectiveTextShape().BBox())
        for g in fp.GraphicalItems():
            if g.GetLayer() in silk_layers:
                if isinstance(g, pcbnew.PCB_TEXT):
                    silk_boxes.append(g.GetEffectiveTextShape().BBox())
                else:
                    silk_lines.append(g)
    for d in b.GetDrawings():
        if d.GetLayer() in silk_layers:
            if isinstance(d, pcbnew.PCB_TEXT):
                silk_boxes.append(d.GetEffectiveTextShape().BBox())
            else:
                silk_lines.append(d)

    def under_silk(pt, r):
        r += FromMM(SILK_GAP)
        for bb in silk_boxes:
            if bb.GetLeft() - r <= pt.x <= bb.GetRight() + r and bb.GetTop() - r <= pt.y <= bb.GetBottom() + r:
                return True
        return any(g.HitTest(pt, r) for g in silk_lines)

    def touched_pads(via, pos, margin=0, drill=False):
        """SMD pads within margin of the via copper (or, with drill=True, of the drill hole)."""
        r = via.GetDrillValue() // 2 if drill else via.GetWidth(pcbnew.F_Cu) // 2
        c = pcbnew.SHAPE_CIRCLE(pos, r)
        return [p for p in smd if any(p.IsOnLayer(L) and p.GetEffectiveShape(L).Collide(c, margin) for L in LAYERS)]

    def via_ok(via, pos, strict=True):
        """strict: via copper keeps PAD_GAP to every SMD pad; otherwise the copper may touch SMD pads of the
        own net as long as the (tented) drill hole keeps PAD_GAP to them."""
        r = via.GetWidth(pcbnew.F_Cu) // 2
        c = pcbnew.SHAPE_CIRCLE(pos, r)
        if not (inner.GetLeft() + r <= pos.x <= inner.GetRight() - r and inner.GetTop() + r <= pos.y <= inner.GetBottom() - r):
            return False
        if any(z.Outline().Collide(pos, r) for z in via_keep):
            return False
        if any(p.GetNetCode() != via.GetNetCode() for p in touched_pads(via, pos, clr)):
            return False
        if touched_pads(via, pos, gap, drill=not strict):
            return False
        hole = pcbnew.SHAPE_CIRCLE(pos, via.GetDrillValue() // 2)
        for p in tht:
            if p.GetNetCode() != via.GetNetCode() and p.GetEffectiveShape(pcbnew.F_Cu).Collide(c, clr):
                return False
            if p.GetEffectiveHoleShape().Collide(c, hgap):
                return False
        for t in b.GetTracks():
            if t is via:
                continue
            if t.GetClass() == "PCB_VIA":
                need = clr if t.GetNetCode() != via.GetNetCode() else hgap
                if t.GetEffectiveShape(pcbnew.F_Cu).Collide(c, need):
                    return False
            elif t.GetNetCode() != via.GetNetCode() and t.GetEffectiveShape(t.GetLayer()).Collide(c, clr):
                return False
        return not under_silk(pos, r)

    def stub_ok(net, layer, a, e, w):
        t = pcbnew.PCB_TRACK(b)
        t.SetStart(a); t.SetEnd(e); t.SetWidth(w); t.SetLayer(layer); t.SetNetCode(net)
        bb = t.GetBoundingBox()
        if not inner.Contains(bb):
            return False
        s = t.GetEffectiveShape(layer)
        if any(p.GetEffectiveHoleShape().Collide(s, hgap) for p in tht):
            return False
        if any(z.IsOnLayer(layer) and z.GetEffectiveShape(layer).Collide(s, 0) for z in track_keep):
            return False
        for fp in b.GetFootprints():
            for p in fp.Pads():
                if p.GetNetCode() != net and p.IsOnLayer(layer):
                    L = pcbnew.F_Cu if p.HasHole() else layer
                    if p.GetEffectiveShape(L).Collide(s, clr):
                        return False
        for o in b.GetTracks():
            if o.GetNetCode() == net:
                continue
            if (o.GetClass() == "PCB_VIA" or o.GetLayer() == layer) and s.Collide(o.GetEffectiveShape(layer), clr):
                return False
        return True

    moved, failed = 0, []
    for via in [t for t in b.GetTracks() if t.GetClass() == "PCB_VIA"]:
        o = via.GetPosition()
        # only drill holes in or at a pad matter: vias are tented, so a hole outside the pad is covered by mask
        pads = touched_pads(via, o, FromMM(0.05), drill=True)
        if not pads or all((p.GetParentFootprint().GetReference(), p.GetNumber()) in KEEP for p in pads):
            continue
        net = via.GetNetCode()
        attached = {L: [t for t in b.GetTracks() if t.GetClass() == "PCB_TRACK" and t.GetLayer() == L
                        and o in (t.GetStart(), t.GetEnd())] for L in LAYERS}
        power = via.GetNetClassName() == "Power"
        want = {}
        for L in LAYERS:
            ws = [t.GetWidth() for t in attached[L]]
            if L == pcbnew.F_Cu or ws:
                want[L] = max(ws) if ws else FromMM(0.6 if power else 0.3)
        # stub start points: the old via position; on F.Cu also the centres of the touched pads
        starts = {L: [o] + ([p.GetPosition() for p in pads if p.IsOnLayer(L)] if L == pcbnew.F_Cu else [])
                  for L in want}

        def stub(L, q, w):
            """Straight or L-shaped path from a start point to q that keeps clearance, as a list of points."""
            for s0 in starts[L]:
                for path in ([s0, q], [s0, VECTOR2I(q.x, s0.y), q], [s0, VECTOR2I(s0.x, q.y), q]):
                    if all(stub_ok(net, L, a, e, w) for a, e in zip(path, path[1:]) if a != e):
                        return path
            return None

        best = None
        for strict, relax in ((True, False), (True, True), (False, False), (False, True)):
            step, d = FromMM(0.05), FromMM(0.1)
            while d <= FromMM(MAX_DIST) and best is None:
                for k in range(36):
                    a = 2 * math.pi * k / 36
                    q = VECTOR2I(o.x + int(d * math.cos(a)), o.y + int(d * math.sin(a)))
                    if not via_ok(via, q, strict):
                        continue
                    stubs = {}
                    for L, w in want.items():
                        tries = [w] if not relax else [x for x in (w, FromMM(0.4), FromMM(0.3), FromMM(0.25), FromMM(0.2)) if x <= w]
                        stubs[L] = next(((x, pth) for x in tries for pth in [stub(L, q, x)] if pth), None)
                    if all(stubs.values()):
                        best = (q, stubs)
                        break
                d += step
            if best:
                break
        refs = ",".join(f"{p.GetParentFootprint().GetReference()}.{p.GetNumber()}" for p in pads)
        if not best:
            failed.append(refs)
            continue
        q, stubs = best
        locked = via.IsLocked()
        via.SetPosition(q)
        for L, (w, pts) in stubs.items():
            for a, e in zip(pts, pts[1:]):
                if a == e:
                    continue
                t = pcbnew.PCB_TRACK(b)
                t.SetStart(a); t.SetEnd(e); t.SetWidth(w); t.SetLayer(L); t.SetNetCode(net); t.SetLocked(locked)
                b.Add(t)
        print(f"via {via.GetNetname()} at {refs} moved {ToMM(math.hypot(q.x - o.x, q.y - o.y)):.2f} mm, stubs",
              {pcbnew.LayerName(L): (round(ToMM(w), 2), len(pts) - 1) for L, (w, pts) in stubs.items()})
        moved += 1
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    b.Save(board_file)
    print("vias moved", moved, "not movable", failed)


if __name__ == "__main__":
    main(sys.argv[1])
