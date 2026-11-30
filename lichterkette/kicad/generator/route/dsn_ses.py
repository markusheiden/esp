"""Specctra-Export/-Import fuer Freerouting und Nacharbeit nach dem Routen.

Mit dem Python aus KiCad ausfuehren, z. B.
  PY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
  $PY dsn_ses.py prepare lichterkette.kicad_pcb          # gesperrte thermische und GND-Vias
  $PY place_refs.py lichterkette.kicad_pcb               # Referenzen (meiden Pads, Vias, Druck)
  $PY dsn_ses.py export lichterkette.kicad_pcb lichterkette.dsn   # + Sperren: Rand, Vias unter Druck
  java -jar freerouting-2.6.0.jar --gui.enabled=false -de lichterkette.dsn -do lichterkette.ses -mp 100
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
    """Thermische Vias im Exposed Pad des TP4056 (U2, Pad 9): Waerme in die GND-Flaeche unten.
    Vor dem Routen setzen (gesperrt), damit Freerouting auf B.Cu nicht unter dem Pad durchlaeuft."""
    ep = [p for p in b.FindFootprintByReference("U2").Pads() if p.GetNumber() == "9"][0]
    c = ep.GetPosition()
    for t in list(b.GetTracks()):  # bei erneutem Export nicht doppelt setzen
        if t.GetClass() == "PCB_VIA" and ep.GetBoundingBox().Contains(t.GetPosition()):
            b.Remove(t)
    for dx in (-0.6, 0.6):
        for dy in (-1.0, 0.0, 1.0):
            v = pcbnew.PCB_VIA(b)
            v.SetPosition(pcbnew.VECTOR2I(c.x + pcbnew.FromMM(dx), c.y + pcbnew.FromMM(dy)))
            v.SetWidth(pcbnew.FromMM(0.6))  # Restring 0,15 mm
            v.SetDrill(pcbnew.FromMM(0.3))
            v.SetNet(ep.GetNet())
            v.SetLocked(True)
            b.Add(v)


# GND-Vias direkt an Masseanschluessen (Boost-Schleife, LDO): (Bauteil, Pad, Abstand vom Padmittelpunkt
# in mm, vom Bauteilmittelpunkt weg). Verbinden Pin/Pad auf kurzem Weg mit der GND-Flaeche auf B.Cu.
# U5: GND-Pin des LDO in der Ecke oben links haengt sonst nur ueber einen schmalen Steg an der Flaeche
# Q1 Pins 6/7 (S2 = Pack-Minus): Akku-Rueckstrom bis ca. 1 A, zwei Vias direkt hinter den Pins
GND_VIAS = [("U4", "2", 1.25), ("C5", "2", 1.0), ("C4", "2", 1.2), ("U5", "2", 1.0), ("Q1", "6", 1.35), ("Q1", "7", 1.35)]


def gnd_vias(b):
    for ref, num, dist in GND_VIAS:
        fp = b.FindFootprintByReference(ref)
        pad = [p for p in fp.Pads() if p.GetNumber() == num][0]
        c, p0 = fp.GetPosition(), pad.GetPosition()
        dx, dy = p0.x - c.x, p0.y - c.y
        n = (dx * dx + dy * dy) ** 0.5
        pos = pcbnew.VECTOR2I(int(p0.x + dx / n * pcbnew.FromMM(dist)), int(p0.y + dy / n * pcbnew.FromMM(dist)))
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


def prepare(pcb):
    """Gesperrte thermische und GND-Vias setzen; danach place_refs.py, dann export."""
    b = pcbnew.LoadBoard(pcb)
    thermal_vias(b)
    gnd_vias(b)
    b.Save(pcb)


def export(pcb, dsn):
    b = pcbnew.LoadBoard(pcb)
    edge_keepouts(b)  # nur im Speicher, die Platinendatei bleibt unveraendert
    silk_via_keepouts(b)  # ebenfalls nur im Speicher
    assert pcbnew.ExportSpecctraDSN(b, dsn)


def widen_necks(b, width, clearance):
    w, c = pcbnew.FromMM(width), pcbnew.FromMM(clearance)
    copper = []  # (Netz, Lage, Form) aller Pads, Bahnen und Vias
    for fp in b.GetFootprints():
        for p in fp.Pads():
            for L in (pcbnew.F_Cu, pcbnew.B_Cu):
                if p.IsOnLayer(L):
                    copper.append((p.GetNetCode(), L, p.GetEffectiveShape(L)))
    tracks = [t for t in b.GetTracks()]
    widened = kept = 0
    for t in tracks:
        if t.GetClass() != "PCB_TRACK" or t.GetWidth() >= w:
            continue
        old_w = t.GetWidth()
        t.SetWidth(w)
        L = t.GetLayer()
        shape = t.GetEffectiveShape(L)
        hit = any(n != t.GetNetCode() and lay == L and shape.Collide(o, c) for n, lay, o in copper)
        if not hit:
            for o in tracks:
                if o is t or o.GetNetCode() == t.GetNetCode():
                    continue
                if o.GetClass() == "PCB_VIA" or o.GetLayer() == L:
                    if shape.Collide(o.GetEffectiveShape(L), c):
                        hit = True
                        break
        if hit:
            t.SetWidth(old_w)
            kept += 1
        else:
            widened += 1
    print("necks widened", widened, "kept", kept)


def import_(pcb, ses, netlist):
    b = pcbnew.LoadBoard(pcb)
    assert pcbnew.ImportSpecctraSES(b, ses)
    # Freerouting verjuengt Leiterbahnen zwischen engen Pads (z. B. CC2 am USB-C auf 0,125 mm).
    # Auf die Signalbreite (0,25 mm) bringen, aber nur, wo danach noch 0,2 mm Abstand zu allen anderen
    # Netzen bleiben (sonst bleibt die Verjuengung, mindestens 0,2 mm laut Projektregeln).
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
