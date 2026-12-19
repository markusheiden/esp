"""Track resistance of the high-current paths (after routing).

DRC only checks the minimum width; this lists, for the paths in PATHS, the resistance between the two parts through
the tracks of the net, solved as a resistor network so that parallel tracks count (squares = length / width), the
voltage drop and loss at the given current, and, on the lowest-resistance single route, the narrowest piece and the
length below 0.4 mm. Pads of one part on the same net count as one node; pads and copper pours count as zero
resistance (VSYS U2 -> U5 runs through two pieces of the In2.Cu pour: its figure is a lower bound; check
pour necks separately). A via counts as its plated barrel
(20 um copper, the full board thickness between any two layers: about 1.4 mOhm for a 0.3 mm drill, on the safe
side); the single-route search counts vias as zero.
Usage (KiCad's Python): python current_paths.py ledstrip2.kicad_pcb [--inner-um 18]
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
        for i, t in enumerate(segs):  # via on the middle of a track
            q = v.GetPosition()
            if dist2seg(q, t.GetStart(), t.GetEnd()) <= max(t.GetWidth(), v.GetWidth(pcbnew.F_Cu)) / 2:
                tw = ToMM(t.GetWidth())
                junctions.append((("v", j), ("s", i, 0), tw, ToMM((q - t.GetStart()).EuclideanNorm())))
                junctions.append((("v", j), ("s", i, 1), tw, ToMM((q - t.GetEnd()).EuclideanNorm())))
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


def network(b, net, src, dst):
    """Squares between the pads of src and dst, all copper of the net in parallel (None if not connected)."""
    name = "/" + net
    segs = [t for t in b.GetTracks() if t.GetClass() == "PCB_TRACK" and t.GetNetname() == name]
    vias = [t for t in b.GetTracks() if t.GetClass() == "PCB_VIA" and t.GetNetname() == name]
    pads = [p for fp in b.GetFootprints() for p in fp.Pads() if p.GetNetname() == name]
    parent = {}

    def find(n):
        parent.setdefault(n, n)
        while parent[n] != n:
            parent[n] = parent[parent[n]]
            n = parent[n]
        return n

    def union(n, m):
        parent[find(n)] = find(m)

    # split points along each track: its ends, track ends of other tracks ending on it, vias on it
    cuts = [[0.0, 1.0] for _ in segs]
    ends = []  # (node, layer, point)
    for i, t in enumerate(segs):
        ends.append((("e", i, 0), t.GetLayer(), t.GetStart()))
        ends.append((("e", i, 1), t.GetLayer(), t.GetEnd()))

    def param(t, p):
        a, c = t.GetStart(), t.GetEnd()
        dx, dy = c.x - a.x, c.y - a.y
        return 0.0 if dx == dy == 0 else max(0.0, min(1.0, ((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy)))

    hits = []  # (node, segment, t)
    for n, L, p in ends:
        for i, t in enumerate(segs):
            if i != n[1] and t.GetLayer() == L and dist2seg(p, t.GetStart(), t.GetEnd()) <= t.GetWidth() / 2:
                hits.append((n, i, param(t, p)))
    edges = []
    via_sq = []
    h = ToMM(b.GetDesignSettings().GetBoardThickness())
    for j, v in enumerate(vias):
        drill = ToMM(v.GetDrillValue())
        via_sq.append(RHO * h / (3.14159 * (drill + PLATING) * PLATING) * 1000.0 / MOHM_PER_SQUARE)
        for i, t in enumerate(segs):
            if dist2seg(v.GetPosition(), t.GetStart(), t.GetEnd()) <= max(t.GetWidth(), v.GetWidth(pcbnew.F_Cu)) / 2:
                hits.append((("v", j, t.GetLayer()), i, param(t, v.GetPosition())))
        for L in CU:  # each layer reaches the barrel's middle through half of it
            edges.append((("v", j, L), ("v", j), via_sq[j] / 2))
    for n, i, u in hits:
        cuts[i].append(u)
    for i, t in enumerate(segs):
        us = sorted(set(round(u, 6) for u in cuts[i]))
        L, w = ToMM(t.GetLength()), ToMM(t.GetWidth())
        k_layer = INNER_FACTOR if t.GetLayer() in (pcbnew.In1_Cu, pcbnew.In2_Cu) else 1.0
        for u0, u1 in zip(us, us[1:]):
            if (u1 - u0) * L > 1e-6:
                edges.append((("c", i, u0), ("c", i, u1), (u1 - u0) * L / w * k_layer))
        union(("e", i, 0), ("c", i, us[0]))
        union(("e", i, 1), ("c", i, us[-1]))
    for n, i, u in hits:
        union(n, ("c", i, round(u, 6)))
    for p in pads:
        node = ("p", p.GetParentFootprint().GetReference())
        for n, L, q in ends:
            if p.IsOnLayer(L) and p.HitTest(q):
                union(n, node)
    for j, v in enumerate(vias):
        for p in pads:
            for L in CU:
                if p.IsOnLayer(L) and p.HitTest(v.GetPosition()):
                    union(("v", j, L), ("p", p.GetParentFootprint().GetReference()))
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
                for n, PL, q in ends:
                    if PL == L and poly.Contains(pcbnew.VECTOR2I(q.x, q.y), o):
                        union(n, ("z", k))
                for j, v in enumerate(vias):
                    if poly.Contains(v.GetPosition(), o):
                        union(("v", j, L), ("z", k))
                for p in pads:
                    if p.IsOnLayer(L) and poly.Contains(p.GetPosition(), o):
                        union(("p", p.GetParentFootprint().GetReference()), ("z", k))
    a, c = find(("p", src)), find(("p", dst))
    if a == c:
        return 0.0
    # nodal analysis: 1 A into a, c held at 0 V; V(a) is the resistance in squares
    idx = {}
    for n, m, r in edges:
        for x in (find(n), find(m)):
            if x != c and x not in idx:
                idx[x] = len(idx)
    if a not in idx:
        return None
    N = len(idx)
    G = [[0.0] * (N + 1) for _ in range(N)]
    for n, m, r in edges:
        n, m = find(n), find(m)
        if n == m:
            continue
        g = 1.0 / r
        for x, y in ((n, m), (m, n)):
            if x != c:
                G[idx[x]][idx[x]] += g
                if y != c:
                    G[idx[x]][idx[y]] -= g
    G[idx[a]][N] = 1.0
    for col in range(N):  # Gauss-Jordan with partial pivoting
        piv = max(range(col, N), key=lambda r: abs(G[r][col]))
        if abs(G[piv][col]) < 1e-12:
            continue  # floating piece, not connected to c
        G[col], G[piv] = G[piv], G[col]
        row = G[col]
        for r in range(N):
            if r != col and G[r][col] != 0.0:
                f = G[r][col] / row[col]
                Gr = G[r]
                for x in range(col, N + 1):
                    Gr[x] -= f * row[x]
    i = idx[a]
    if abs(G[i][i]) < 1e-12:
        return None
    return G[i][N] / G[i][i]


RHO = 1.72e-5  # copper, Ohm mm
PLATING = 0.020  # via barrel plating, mm
MOHM_PER_SQUARE = 0.5  # 35 um copper at room temperature (squares are counted in this outer-layer copper)
INNER_UM = 35.0  # inner-layer copper; AISLER's published 4-layer stack-up has 35 um, some stack-ups 18 um (--inner-um 18)
INNER_FACTOR = 1.0


def main(pcb):
    b = pcbnew.LoadBoard(pcb)
    print("inner-layer copper %.0f um (tracks on In1.Cu/In2.Cu count %.2f times their squares)" % (INNER_UM, INNER_FACTOR))
    print("net       path          squares  mOhm   mV    mW   narrowest         below 0.4 mm  (best single route: squares)")
    worst = 0
    for net, src, dst, amps in PATHS:
        r = bottleneck(b, net, src, dst)
        sq = network(b, net, src, dst)
        if r is None or sq is None:
            print("%-9s %-4s -> %-4s NOT CONNECTED by tracks/pours" % (net, src, dst))
            continue
        route, mn, narrow, where = r
        mohm = sq * MOHM_PER_SQUARE
        mw = amps * amps * mohm
        worst = max(worst, mw)
        at = "pour/pad only" if where is None else "%.2f at %5.1f,%5.1f" % (mn, ToMM(where.x), ToMM(where.y))
        print("%-9s %-4s -> %-4s %6.1f %6.1f %5.0f %5.0f   %-18s %4.1f mm  (%.1f A; %.1f)"
              % (net, src, dst, sq, mohm, mohm * amps, mw, at, narrow, amps, route))
    print("largest loss in one path: %.0f mW" % worst)


if __name__ == "__main__":
    if "--inner-um" in sys.argv:
        k = sys.argv.index("--inner-um")
        INNER_UM = float(sys.argv[k + 1])
        INNER_FACTOR = 35.0 / INNER_UM
        del sys.argv[k:k + 2]
    main(sys.argv[1])
