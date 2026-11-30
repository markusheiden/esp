"""Specctra-Export/-Import fuer Freerouting und Nacharbeit nach dem Routen.

Mit dem Python aus KiCad ausfuehren, z. B.
  PY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
  $PY dsn_ses.py export lichterkette.kicad_pcb lichterkette.dsn
  java -jar freerouting-2.6.0.jar --gui.enabled=false -de lichterkette.dsn -do lichterkette.ses -mp 100
  $PY dsn_ses.py import lichterkette.kicad_pcb lichterkette.ses netlist.net
  (netlist.net: kicad-cli sch export netlist -o netlist.net lichterkette.kicad_sch)
  $PY stitch_vias.py lichterkette.kicad_pcb
  $PY place_refs.py lichterkette.kicad_pcb
"""
import re
import sys

import pcbnew


def export(pcb, dsn):
    b = pcbnew.LoadBoard(pcb)
    assert pcbnew.ExportSpecctraDSN(b, dsn)


def import_(pcb, ses, netlist):
    b = pcbnew.LoadBoard(pcb)
    assert pcbnew.ImportSpecctraSES(b, ses)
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
    if sys.argv[1] == "export":
        export(sys.argv[2], sys.argv[3])
    else:
        import_(sys.argv[2], sys.argv[3], sys.argv[4])
