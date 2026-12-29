"""Place references (R1, C4, ...) on the silkscreen so that they are readable and unambiguous.

Rules:
- Text 1.0 mm high, stroke 0.15 mm (JLCPCB minimum), only 0 or 90 degrees (readable from the bottom or the right).
- Not on pads (0.2 mm clearance), not over vias, not on silkscreen lines and other texts (0.15 mm),
  not under the part's own body (F.Fab outline, covered after assembly).
- Never in the courtyard of another part: each reference stands only next to its own part.
- At most MAX_GAP from its own courtyard and directly next to it: above/below the part only if
  the text overlaps the part horizontally, left/right only with vertical overlap.
- Unambiguous: every other part is at least AMBIG farther from the text than its own part.
- References keep at least LABEL_CLR from each other so they do not run together.
- Parts with the fewest possible positions first; each takes the nearest position.
Values (100k, 10u, ...) are only on F.Fab, not on the silkscreen.
Run with KiCad's Python: place_refs.py <board.kicad_pcb> [REF ...]  (before stitch_vias.py)
With references given, only these are placed; all others stay as they are and count as obstacles (for changes to
the routed board).
"""
import sys

import pcbnew
from pcbnew import BOX2I, VECTOR2I, FromMM, ToMM

TEXT = 1.0       # mm
STROKE = 0.15    # mm
PAD_CLR = 0.2    # mm
SILK_CLR = 0.15  # mm
MAX_GAP = 1.5    # mm from its own courtyard
STEP = 0.1       # mm search grid
AMBIG = 0.2      # mm: minimum lead of the own part over any other
LABEL_CLR = 0.5  # mm between two references

path = sys.argv[1]
only = set(sys.argv[2:])
b = pcbnew.LoadBoard(path)
_e = b.GetBoardEdgesBoundingBox()  # board outline from Edge.Cuts
X0, Y0, X1, Y1 = ToMM(_e.GetLeft()), ToMM(_e.GetTop()), ToMM(_e.GetRight()), ToMM(_e.GetBottom())


def inflate(bb, d):
    r = BOX2I(bb.GetPosition(), bb.GetSize())
    r.Inflate(FromMM(d))
    return r


def tbb(t):
    """Actual outline of the text (GetBoundingBox() contains plenty of blank space)."""
    return t.GetEffectiveTextShape().BBox()


def gap(a, c):
    """Distance between two rectangles in mm (0 if they overlap)."""
    dx = max(0, max(a.GetLeft() - c.GetRight(), c.GetLeft() - a.GetRight()))
    dy = max(0, max(a.GetTop() - c.GetBottom(), c.GetTop() - a.GetBottom()))
    return ToMM(int((dx * dx + dy * dy) ** 0.5))


# Parts on the bottom side (the 18650 holder) carry no reference on the top silkscreen and are no obstacles
# for the top-side references; their reference stays hidden (F.Fab/B.Fab shows it).
for fp in b.GetFootprints():
    if fp.IsFlipped():
        fp.Reference().SetVisible(False)
        if fp.Value().GetLayer() in (pcbnew.F_SilkS, pcbnew.B_SilkS):
            fp.Value().SetLayer(pcbnew.B_Fab)
fps = {fp.GetReference(): fp for fp in b.GetFootprints() if not fp.IsFlipped()}

# JLCPCB: silkscreen lines at least 0.15 mm (the KiCad library uses 0.12 mm); first, so that the
# obstacles below have the final width
widened = 0
for fp in fps.values():
    for g in fp.GraphicalItems():
        if g.GetLayer() == pcbnew.F_SilkS and not isinstance(g, pcbnew.PCB_TEXT) and g.GetWidth() < FromMM(STROKE):
            g.SetWidth(FromMM(STROKE))
            widened += 1
        # do not print extra footprint texts (e.g. "Antenna Area" on the module)
        if isinstance(g, pcbnew.PCB_TEXT) and g.GetLayer() == pcbnew.F_SilkS:
            g.SetLayer(pcbnew.F_Fab)  # SetVisible has no effect on footprint texts
# never put values on the silkscreen
for fp in fps.values():
    if fp.Value().GetLayer() in (pcbnew.F_SilkS, pcbnew.B_SilkS):
        fp.Value().SetLayer(pcbnew.F_Fab)

obst = []  # (owner or None, rectangle)
for ref, fp in fps.items():
    fp.BuildCourtyardCaches()
    for p in fp.Pads():
        obst.append((None, inflate(p.GetBoundingBox(), PAD_CLR)))
    for g in fp.GraphicalItems():
        if g.GetLayer() == pcbnew.F_SilkS and not isinstance(g, pcbnew.PCB_TEXT):
            obst.append((None, inflate(g.GetBoundingBox(), SILK_CLR)))
# through-hole pads and holes of bottom-side parts (holder pins) also appear on top
for fp in b.GetFootprints():
    if fp.IsFlipped():
        for p in fp.Pads():
            if p.HasHole():
                obst.append((None, inflate(p.GetBoundingBox(), PAD_CLR)))
for d in b.GetDrawings():
    if d.GetLayer() == pcbnew.F_SilkS:
        obst.append((None, inflate(d.GetBoundingBox(), SILK_CLR)))
# Do not print over vias: the drill hole interrupts the text (applies to routing and locked GND vias;
# stitch_vias.py places the stitching vias only afterwards and keeps clear of the text)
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
    """The text stands directly next to its own part and is clearly closer to it than to any other."""
    c = court[ref]
    ox = min(bb.GetRight(), c.GetRight()) - max(bb.GetLeft(), c.GetLeft())   # horizontal overlap
    oy = min(bb.GetBottom(), c.GetBottom()) - max(bb.GetTop(), c.GetTop())   # vertical overlap
    need_x = min(bb.GetWidth(), c.GetWidth()) * 0.5
    need_y = min(bb.GetHeight(), c.GetHeight()) * 0.5
    if not (ox >= need_x or oy >= need_y):
        return False
    own = gap(bb, c)
    return all(gap(bb, cbb) >= own + AMBIG for other, cbb in court.items() if other != ref)


def candidates(ref):
    """All positions (distance, angle, x, y) in the vicinity, ignoring other references."""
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
                    out.append((g + (0.3 if ang else 0.0), ang, x, y))  # 0 degrees slightly preferred
                y += step
            x += step
    out.sort()
    return out


for ref, fp in fps.items():
    if only and ref not in only:
        continue
    t = fp.Reference()
    t.SetLayer(pcbnew.F_SilkS)
    t.SetVisible(True)
    t.SetTextSize(VECTOR2I(FromMM(TEXT), FromMM(TEXT)))
    t.SetTextThickness(FromMM(STROKE))
    t.SetKeepUpright(True)

cands = {ref: candidates(ref) for ref in fps if not only or ref in only}
placed, done, failed = [], [], []
if only:
    placed = [tbb(fp.Reference()) for ref, fp in fps.items() if ref not in only and fp.Reference().IsVisible()]
for ref in sorted(cands, key=lambda r: (len(cands[r]), r)):  # fewest options first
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
        t.SetVisible(False)  # no room; F.Fab still shows the reference

print('silk lines widened', widened)
print('placed', len(done), 'max gap mm', max((g for _, g in done), default=0))
print('hidden (no room)', failed)
b.Save(path)
