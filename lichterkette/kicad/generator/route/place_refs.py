"""Referenzen (R1, C4, ...) auf dem Bestueckungsdruck lesbar und eindeutig platzieren.

Regeln:
- Text 1,0 mm hoch, Strich 0,15 mm (JLCPCB-Minimum), nur 0 oder 90 Grad (lesbar von unten bzw. rechts).
- Nicht auf Pads (0,2 mm Abstand), nicht ueber Vias, nicht auf Bestueckungsdruck-Linien und anderen Texten (0,15 mm),
  nicht unter dem eigenen Bauteilkoerper (F.Fab-Umriss, nach dem Bestuecken verdeckt).
- Nie im Courtyard eines anderen Bauteils: so steht jede Referenz nur neben ihrem eigenen Bauteil.
- Hoechstens MAX_GAP vom eigenen Courtyard entfernt und direkt daneben: ueber/unter dem Bauteil nur, wenn
  sich die Schrift waagerecht mit dem Bauteil ueberdeckt, links/rechts nur bei senkrechter Ueberdeckung.
- Eindeutig: jedes andere Bauteil ist mindestens AMBIG weiter von der Schrift entfernt als das eigene.
- Referenzen untereinander mindestens LABEL_CLR Abstand, damit sie nicht zusammenlaufen.
- Bauteile mit den wenigsten moeglichen Positionen zuerst; jeweils die naechste Position.
Werte (100k, 10u, ...) stehen nur auf F.Fab, nicht auf dem Bestueckungsdruck.
Mit dem Python aus KiCad ausfuehren: place_refs.py <platine.kicad_pcb>  (vor stitch_vias.py)
"""
import sys

import pcbnew
from pcbnew import BOX2I, VECTOR2I, FromMM, ToMM

TEXT = 1.0       # mm
STROKE = 0.15    # mm
PAD_CLR = 0.2    # mm
SILK_CLR = 0.15  # mm
MAX_GAP = 1.5    # mm vom eigenen Courtyard
STEP = 0.1       # mm Suchraster
AMBIG = 0.2      # mm: Mindestvorsprung des eigenen Bauteils vor jedem anderen
LABEL_CLR = 0.5  # mm zwischen zwei Referenzen

path = sys.argv[1]
b = pcbnew.LoadBoard(path)
_e = b.GetBoardEdgesBoundingBox()  # Platinenumriss aus Edge.Cuts
X0, Y0, X1, Y1 = ToMM(_e.GetLeft()), ToMM(_e.GetTop()), ToMM(_e.GetRight()), ToMM(_e.GetBottom())


def inflate(bb, d):
    r = BOX2I(bb.GetPosition(), bb.GetSize())
    r.Inflate(FromMM(d))
    return r


def tbb(t):
    """Tatsaechlicher Umriss der Schrift (GetBoundingBox() enthaelt reichlich Leerraum)."""
    return t.GetEffectiveTextShape().BBox()


def gap(a, c):
    """Abstand zweier Rechtecke in mm (0 bei Ueberlappung)."""
    dx = max(0, max(a.GetLeft() - c.GetRight(), c.GetLeft() - a.GetRight()))
    dy = max(0, max(a.GetTop() - c.GetBottom(), c.GetTop() - a.GetBottom()))
    return ToMM(int((dx * dx + dy * dy) ** 0.5))


fps = {fp.GetReference(): fp for fp in b.GetFootprints()}

# JLCPCB: Bestueckungsdruck-Linien mindestens 0,15 mm (KiCad-Bibliothek nutzt 0,12 mm); zuerst, damit die
# Hindernisse unten die endgueltige Breite haben
widened = 0
for fp in fps.values():
    for g in fp.GraphicalItems():
        if g.GetLayer() == pcbnew.F_SilkS and not isinstance(g, pcbnew.PCB_TEXT) and g.GetWidth() < FromMM(STROKE):
            g.SetWidth(FromMM(STROKE))
            widened += 1
        # Zusatztexte der Footprints (z. B. "Antenna Area" am Modul) nicht drucken
        if isinstance(g, pcbnew.PCB_TEXT) and g.GetLayer() == pcbnew.F_SilkS:
            g.SetLayer(pcbnew.F_Fab)  # SetVisible greift bei Footprint-Texten nicht
# Werte nie auf den Bestueckungsdruck
for fp in fps.values():
    if fp.Value().GetLayer() in (pcbnew.F_SilkS, pcbnew.B_SilkS):
        fp.Value().SetLayer(pcbnew.F_Fab)

obst = []  # (owner oder None, Rechteck)
for ref, fp in fps.items():
    fp.BuildCourtyardCaches()
    for p in fp.Pads():
        obst.append((None, inflate(p.GetBoundingBox(), PAD_CLR)))
    for g in fp.GraphicalItems():
        if g.GetLayer() == pcbnew.F_SilkS and not isinstance(g, pcbnew.PCB_TEXT):
            obst.append((None, inflate(g.GetBoundingBox(), SILK_CLR)))
