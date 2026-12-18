import pcbnew
from pcbnew import VECTOR2I, FromMM, ToMM
import sys
b = pcbnew.LoadBoard(sys.argv[1])
gnd = b.FindNet('/GND')
_e = b.GetBoardEdgesBoundingBox()  # board outline from Edge.Cuts
X0, Y0, W, H = ToMM(_e.GetLeft()), ToMM(_e.GetTop()), ToMM(_e.GetWidth()), ToMM(_e.GetHeight())
VIA_D, VIA_DRILL, CLR, EDGE = 0.6, 0.3, 0.3, 1.0
# obstacles: all copper objects that are not GND, on both layers
obst = []
for fp in b.GetFootprints():
    for p in fp.Pads():
        if p.GetNetname() != '/GND':
            obst.append(p.GetEffectiveShape(pcbnew.F_Cu if p.IsOnLayer(pcbnew.F_Cu) else pcbnew.B_Cu))
        else:
            obst.append(p.GetEffectiveShape(pcbnew.F_Cu if p.IsOnLayer(pcbnew.F_Cu) else pcbnew.B_Cu))  # no via in GND pads
for t in b.GetTracks():
    obst.append(t.GetEffectiveShape(t.GetLayer() if t.GetClass() == 'PCB_TRACK' else pcbnew.F_Cu))
# keepouts (antenna): polygons
keep = [z for z in b.Zones() if z.GetIsRuleArea()]
# courtyards: no vias under parts (assembly)
for fp in b.GetFootprints():
    fp.BuildCourtyardCaches()
# U1 excepted: Espressif recommends GND vias under the module
cy = [fp.GetCourtyard(pcbnew.F_CrtYd) for fp in b.GetFootprints() if fp.GetReference() != 'U1']
# No via under silkscreen (references, texts, part outlines): the hole would interrupt the print.
# Therefore run after place_refs.py.
SILK_GAP = 0.15
silk_boxes, silk_lines = [], []
for fp in b.GetFootprints():
    if fp.Reference().IsVisible() and fp.Reference().GetLayer() == pcbnew.F_SilkS:
        silk_boxes.append(fp.Reference().GetEffectiveTextShape().BBox())
    for g in fp.GraphicalItems():
        if g.GetLayer() == pcbnew.F_SilkS and not isinstance(g, pcbnew.PCB_TEXT):
            silk_lines.append(g)
for d in b.GetDrawings():
    if d.GetLayer() == pcbnew.F_SilkS:
        if isinstance(d, pcbnew.PCB_TEXT):
            silk_boxes.append(d.GetEffectiveTextShape().BBox())
        else:
            silk_lines.append(d)


def under_silk(pt):
    r = FromMM(VIA_D / 2 + SILK_GAP)
    for bb in silk_boxes:
        if bb.GetLeft() - r <= pt.x <= bb.GetRight() + r and bb.GetTop() - r <= pt.y <= bb.GetBottom() + r:
            return True
    return any(g.HitTest(pt, r) for g in silk_lines)


added = 0
step = 2.54
y = Y0 + EDGE
while y <= Y0 + H - EDGE:
    x = X0 + EDGE
    while x <= X0 + W - EDGE:
        pt = VECTOR2I(FromMM(x), FromMM(y))
        c = pcbnew.SHAPE_CIRCLE(pt, FromMM(VIA_D / 2))
        # via including radius and clearance outside the keepouts (antenna)
        ok = not any(z.Outline().Collide(pt, FromMM(VIA_D / 2 + CLR)) for z in keep)
        ok = ok and not any(poly.Contains(pt) for poly in cy if poly.OutlineCount())
        ok = ok and not any(s.Collide(c, FromMM(CLR)) for s in obst)
        ok = ok and not under_silk(pt)
        if ok:
            v = pcbnew.PCB_VIA(b); v.SetPosition(pt); v.SetWidth(FromMM(VIA_D)); v.SetDrill(FromMM(VIA_DRILL))
            v.SetNet(gnd); b.Add(v); added += 1
            obst.append(v.GetEffectiveShape(pcbnew.F_Cu))
        x += step
    y += step
stitched = [v for v in b.GetTracks() if v.GetClass() == 'PCB_VIA' and v.GetNetname() == '/GND' and not v.IsLocked()
            and not any(t.GetClass() == 'PCB_TRACK' and t.GetNetname() == '/GND'
                        and (t.GetStart() == v.GetPosition() or t.GetEnd() == v.GetPosition()) for t in b.GetTracks())]
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
print('stitching vias', added)

# GND islands: fill fragments without a via/THT pad connect to the rest only via SMD pads or not at all (the wide
# supply tracks cut them off). Checked with 0.5 mm minimum width, so that fragments connected only via a narrow
# neck are caught as well. Each such fragment gets a via at a spot that lies fully inside the GND fill on
# both layers (thus automatically clear of everything foreign), not under silkscreen.
NECK = 0.5
gzones = [z for z in b.Zones() if not z.GetIsRuleArea() and z.GetNetname() == '/GND']
LAYERS = (pcbnew.F_Cu, pcbnew.In1_Cu, pcbnew.B_Cu)  # GND fills: top, inner plane, bottom


