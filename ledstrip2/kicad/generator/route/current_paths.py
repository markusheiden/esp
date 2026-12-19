"""Track resistance of the high-current paths (after routing).

DRC only checks the minimum width; this lists, for the paths in PATHS, the lowest-resistance route through tracks,
vias, pads and copper pours of the same net: squares (length / width), resistance, voltage drop and loss at the
given current, the narrowest piece on that route and the length routed below 0.4 mm. Pads of one part on the same net count as one
node. Pours count as wide. Usage (KiCad's Python): python current_paths.py ledstrip2.kicad_pcb
"""
import heapq
import sys

import pcbnew
from pcbnew import ToMM

# net, from, to, current the path has to carry (A)
PATHS = [
    ("VBUS", "J1", "U2", 3.0), ("CHG_SW", "U2", "L1", 3.0), ("VSYS", "L1", "U2", 3.0),
    ("CHG_PMID", "U2", "C2", 0), ("CHG_PMID", "U2", "C15", 0),
    ("VBAT_CHG", "U2", "RS1", 3.0), ("VBAT", "RS1", "Q3", 3.0), ("BAT_F", "Q3", "F1", 3.0), ("BAT_P", "F1", "BT1", 3.0),
    ("BAT_N", "BT1", "Q1", 3.0), ("FET_D", "Q1", "Q2", 3.0),
    # strip at 1 A / 4.5 V from a cell at 3.0 V: 1.7 A into the LED converter
    ("VSYS", "U2", "U4", 1.7), ("VSYS", "U2", "U5", 0.1), ("LED_L1", "U4", "L2", 2.0), ("LED_L2", "U4", "L2", 2.0),
    ("VLED", "U4", "Q4", 1.0), ("VLED", "U4", "Q5", 1.0), ("OUT_A", "Q4", "J3", 1.0), ("OUT_A", "Q6", "J3", 1.0),
    ("OUT_B", "Q5", "J3", 1.0), ("OUT_B", "Q7", "J3", 1.0), ("HB_GND", "Q6", "RS2", 1.0), ("HB_GND", "Q7", "RS2", 1.0),
]
WIDE = 99.0
CU = (pcbnew.F_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.B_Cu)


def dist2seg(p, a, b):
    ax, ay, bx, by = a.x, a.y, b.x, b.y
    dx, dy = bx - ax, by - ay
    t = 0 if dx == dy == 0 else max(0, min(1, ((p.x - ax) * dx + (p.y - ay) * dy) / (dx * dx + dy * dy)))
    return ((p.x - ax - t * dx) ** 2 + (p.y - ay - t * dy) ** 2) ** 0.5


