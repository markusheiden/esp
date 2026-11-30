import sys, os, collections
sys.path.insert(0, os.path.dirname(__file__))
from design import P
from kiutils.schematic import Schematic
from kiutils.board import Board
d = sys.argv[1]
s = Schematic.from_file(f"{d}/lichterkette.kicad_sch")
libs = {l.libId: l for l in s.libSymbols}
R = lambda v: round(v, 3)
parent = {}
def find(a):
    parent.setdefault(a, a)
    while parent[a] != a:
        parent[a] = parent[parent[a]]; a = parent[a]
    return a
def union(a, b): parent[find(a)] = find(b)
pinpts = {}
for sym in s.schematicSymbols:
    ref = [p.value for p in sym.properties if p.key == "Reference"][0]
    X, Y = sym.position.X, sym.position.Y
    assert not sym.position.angle
    for u in libs[sym.libId].units:
        for p in u.pins:
            pt = (R(X + p.position.X), R(Y - p.position.Y))
            pinpts[(ref, p.number)] = pt
            find(pt)
for w in s.graphicalItems:
    if type(w).__name__ == "Connection":
        a, b = [(R(p.X), R(p.Y)) for p in w.points]
        union(a, b)
labels = collections.defaultdict(list)
for l in s.labels:
    pt = (R(l.position.X), R(l.position.Y)); find(pt)
    labels[l.text].append(pt)
for t, pts in labels.items():
    for p in pts[1:]: union(pts[0], p)
nc = {(R(n.position.X), R(n.position.Y)) for n in s.noConnects}
rootname = {}
for t, pts in labels.items():
    r = find(pts[0])
    if r in rootname and rootname[r] != t: print("SHORT between labels", t, rootname[r])
    rootname[r] = t
errors = 0
members = collections.defaultdict(list)
for p in P:
    for pin, net in p["pins"].items():
        if net is None and (p["ref"], pin) not in pinpts:
            continue  # rein mechanisches Pad (z. B. Haltelaschen MP) ohne Symbol-Pin
        pt = pinpts[(p["ref"], pin)]
        got = rootname.get(find(pt))
        if net is None:
            if got is not None or pt not in nc:
                # stacked hidden pins share point with labeled pin -> ok only if both None
                print("NC problem", p["ref"], pin, got, pt in nc); errors += 1
        elif got != net:
            print("MISMATCH", p["ref"], pin, "want", net, "got", got); errors += 1
        if net: members[net].append(f'{p["ref"]}.{pin}')
for (ref, pin) in pinpts:
    if not ref.startswith("#") and not any(pp["ref"] == ref and pin in pp["pins"] for pp in P):
        print("unmapped sch pin", ref, pin); errors += 1
single = [n for n, m in members.items() if len({x.split('.')[0] for x in m}) < 2]
print("schematic: symbols", len(s.schematicSymbols), "nets", len(members), "errors", errors, "single-part nets", single)
b = Board.from_file(f"{d}/lichterkette.kicad_pcb")
perr = 0
want = {p["ref"]: p for p in P}
for fp in b.footprints:
    ref = [g.text for g in fp.graphicItems if type(g).__name__ == "FpText" and g.type == "reference"][0]
    for pad in fp.pads:
        if not pad.number: continue
        w = want[ref]["pins"][pad.number]
        g = pad.net.name.removeprefix("/") if pad.net else None  # Platine nutzt die Schaltplan-Namen "/NETZ"
        if (w or None) != (g or None):
            print("PCB MISMATCH", ref, pad.number, w, g); perr += 1
print("pcb: footprints", len(b.footprints), "errors", perr)
