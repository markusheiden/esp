import pcbnew
from pcbnew import VECTOR2I, FromMM, ToMM
import sys
b = pcbnew.LoadBoard(sys.argv[1])
gnd = b.FindNet('/GND')
_e = b.GetBoardEdgesBoundingBox()  # Platinenumriss aus Edge.Cuts
X0, Y0, W, H = ToMM(_e.GetLeft()), ToMM(_e.GetTop()), ToMM(_e.GetWidth()), ToMM(_e.GetHeight())
VIA_D, VIA_DRILL, CLR, EDGE = 0.6, 0.3, 0.3, 1.0
# Hindernisse: alle Kupferobjekte, die nicht GND sind, auf beiden Lagen
obst = []
for fp in b.GetFootprints():
    for p in fp.Pads():
        if p.GetNetname() != '/GND':
            obst.append(p.GetEffectiveShape(pcbnew.F_Cu if p.IsOnLayer(pcbnew.F_Cu) else pcbnew.B_Cu))
        else:
            obst.append(p.GetEffectiveShape(pcbnew.F_Cu if p.IsOnLayer(pcbnew.F_Cu) else pcbnew.B_Cu))  # kein Via in GND-Pads
for t in b.GetTracks():
    obst.append(t.GetEffectiveShape(t.GetLayer() if t.GetClass() == 'PCB_TRACK' else pcbnew.F_Cu))
# Sperrflaechen (Antenne): Polygone
keep = [z for z in b.Zones() if z.GetIsRuleArea()]
# Courtyards: keine Vias unter Bauteilen (Bestueckung)
for fp in b.GetFootprints():
    fp.BuildCourtyardCaches()
# U1 ausgenommen: GND-Vias unter dem Modul empfiehlt Espressif
cy = [fp.GetCourtyard(pcbnew.F_CrtYd) for fp in b.GetFootprints() if fp.GetReference() != 'U1']
# Kein Via unter Bestueckungsdruck (Referenzen, Texte, Bauteilumrisse): das Loch unterbricht den Druck.
# Deshalb nach place_refs.py ausfuehren.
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
        # Via samt Radius und Abstand ausserhalb der Sperrflaechen (Antenne)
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
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
print('stitching vias', added)

# GND-Inseln: Flaechenstuecke ohne Via/THT-Pad haengen nur ueber SMD-Pads oder gar nicht am Rest (die breiten
# Versorgungsbahnen schneiden sie ab). Geprueft wird mit 0,5 mm Mindestbreite, damit auch Stuecke erfasst werden,
# die nur ueber einen schmalen Steg verbunden sind. Jedes solche Stueck bekommt ein Via an einer Stelle, die auf
# beiden Lagen ganz in der GND-Flaeche liegt (damit automatisch Abstand zu allem Fremden), nicht unter Druck.
NECK = 0.5
gzones = [z for z in b.Zones() if not z.GetIsRuleArea() and z.GetNetname() == '/GND']
LAYERS = (pcbnew.F_Cu, pcbnew.B_Cu)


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


def anchors():
    pts = [v.GetPosition() for v in b.GetTracks() if v.GetClass() == 'PCB_VIA' and v.GetNetname() == '/GND']
    pts += [p.GetPosition() for fp in b.GetFootprints() for p in fp.Pads()
            if p.GetNetname() == '/GND' and p.HasHole()]
    return pts


def inside(chain, pt, r):
    """Kreis um pt mit Radius r liegt ganz im Flaechenstueck."""
    rr = FromMM(r)
    return all(chain.PointInside(VECTOR2I(pt.x + int(rr * cx), pt.y + int(rr * cy_)))
               for cx, cy_ in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1), (.7, .7), (-.7, .7), (.7, -.7), (-.7, -.7)))


hole_obst = [p.GetEffectiveHoleShape() for fp in b.GetFootprints() for p in fp.Pads() if p.HasHole()]
island_vias = 0
for _ in range(6):
    fill(NECK)
    pts = anchors()
    todo = [(L, ch) for L in LAYERS for ch in frags(L) if not any(ch.PointInside(q) for q in pts)]
    if not todo:
        break
    for L, ch in todo:
        other = frags(pcbnew.B_Cu if L == pcbnew.F_Cu else pcbnew.F_Cu)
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
            if any(s.Collide(cc, FromMM(0.2)) for s in obst):
                continue
            v = pcbnew.PCB_VIA(b); v.SetPosition(pt); v.SetWidth(FromMM(VIA_D)); v.SetDrill(FromMM(VIA_DRILL))
            v.SetNet(gnd); b.Add(v); island_vias += 1
            obst.append(v.GetEffectiveShape(pcbnew.F_Cu))
            hole_obst.append(pcbnew.SHAPE_CIRCLE(pt, FromMM(VIA_DRILL / 2)))
            break
        else:
            print('GND-Insel ohne Platz fuer ein Via bei (%.1f, %.1f) mm' % (ToMM(c0.x), ToMM(c0.y)))
fill(0.2)
b.Save(sys.argv[1])
print('island vias', island_vias)
