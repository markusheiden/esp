import pcbnew, sys
from pcbnew import FromMM, ToMM, VECTOR2I, BOX2I
path = sys.argv[1]
b = pcbnew.LoadBoard(path)
X0, Y0, X1, Y1 = 100.0, 100.0, 166.0, 138.0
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
    for size in (1.0, 0.8, 0.6):
        t.SetTextSize(VECTOR2I(FromMM(size), FromMM(size))); t.SetTextThickness(FromMM(size * 0.15))
        for ang in (0, 90):
            t.SetTextAngleDegrees(ang)
            for gap in (0.3, 0.8, 1.4):
                g = FromMM(gap)
                tb = t.GetBoundingBox(); tw, th = tb.GetWidth() // 2, tb.GetHeight() // 2
                cands = [(cx, cy - hh - g - th), (cx, cy + hh + g + th), (cx - hw - g - tw, cy), (cx + hw + g + tw, cy),
                         (cx - hw - g - tw, cy - hh - g - th), (cx + hw + g + tw, cy - hh - g - th),
                         (cx - hw - g - tw, cy + hh + g + th), (cx + hw + g + tw, cy + hh + g + th)]
                for (x, y) in cands:
                    t.SetPosition(VECTOR2I(int(x), int(y)))
                    if ok(fp, t, placed):
                        found = True; break
                if found: break
            if found: break
        if found: break
    if found:
        placed.append(t.GetBoundingBox()); moved.append(f"{fp.GetReference()}@{size}mm")
    else:
        failed.append(fp.GetReference())
        t.SetVisible(False)   # nur auf F.Fab sichtbar lassen waere besser; hier: auf Silk ausblenden
print('moved', moved); print('hidden (kein Platz)', failed)
b.Save(path)