def bottleneck(b, net, src, dst):
    name = "/" + net
    segs = [t for t in b.GetTracks() if t.GetClass() == "PCB_TRACK" and t.GetNetname() == name]
    vias = [t for t in b.GetTracks() if t.GetClass() == "PCB_VIA" and t.GetNetname() == name]
    pads = [p for fp in b.GetFootprints() for p in fp.Pads() if p.GetNetname() == name]
    edges = []  # (width mm, node, node, where)
    junctions = []  # (node, node, width, length)
    pts = []  # (node, layer, point)
    for i, t in enumerate(segs):
        w = ToMM(t.GetWidth())
        edges.append((w, ("s", i, 0), ("s", i, 1), t.GetStart()))
        pts.append((("s", i, 0), t.GetLayer(), t.GetStart()))
        pts.append((("s", i, 1), t.GetLayer(), t.GetEnd()))
    for n, L, p in pts:  # track ends meeting other tracks
        for i, t in enumerate(segs):
            if t.GetLayer() == L and n[1] != i and dist2seg(p, t.GetStart(), t.GetEnd()) <= t.GetWidth() / 2:
                w = min(ToMM(t.GetWidth()), ToMM(segs[n[1]].GetWidth()))
                tw = ToMM(t.GetWidth())  # along track i from the junction to each of its ends
                junctions.append((n, ("s", i, 0), tw, ToMM((p - t.GetStart()).EuclideanNorm())))
                junctions.append((n, ("s", i, 1), tw, ToMM((p - t.GetEnd()).EuclideanNorm())))
    for j, v in enumerate(vias):
        pts.append((("v", j), None, v.GetPosition()))
        for n, L, p in pts[:2 * len(segs)]:
            if (p - v.GetPosition()).EuclideanNorm() <= v.GetWidth(pcbnew.F_Cu) / 2:
                edges.append((WIDE, n, ("v", j), p))
    for p in pads:
        node = ("p", p.GetParentFootprint().GetReference())
        for n, L, q in pts:
            if (L is None or p.IsOnLayer(L)) and p.HitTest(q):
                edges.append((WIDE, n, node, q))
    k = 0
    for z in b.Zones():
        if z.GetIsRuleArea() or z.GetNetname() != name:
            continue
        for L in CU:
            if not z.IsOnLayer(L):
                continue
            poly = z.GetFilledPolysList(L)
            for o in range(poly.OutlineCount()):
                k += 1
                for n, PL, q in pts:
                    if (PL is None or PL == L) and poly.Contains(pcbnew.VECTOR2I(q.x, q.y), o):
                        edges.append((WIDE, n, ("z", k), q))
                for p in pads:
                    if p.IsOnLayer(L) and poly.Contains(p.GetPosition(), o):
                        edges.append((WIDE, ("p", p.GetParentFootprint().GetReference()), ("z", k), p.GetPosition()))
    # lowest-resistance route: Dijkstra over squares (length / width); pours, pads and vias count as zero
    adj = {}
    def link(n, m, w, L, where):
        adj.setdefault(n, []).append((m, w, L, where))
        adj.setdefault(m, []).append((n, w, L, where))

    for w, n, m, where in edges:
        seg = n[0] == "s" and m[0] == "s" and n[1] == m[1]
        link(n, m, w, ToMM(segs[n[1]].GetLength()) if seg else 0.0, where)
    for n, m, w, L in junctions:
        link(n, m, w, L, segs[m[1]].GetStart())
    a, c = ("p", src), ("p", dst)
    best = {a: 0.0}
    info = {a: (99.0, 0.0, None)}  # narrowest width, length below 0.4 mm, where the narrowest piece is
    heap = [(0.0, 0, a)]
    k = 0
    while heap:
        d, _, n = heapq.heappop(heap)
        if n == c:
            return (d,) + info[n]
        if d > best.get(n, 1e9):
            continue
        for m, w, L, where in adj.get(n, []):
            is_seg = L > 0
            nd = d + L / w
            if nd < best.get(m, 1e9):
                best[m] = nd
                mn, narrow, wh = info[n]
                if is_seg:
                    narrow += L if w < 0.4 else 0.0
                    if w < mn:
                        mn, wh = w, where
                info[m] = (mn, narrow, wh)
                k += 1
                heapq.heappush(heap, (nd, k, m))
    return None


MOHM_PER_SQUARE = 0.5  # 35 um copper at room temperature (inner layers of many stack-ups are thinner: worse)


def main(pcb):
    b = pcbnew.LoadBoard(pcb)
    print("net       path          squares  mOhm   mV    mW   narrowest         below 0.4 mm")
    worst = 0
    for net, src, dst, amps in PATHS:
        r = bottleneck(b, net, src, dst)
        if r is None:
            print("%-9s %-4s -> %-4s NOT CONNECTED by tracks/pours" % (net, src, dst))
            continue
        sq, mn, narrow, where = r
        mohm = sq * MOHM_PER_SQUARE
        mw = amps * amps * mohm
        worst = max(worst, mw)
        at = "pour/pad only" if where is None else "%.2f at %5.1f,%5.1f" % (mn, ToMM(where.x), ToMM(where.y))
        print("%-9s %-4s -> %-4s %6.1f %6.1f %5.0f %5.0f   %-18s %4.1f mm  (%.1f A)"
              % (net, src, dst, sq, mohm, mohm * amps, mw, at, narrow, amps))
    print("largest loss in one path: %.0f mW" % worst)


if __name__ == "__main__":
    main(sys.argv[1])
