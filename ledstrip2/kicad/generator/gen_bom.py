"""Bill of materials from design.py: gen_bom.py <out.csv>
Parts are grouped by value, footprint and manufacturer part. Passives without a part number are generic
(0603 unless the footprint says otherwise; capacitors: see the notes in design.py for voltage ratings).
"""
import csv
import re
import sys

import design


def refkey(r):
    m = re.match(r"([A-Z]+)(\d+)", r)
    return (m.group(1), int(m.group(2)))


groups = {}
for p in design.P:
    if p["sym"] == "TP":
        continue  # test points are bare pads
    groups.setdefault((p["value"], p["fp"], p["mpn"]), []).append(p["ref"])
rows = []
for (value, fp, mpn), refs in groups.items():
    refs.sort(key=refkey)
    rows.append((refkey(refs[0]), [" ".join(refs), len(refs), value, mpn, fp, "DNP" if value == "DNP" else ""]))
rows.sort()
with open(sys.argv[1], "w", newline="") as f:
    w = csv.writer(f, delimiter=";")
    w.writerow(["References", "Qty", "Value", "Manufacturer part", "Footprint", "Note"])
    for _, r in rows:
        w.writerow(r)
print("BOM lines", len(rows), "parts", sum(r[1][1] for r in rows))
