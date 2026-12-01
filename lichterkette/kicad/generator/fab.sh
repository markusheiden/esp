#!/bin/sh
# Manufacturing data for AISLER (2 layers): Gerber (Protel extensions), Excellon drill files (PTH/NPTH separate,
# mm), drill map, position files (top and bottom, for hand assembly) and a zip of all of it.
# AISLER also accepts the .kicad_pcb directly; the Gerbers are for checking and for other fabs.
# Usage: generator/fab.sh [board]   (default: lichterkette.kicad_pcb next to this folder), output in fab/
set -e
cd "$(dirname "$0")/.."
B=${1:-lichterkette.kicad_pcb}
rm -rf fab && mkdir -p fab/gerber
kicad-cli pcb export gerbers --layers F.Cu,B.Cu,F.Paste,B.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts \
  --subtract-soldermask --use-drill-file-origin -o fab/gerber/ "$B" >/dev/null
kicad-cli pcb export drill --format excellon --drill-origin absolute --excellon-units mm \
  --excellon-separate-th --generate-map --map-format gerberx2 -o fab/gerber/ "$B" >/dev/null
kicad-cli pcb export pos --side both --format csv --units mm --exclude-dnp -o fab/positions.csv "$B" >/dev/null
(cd fab/gerber && zip -q -r ../lichterkette-gerber.zip .)
ls fab/gerber
