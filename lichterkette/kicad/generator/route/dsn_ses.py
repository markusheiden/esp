"""Specctra-Export/-Import fuer Freerouting und Nacharbeit nach dem Routen.

Mit dem Python aus KiCad ausfuehren, z. B.
  PY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
  $PY dsn_ses.py prepare lichterkette.kicad_pcb          # gesperrte thermische und GND-Vias, Pin-EP-Bahn
  $PY place_refs.py lichterkette.kicad_pcb               # Referenzen (meiden Pads, Vias, Druck)
  $PY dsn_ses.py export lichterkette.kicad_pcb lichterkette.dsn   # + Sperren: Rand, Vias unter Druck
  java -Djava.awt.headless=true -jar freerouting-2.6.0.jar --gui.enabled=false -de lichterkette.dsn \
       -do lichterkette.ses -mp 200 -mt 1 --router.neck_width_um=200
  (neck_width_um=200: Freerouting verjuengt sonst bis 0,15 mm, unter der DRC-Mindestbreite)
  $PY dsn_ses.py import lichterkette.kicad_pcb lichterkette.ses netlist.net
  (netlist.net: kicad-cli sch export netlist -o netlist.net lichterkette.kicad_sch)
  $PY stitch_vias.py lichterkette.kicad_pcb              # Stitching-Vias ausserhalb des Drucks
"""
import re
import sys

import pcbnew


EDGE_CLEARANCE = 0.5  # wie "Kupfer zum Rand" in den Projektregeln; Freerouting kennt die Regel nicht


