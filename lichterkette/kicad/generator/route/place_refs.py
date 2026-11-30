import pcbnew, sys
from pcbnew import FromMM, ToMM, VECTOR2I, BOX2I
path = sys.argv[1]
b = pcbnew.LoadBoard(path)
_e = b.GetBoardEdgesBoundingBox()  # Platinenumriss aus Edge.Cuts
X0, Y0, X1, Y1 = ToMM(_e.GetLeft()), ToMM(_e.GetTop()), ToMM(_e.GetRight()), ToMM(_e.GetBottom())
CLR = FromMM(0.2)
def box(item): 
    bb = item.GetBoundingBox(); return bb
def inflate(bb, d):
    r = BOX2I(bb.GetPosition(), bb.GetSize()); r.Inflate(d); return r
fixed = []  # (owner_ref, box)
for fp in b.GetFootprints():
    for p in fp.Pads():
        fixed.append((None, inflate(p.GetBoundingBox(), CLR)))   # kein Text auf Pads, auch nicht auf eigenen
    for g in fp.GraphicalItems():
        if g.GetLayer() == pcbnew.F_SilkS and g.GetClass() != 'PCB_FIELD' and not isinstance(g, pcbnew.PCB_TEXT):
            fixed.append((fp.GetReference(), inflate(g.GetBoundingBox(), CLR)))
for d in b.GetDrawings():
    if d.GetLayer() == pcbnew.F_SilkS:
        fixed.append(('board', inflate(d.GetBoundingBox(), CLR)))
refs = {fp.GetReference(): fp for fp in b.GetFootprints()}
def ok(fp, t, placed):
    bb = t.GetBoundingBox()
    if ToMM(bb.GetLeft()) < X0 + 0.3 or ToMM(bb.GetRight()) > X1 - 0.3 or ToMM(bb.GetTop()) < Y0 + 0.3 or ToMM(bb.GetBottom()) > Y1 - 0.3:
        return False
    for owner, o in fixed:
        if o.Intersects(bb): return False
    for o in placed:
        if inflate(o, CLR).Intersects(bb): return False
    return True
placed = []
moved = []; failed = []
# erst alle Texte pruefen, die schon passen (behalten), dann die anderen umsetzen
order = sorted(refs.values(), key=lambda f: f.GetReference())
pending = []
for fp in order:
    t = fp.Reference()
    if not t.IsVisible() or t.GetLayer() != pcbnew.F_SilkS: continue
    others = [p for p in placed]
    if ok(fp, t, others): placed.append(t.GetBoundingBox())
    else: pending.append(fp)
for fp in pending:
    t = fp.Reference()
    c = fp.GetBoundingBox(False)  # ohne Texte
    cx, cy = c.GetCenter().x, c.GetCenter().y
    hw, hh = c.GetWidth() // 2, c.GetHeight() // 2
    found = False
    # Kandidaten auf einem 0,25-mm-Raster bis 6 mm um das Bauteil, naechste zuerst
    step, rmax = FromMM(0.25), FromMM(6.0)
    n = int(rmax // step)
    offs = sorted(((i * step, j * step) for i in range(-n, n + 1) for j in range(-n, n + 1)),
                  key=lambda o: o[0] * o[0] + o[1] * o[1])
    for size in (1.0,):  # JLCPCB: Text mindestens 1,0 mm hoch, Strich 0,15 mm
        t.SetTextSize(VECTOR2I(FromMM(size), FromMM(size))); t.SetTextThickness(FromMM(size * 0.15))
        best = None
        for ang in (0, 90):
            t.SetTextAngleDegrees(ang)
            for dx, dy in offs:
                if best is not None and dx * dx + dy * dy >= best[0]:
                    break
                t.SetPosition(VECTOR2I(int(cx + dx), int(cy + dy)))
                if ok(fp, t, placed):
                    best = (dx * dx + dy * dy, ang, int(cx + dx), int(cy + dy))
                    break
        if best:
            t.SetTextAngleDegrees(best[1]); t.SetPosition(VECTOR2I(best[2], best[3]))
            found = True
            break
    if found:
        placed.append(t.GetBoundingBox()); moved.append(f"{fp.GetReference()}@{size}mm")
    else:
        failed.append(fp.GetReference())
        t.SetVisible(False)   # kein Platz auf dem Bestueckungsdruck; F.Fab zeigt die Referenz weiterhin
# JLCPCB: Bestueckungsdruck-Linien mindestens 0,15 mm (KiCad-Bibliothek nutzt 0,12 mm)
widened = 0
for fp in b.GetFootprints():
    for g in fp.GraphicalItems():
        if g.GetLayer() == pcbnew.F_SilkS and not isinstance(g, pcbnew.PCB_TEXT) and g.GetWidth() < FromMM(0.15):
            g.SetWidth(FromMM(0.15)); widened += 1
print('silk lines widened', widened)
print('moved', moved); print('hidden (kein Platz)', failed)
b.Save(path)