for d in b.GetDrawings():
    if d.GetLayer() == pcbnew.F_SilkS:
        obst.append((None, inflate(d.GetBoundingBox(), SILK_CLR)))
# Nicht ueber Vias drucken: das Bohrloch unterbricht die Schrift (gilt fuer Routing- und gesperrte GND-Vias;
# die Stitching-Vias setzt stitch_vias.py erst danach und haelt dabei Abstand zur Schrift)
for v in b.GetTracks():
    if v.GetClass() == "PCB_VIA":
        obst.append((None, inflate(v.GetBoundingBox(), SILK_CLR)))

court, body = {}, {}
for ref, fp in fps.items():
    cy = fp.GetCourtyard(pcbnew.F_CrtYd)
    court[ref] = cy.BBox() if cy.OutlineCount() else fp.GetBoundingBox(False)
    fab = [g.GetBoundingBox() for g in fp.GraphicalItems()
           if g.GetLayer() == pcbnew.F_Fab and not isinstance(g, pcbnew.PCB_TEXT)]
    if fab:
        bb = BOX2I(fab[0].GetPosition(), fab[0].GetSize())
        for x in fab[1:]:
            bb.Merge(x)
        body[ref] = bb
    else:
        body[ref] = court[ref]


def valid(ref, bb, placed):
    if ToMM(bb.GetLeft()) < X0 + 0.3 or ToMM(bb.GetRight()) > X1 - 0.3 or \
            ToMM(bb.GetTop()) < Y0 + 0.3 or ToMM(bb.GetBottom()) > Y1 - 0.3:
        return False
    if body[ref].Intersects(bb):
        return False
    for other, cbb in court.items():
        if other != ref and cbb.Intersects(bb):
            return False
    for _, o in obst:
        if o.Intersects(bb):
            return False
    for o in placed:
        if inflate(o, LABEL_CLR).Intersects(bb):
            return False
    return True


def associated(ref, bb):
    """Schrift steht direkt neben dem eigenen Bauteil und ist ihm eindeutig naeher als jedem anderen."""
    c = court[ref]
    ox = min(bb.GetRight(), c.GetRight()) - max(bb.GetLeft(), c.GetLeft())   # waagerechte Ueberdeckung
    oy = min(bb.GetBottom(), c.GetBottom()) - max(bb.GetTop(), c.GetTop())   # senkrechte Ueberdeckung
    need_x = min(bb.GetWidth(), c.GetWidth()) * 0.5
    need_y = min(bb.GetHeight(), c.GetHeight()) * 0.5
    if not (ox >= need_x or oy >= need_y):
        return False
    own = gap(bb, c)
    return all(gap(bb, cbb) >= own + AMBIG for other, cbb in court.items() if other != ref)


def candidates(ref):
    """Alle Positionen (Abstand, Winkel, x, y) im Umkreis, ohne Beruecksichtigung anderer Referenzen."""
    t = fps[ref].Reference()
    c = court[ref]
    out = []
    span = FromMM(MAX_GAP + 2.5)
    step = FromMM(STEP)
    for ang in (0, 90):
        t.SetTextAngleDegrees(ang)
        x = c.GetLeft() - span
        while x <= c.GetRight() + span:
            y = c.GetTop() - span
            while y <= c.GetBottom() + span:
                t.SetPosition(VECTOR2I(x, y))
                bb = tbb(t)
                g = gap(bb, c)
                if g <= MAX_GAP and valid(ref, bb, []) and associated(ref, bb):
                    out.append((g + (0.3 if ang else 0.0), ang, x, y))  # 0 Grad leicht bevorzugt
                y += step
            x += step
    out.sort()
    return out


for fp in fps.values():
    t = fp.Reference()
    t.SetLayer(pcbnew.F_SilkS)
    t.SetVisible(True)
    t.SetTextSize(VECTOR2I(FromMM(TEXT), FromMM(TEXT)))
    t.SetTextThickness(FromMM(STROKE))
    t.SetKeepUpright(True)

cands = {ref: candidates(ref) for ref in fps}
placed, done, failed = [], [], []
for ref in sorted(fps, key=lambda r: (len(cands[r]), r)):  # wenigste Moeglichkeiten zuerst
    t = fps[ref].Reference()
    for g, ang, x, y in cands[ref]:
        t.SetTextAngleDegrees(ang)
        t.SetPosition(VECTOR2I(x, y))
        bb = tbb(t)
        if valid(ref, bb, placed):
            placed.append(bb)
            done.append((ref, round(g, 2)))
            break
    else:
        failed.append(ref)
        t.SetVisible(False)  # kein Platz; F.Fab zeigt die Referenz weiterhin

print('silk lines widened', widened)
print('placed', len(done), 'max gap mm', max((g for _, g in done), default=0))
print('hidden (kein Platz)', failed)
b.Save(path)