def fill(min_w):
    for z in gzones:
        z.SetMinThickness(FromMM(min_w))
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())


def frags(layer):
    out = []
    for z in gzones:
        if z.IsOnLayer(layer):
            fp_ = z.GetFilledPolysList(layer)
            out += [fp_.Outline(i) for i in range(fp_.OutlineCount())]
    return out


def components(frs):
    """Union-find over fill fragments [(layer, chain)]: linked by GND vias/THT pads (both layers) and GND tracks."""
    parent = list(range(len(frs)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    def union(i, j):
        parent[find(i)] = find(j)

    def at(pt, layers):
        return [i for i, (L, ch) in enumerate(frs) if L in layers and ch.PointInside(pt)]

    for v in b.GetTracks():
        if v.GetNetname() != '/GND':
            continue
        if v.GetClass() == 'PCB_VIA':
            hit = at(v.GetPosition(), LAYERS)
        else:
            hit = at(v.GetStart(), (v.GetLayer(),)) + at(v.GetEnd(), (v.GetLayer(),))
        for i in hit[1:]:
            union(hit[0], i)
    for fp in b.GetFootprints():
        for p in fp.Pads():
            if p.GetNetname() == '/GND' and p.HasHole():
                hit = at(p.GetPosition(), LAYERS)
                for i in hit[1:]:
                    union(hit[0], i)
    return [find(i) for i in range(len(frs))]


def inside(chain, pt, r):
    """Circle around pt with radius r lies entirely in the fill fragment."""
    rr = FromMM(r)
    return all(chain.PointInside(VECTOR2I(pt.x + int(rr * cx), pt.y + int(rr * cy_)))
               for cx, cy_ in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1), (.7, .7), (-.7, .7), (.7, -.7), (-.7, -.7)))


# Stitching vias need GND fill around them on at least two layers; one placed in a pocket without fill (enclosed by
# other nets) would be dangling. Remove those (only the unlocked grid vias of this script, no routed vias).
fill(0.2)
removed = 0
for v in stitched:
    pos = v.GetPosition()
    if sum(any(ch.PointInside(pos) for ch in frags(L)) for L in LAYERS) < 2:  # must join at least two fills
        b.Remove(v)
        removed += 1
if removed:
    print('stitching vias without fill removed', removed)

hole_obst = [p.GetEffectiveHoleShape() for fp in b.GetFootprints() for p in fp.Pads() if p.HasHole()]
island_vias = 0
for _ in range(8):
    fill(NECK)
    frs = [(L, ch) for L in LAYERS for ch in frags(L)]
    comp = components(frs)
    area = {}
    for i, (L, ch) in enumerate(frs):
        area[comp[i]] = area.get(comp[i], 0) + abs(ch.Area())
    main = max(area, key=area.get)
    todo = [i for i in range(len(frs)) if comp[i] != main]
    if not todo:
        break
    done_comps = set()
    for i in todo:
        if comp[i] in done_comps:
            continue
        L, ch = frs[i]
        other = [c for j, (L2, c) in enumerate(frs) if L2 != L and comp[j] == main]
        bb = ch.BBox()
        c0 = bb.GetCenter()
        cands = []
        x = bb.GetLeft()
        while x <= bb.GetRight():
            y = bb.GetTop()
            while y <= bb.GetBottom():
                pt = VECTOR2I(x, y)
                if inside(ch, pt, VIA_D / 2 + 0.05) and any(inside(o, pt, VIA_D / 2 + 0.05) for o in other):
                    cands.append(((pt - c0).EuclideanNorm(), pt))
                y += FromMM(0.1)
            x += FromMM(0.1)
        cands.sort(key=lambda c: c[0])
        for _, pt in cands:
            cc = pcbnew.SHAPE_CIRCLE(pt, FromMM(VIA_D / 2))
            if under_silk(pt) or any(h.Collide(cc, FromMM(0.25)) for h in hole_obst):
                continue
            if any(s_.Collide(cc, FromMM(0.2)) for s_ in obst):
                continue
            v = pcbnew.PCB_VIA(b); v.SetPosition(pt); v.SetWidth(FromMM(VIA_D)); v.SetDrill(FromMM(VIA_DRILL))
            v.SetNet(gnd); b.Add(v); island_vias += 1
            obst.append(v.GetEffectiveShape(pcbnew.F_Cu))
            hole_obst.append(pcbnew.SHAPE_SEGMENT(pt, pt, FromMM(VIA_DRILL)))
            done_comps.add(comp[i])
            break
    if not done_comps:
        for i in todo:
            c0 = frs[i][1].BBox().GetCenter()
            print('GND island without room for a via at (%.1f, %.1f) mm' % (ToMM(c0.x), ToMM(c0.y)))
        break
fill(0.2)
b.Save(sys.argv[1])
print('island vias', island_vias)
