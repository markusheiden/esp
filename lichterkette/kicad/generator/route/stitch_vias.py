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
        if ok:
            v = pcbnew.PCB_VIA(b); v.SetPosition(pt); v.SetWidth(FromMM(VIA_D)); v.SetDrill(FromMM(VIA_DRILL))
            v.SetNet(gnd); b.Add(v); added += 1
            obst.append(v.GetEffectiveShape(pcbnew.F_Cu))
        x += step
    y += step
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
b.Save(sys.argv[1])
print('stitching vias', added)