def edge_keepouts(b):
    """Sperrstreifen fuer Leiterbahnen/Vias entlang des Platinenrands (nur fuer den DSN-Export)."""
    e = b.GetBoardEdgesBoundingBox()
    x0, y0, x1, y1 = e.GetLeft(), e.GetTop(), e.GetRight(), e.GetBottom()
    d = pcbnew.FromMM(EDGE_CLEARANCE)
    for (ax, ay, bx, by) in ((x0, y0, x1, y0 + d), (x0, y1 - d, x1, y1), (x0, y0, x0 + d, y1), (x1 - d, y0, x1, y1)):
        z = pcbnew.ZONE(b)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowTracks(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowZoneFills(False)
        z.SetDoNotAllowFootprints(False)
        z.SetLayerSet(pcbnew.LSET.AllCuMask())
        o = z.Outline()
        o.NewOutline()
        for px, py in ((ax, ay), (bx, ay), (bx, by), (ax, by)):
            o.Append(px, py)
        b.Add(z)


def thermal_vias(b):
    """Thermische Vias im Exposed Pad des Lade-ICs MCP73833 (U2, Pad 11): Waerme in die GND-Flaeche unten.
    Vor dem Routen setzen (gesperrt), damit Freerouting auf B.Cu nicht unter dem Pad durchlaeuft."""
    ep = [p for p in b.FindFootprintByReference("U2").Pads() if p.GetNumber() == "11"][0]
    c = ep.GetPosition()
    for t in list(b.GetTracks()):  # bei erneutem Export nicht doppelt setzen
        if t.GetClass() == "PCB_VIA" and ep.GetBoundingBox().Contains(t.GetPosition()):
            b.Remove(t)
    for dx in (-0.45, 0.45):  # Pad 1,58 x 2,35 mm
        for dy in (-0.8, 0.0, 0.8):
            v = pcbnew.PCB_VIA(b)
            v.SetPosition(pcbnew.VECTOR2I(c.x + pcbnew.FromMM(dx), c.y + pcbnew.FromMM(dy)))
            v.SetWidth(pcbnew.FromMM(0.6))  # Restring 0,15 mm
            v.SetDrill(pcbnew.FromMM(0.3))
            v.SetNet(ep.GetNet())
            v.SetLocked(True)
            b.Add(v)


# GND-Vias direkt an Masseanschluessen (Boost-Schleife, LDO, Akku-Rueckstrom): (Bauteil, Pad, dx, dy in mm). Verbinden Pin/Pad auf kurzem Weg mit der GND-Flaeche auf B.Cu.
# U5: GND-Pin des LDO in der Ecke oben links haengt sonst nur ueber einen schmalen Steg an der Flaeche
# Q1 Pins 6/7 (S2 = Pack-Minus): Akku-Rueckstrom bis ca. 1 A, zwei Vias direkt hinter den Pins
# R10 (und R9 daneben): GND-Pads liegen in einer Tasche zwischen VBAT und der Boost-Zelle, sonst eine Insel
GND_VIAS = [("U4", "4", 0.8, 0.6), ("C4", "2", 0.0, 1.15), ("C5", "2", 1.0, 0.0), ("C12", "2", 1.0, 0.0),
            ("U5", "2", -1.0, 0.0), ("Q1", "6", 1.33, 0.15), ("Q1", "7", 1.34, -0.16), ("R10", "2", 0.0, 1.0)]


def gnd_vias(b):
    for ref, num, dx, dy in GND_VIAS:  # Versatz des Vias vom Padmittelpunkt in mm
        fp = b.FindFootprintByReference(ref)
        pad = [p for p in fp.Pads() if p.GetNumber() == num][0]
        p0 = pad.GetPosition()
        pos = pcbnew.VECTOR2I(p0.x + pcbnew.FromMM(dx), p0.y + pcbnew.FromMM(dy))
        for t in list(b.GetTracks()):  # bei erneutem Export nicht doppelt setzen
            if t.GetClass() == "PCB_VIA" and (t.GetPosition() - pos).EuclideanNorm() < pcbnew.FromMM(0.05):
                b.Remove(t)
        v = pcbnew.PCB_VIA(b)
        v.SetPosition(pos)
        v.SetWidth(pcbnew.FromMM(0.6))
        v.SetDrill(pcbnew.FromMM(0.3))
        v.SetNet(pad.GetNet())
        v.SetLocked(True)
        b.Add(v)


def silk_via_keepouts(b):
    """Keine Vias unter Bestueckungsdruck-Linien und Platinentexten (das Loch unterbricht den Druck).
    Nur im Speicher fuer den DSN-Export; Leiterbahnen duerfen dort weiter laufen."""
    d = pcbnew.FromMM(0.3 + 0.15)  # Via-Radius + Abstand
    items = [g for fp in b.GetFootprints() for g in fp.GraphicalItems()
             if g.GetLayer() == pcbnew.F_SilkS and not isinstance(g, pcbnew.PCB_TEXT)]
    items += [g for g in b.GetDrawings() if g.GetLayer() == pcbnew.F_SilkS]
    # Referenzen stehen schon (place_refs.py laeuft vor dem Export)
    items += [fp.Reference() for fp in b.GetFootprints()
              if fp.Reference().IsVisible() and fp.Reference().GetLayer() == pcbnew.F_SilkS]
    for g in items:
        bb = g.GetBoundingBox()
        if isinstance(g, (pcbnew.PCB_TEXT, pcbnew.PCB_FIELD)):
            bb = g.GetEffectiveTextShape().BBox()
        bb.Inflate(d)
        z = pcbnew.ZONE(b)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowTracks(False)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowZoneFills(False)
        z.SetDoNotAllowFootprints(False)
        z.SetLayerSet(pcbnew.LSET.AllCuMask())
        o = z.Outline()
        o.NewOutline()
        for px, py in ((bb.GetLeft(), bb.GetTop()), (bb.GetRight(), bb.GetTop()),
                       (bb.GetRight(), bb.GetBottom()), (bb.GetLeft(), bb.GetBottom())):
            o.Append(px, py)
        b.Add(z)


# Pin direkt mit dem Thermal-Pad desselben Netzes verbinden (Bauteil, Pin, Thermal-Pad, Breite in mm):
# U2 VSS (Pin 5) haengt sonst nur ueber einen schmalen Flaechensteg an GND
PAD_TIES = [("U2", "5", "11", 0.25)]


def pad_ties(b):
    for ref, num, ep, width in PAD_TIES:
        fp = b.FindFootprintByReference(ref)
        pads = {p.GetNumber(): p for p in fp.Pads()}
        a, e = pads[num], pads[ep]
        assert a.GetNetCode() == e.GetNetCode()
        p0, bb = a.GetPosition(), e.GetBoundingBox()
        # waagerecht bzw. senkrecht vom Pin bis 0,3 mm in das Thermal-Pad hinein
        if bb.GetTop() <= p0.y <= bb.GetBottom():
            x = bb.GetLeft() + pcbnew.FromMM(0.3) if p0.x < bb.GetLeft() else bb.GetRight() - pcbnew.FromMM(0.3)
            end = pcbnew.VECTOR2I(x, p0.y)
        else:
            y = bb.GetTop() + pcbnew.FromMM(0.3) if p0.y < bb.GetTop() else bb.GetBottom() - pcbnew.FromMM(0.3)
            end = pcbnew.VECTOR2I(p0.x, y)
        for t in list(b.GetTracks()):  # bei erneutem Lauf nicht doppelt setzen
            if t.GetClass() == "PCB_TRACK" and t.GetStart() == p0 and t.GetEnd() == end:
                b.Remove(t)
        t = pcbnew.PCB_TRACK(b)
        t.SetLayer(a.GetPrincipalLayer())
        t.SetNet(a.GetNet())
        t.SetWidth(pcbnew.FromMM(width))
        t.SetStart(p0)
        t.SetEnd(end)
        t.SetLocked(True)
        b.Add(t)


# Feste GND-Bahnen (gesperrt, 0,4 mm): (Bauteil, Pad) -> (Bauteil, Pad) oder -> Versatz (dx, dy) zum GND-Via
# R9/R10: GND-Pads liegen in einer kleinen Tasche zwischen VBAT und Boost-Zelle; die Flaeche allein ist dort zu schmal
GND_TIES = [(("R9", "2"), ("R10", "2")), (("R10", "2"), (0.0, 1.0))]


def gnd_ties(b):
    def pad(ref, num):
        return [p for p in b.FindFootprintByReference(ref).Pads() if p.GetNumber() == num][0]
    for (r1, n1), dst in GND_TIES:
        a = pad(r1, n1)
        p0 = a.GetPosition()
        if isinstance(dst[0], str):
            p1 = pad(*dst).GetPosition()
        else:
            p1 = pcbnew.VECTOR2I(p0.x + pcbnew.FromMM(dst[0]), p0.y + pcbnew.FromMM(dst[1]))
        for t in list(b.GetTracks()):
            if t.GetClass() == "PCB_TRACK" and t.GetStart() == p0 and t.GetEnd() == p1:
                b.Remove(t)
        t = pcbnew.PCB_TRACK(b)
        t.SetLayer(pcbnew.F_Cu); t.SetNet(a.GetNet()); t.SetWidth(pcbnew.FromMM(0.4))
        t.SetStart(p0); t.SetEnd(p1); t.SetLocked(True)
        b.Add(t)


def prepare(pcb):
    """Gesperrte thermische und GND-Vias sowie Pin-Thermal-Pad-Verbindungen setzen; danach place_refs.py, dann export."""
    b = pcbnew.LoadBoard(pcb)
    thermal_vias(b)
    gnd_vias(b)
    pad_ties(b)
    gnd_ties(b)
    b.Save(pcb)


def export(pcb, dsn):
    b = pcbnew.LoadBoard(pcb)
    edge_keepouts(b)  # nur im Speicher, die Platinendatei bleibt unveraendert
    silk_via_keepouts(b)  # ebenfalls nur im Speicher
    assert pcbnew.ExportSpecctraDSN(b, dsn)


class Fit:
    """Prueft, ob eine Bahn mit einer bestimmten Breite noch Abstand zu allem Fremden haelt (Pads, Bahnen, Vias
    anderer Netze, Platinenrand, Sperrflaechen fuer Leiterbahnen)."""

    def __init__(self, b, clearance):
        self.c = pcbnew.FromMM(clearance)
        self.copper = []  # (Netz, Lage, Form) aller Pads
        for fp in b.GetFootprints():
            for p in fp.Pads():
                for L in (pcbnew.F_Cu, pcbnew.B_Cu):
                    if p.IsOnLayer(L):
                        self.copper.append((p.GetNetCode(), L, p.GetEffectiveShape(L)))
        self.b = b
        e = b.GetBoardEdgesBoundingBox()
        e.Inflate(-pcbnew.FromMM(EDGE_CLEARANCE))
        self.inner = e
        self.keepouts = [z for z in b.Zones() if z.GetIsRuleArea() and z.GetDoNotAllowTracks()]

    def ok(self, t):
        L, c = t.GetLayer(), self.c
        shape = t.GetEffectiveShape(L)
        bb = t.GetBoundingBox()
        if not self.inner.Contains(bb):
            return False
        for z in self.keepouts:
            if z.IsOnLayer(L) and z.GetEffectiveShape(L).Collide(shape, 0):
                return False
        if any(n != t.GetNetCode() and lay == L and shape.Collide(o, c) for n, lay, o in self.copper):
            return False
        for o in self.b.GetTracks():
            if o is t or o.GetNetCode() == t.GetNetCode():
                continue
            if (o.GetClass() == "PCB_VIA" or o.GetLayer() == L) and shape.Collide(o.GetEffectiveShape(L), c):
                return False
        return True


def widen_necks(b, width, clearance, netclass=None):
    """Bahnen schmaler als width auf width verbreitern, wo danach noch clearance zu allen fremden Netzen bleibt
    (optional nur fuer Netze der Netzklasse netclass)."""
    w = pcbnew.FromMM(width)
    fit = Fit(b, clearance)
    widened = kept = 0
    for t in list(b.GetTracks()):
        if t.GetClass() != "PCB_TRACK" or t.GetWidth() >= w:
            continue
        if netclass and t.GetNetClassName() != netclass:
            continue
        old_w = t.GetWidth()
        t.SetWidth(w)
        if fit.ok(t):
            widened += 1
        else:
            t.SetWidth(old_w)
            kept += 1
    print("necks widened", widened, "kept", kept)


def widen_power(b, widths=(0.6, 0.5, 0.4, 0.3), piece=0.4, clearance=0.2):
    """Verjuengte Versorgungsbahnen (Netzklasse Power) abschnittsweise so breit wie moeglich machen: lange Bahnen
    in kurze Stuecke teilen, jedes Stueck einzeln verbreitern und gleich breite Nachbarstuecke wieder vereinen.
    So bleibt eine Bahn nur dort schmal, wo wirklich ein Hindernis ist (z. B. ein Pad am Ende), statt auf
    ganzer Laenge."""
    fit = Fit(b, clearance)
    full = pcbnew.FromMM(widths[0])
    groups = []
    for t in list(b.GetTracks()):
        if t.GetClass() != "PCB_TRACK" or t.GetNetClassName() != "Power" or t.GetWidth() >= full:
            continue
        s, e = t.GetStart(), t.GetEnd()
        n = max(1, int(pcbnew.ToMM(t.GetLength()) / piece))
        pts = [pcbnew.VECTOR2I(s.x + (e.x - s.x) * i // n, s.y + (e.y - s.y) * i // n) for i in range(n + 1)]
        segs = [t]
        t.SetEnd(pts[1])
        for i in range(1, n):
            u = pcbnew.PCB_TRACK(b)
            u.SetLayer(t.GetLayer()); u.SetNet(t.GetNet()); u.SetWidth(t.GetWidth())
            u.SetStart(pts[i]); u.SetEnd(pts[i + 1])
            b.Add(u)
            segs.append(u)
        groups.append(segs)
    for segs in groups:
        for u in segs:
            old = u.GetWidth()
            for w in widths:
                if pcbnew.FromMM(w) <= old:
                    break
                u.SetWidth(pcbnew.FromMM(w))
                if fit.ok(u):
                    break
                u.SetWidth(old)
    # gleich breite, aufeinanderfolgende Stuecke wieder zu einer Bahn zusammenfassen
    pieces = 0
    for segs in groups:
        run = segs[0]
        for u in segs[1:]:
            if u.GetWidth() == run.GetWidth():
                run.SetEnd(u.GetEnd())
                b.Remove(u)
            else:
                run = u
                pieces += 1
    print("power tracks", len(groups), "width steps", pieces)


def import_(pcb, ses, netlist):
    b = pcbnew.LoadBoard(pcb)
    assert pcbnew.ImportSpecctraSES(b, ses)
    # Freerouting verjuengt Leiterbahnen zwischen engen Pads (z. B. CC2 am USB-C auf 0,125 mm).
    # Auf die Signalbreite (0,25 mm) bringen, aber nur, wo danach noch 0,2 mm Abstand zu allen anderen
    # Netzen bleiben (sonst bleibt die Verjuengung, mindestens 0,2 mm laut Projektregeln).
    # Versorgungsnetze (Netzklasse Power, 0,6 mm) moeglichst breit: Freerouting verjuengt sie in engen Kanaelen
    # bis auf die Halsbreite; stufenweise zurueck auf 0,6 / 0,5 / 0,4 / 0,3 mm, soweit der Abstand reicht
    widen_power(b)
    widen_necks(b, 0.25, 0.2)
    widen_necks(b, 0.2, 0.2)  # wo 0,25 mm nicht passt, wenigstens die Mindestbreite 0,2 mm
    # Uebrige duenne GND-Bahnen (< 0,2 mm) entfernen: GND laeuft ueber die Flaechen auf beiden Lagen.
    # Ob danach alles verbunden bleibt, prueft der DRC (unverbunden) und der Hals-Test (Zonen-Mindestbreite).
    thin = [t for t in b.GetTracks() if t.GetClass() == "PCB_TRACK" and t.GetNetname() == "/GND"
            and t.GetWidth() < pcbnew.FromMM(0.2)]
    for t in thin:
        b.Remove(t)
    print("thin GND tracks removed", len(thin))
    # GND-Flaechen ohne Thermal-Stege anbinden (Reflow bei JLCPCB), sonst DRC starved_thermal
    for z in b.Zones():
        if not z.GetIsRuleArea() and z.GetNetname() == "/GND":
            z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
    # Netze "unconnected-(...)" fuer offene Pins wie bei F8, sonst meldet die Paritaetspruefung net_conflict
    txt = open(netlist).read()
    for block in re.split(r"\(net\s*\(code", txt)[1:]:
        m = re.search(r'\(name "(unconnected-[^"]+)"\)', block)
        if not m:
            continue
        ni = b.FindNet(m.group(1))
        if ni is None:
            ni = pcbnew.NETINFO_ITEM(b, m.group(1))
            b.Add(ni)
        for ref, pin in re.findall(r'\(node\s*\(ref "([^"]+)"\)\s*\(pin "([^"]+)"', block):
            for pad in b.FindFootprintByReference(ref).Pads():
                if pad.GetNumber() == pin and pad.GetNetCode() == 0:
                    pad.SetNet(ni)
    # Die beiden Haltelaschen (MP) von J2/J3 teilen sich ein Netz: kurz verbinden
    for ref in ("J2", "J3"):
        mp = [p for p in b.FindFootprintByReference(ref).Pads() if p.GetNumber() == "MP"]
        t = pcbnew.PCB_TRACK(b)
        t.SetStart(mp[0].GetPosition())
        t.SetEnd(mp[1].GetPosition())
        t.SetWidth(pcbnew.FromMM(0.4))
        t.SetLayer(pcbnew.F_Cu)
        t.SetNet(mp[0].GetNet())
        b.Add(t)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    b.Save(pcb)


if __name__ == "__main__":
    if sys.argv[1] == "prepare":
        prepare(sys.argv[2])
    elif sys.argv[1] == "export":
        export(sys.argv[2], sys.argv[3])
    else:
        import_(sys.argv[2], sys.argv[3], sys.argv[4])
