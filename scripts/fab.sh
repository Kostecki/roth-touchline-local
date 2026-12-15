#!/usr/bin/env bash
# Checks the KiCad design and builds the bare-PCB order files into fab/ (no assembly: every
# part is hand-soldered). Override the CLI with KICAD_CLI=/path/to/kicad-cli.
set -euo pipefail

cd "$(dirname "$0")/.."
KICAD_CLI="${KICAD_CLI:-kicad-cli}"
SCH="hardware/Roth RS Interface.kicad_sch"
PCB="hardware/Roth RS Interface.kicad_pcb"
OUT="fab"
NAME="roth-rs-interface"

rm -rf "$OUT"
mkdir -p "$OUT/gerbers"

echo "== ERC"
"$KICAD_CLI" sch erc --severity-error --exit-code-violations -o "$OUT/erc.rpt" "$SCH"

echo "== DRC (with schematic parity)"
"$KICAD_CLI" pcb drc --schematic-parity --severity-error --exit-code-violations -o "$OUT/drc.rpt" "$PCB"

echo "== Gerbers + drill"
"$KICAD_CLI" pcb export gerbers -o "$OUT/gerbers/" \
  --layers "F.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts" "$PCB"
"$KICAD_CLI" pcb export drill -o "$OUT/gerbers/" --format excellon --excellon-units mm \
  --excellon-separate-th "$PCB"
(cd "$OUT/gerbers" && python3 -m zipfile -c "../$NAME-gerbers.zip" ./*)

echo "== 1:1 print (lay the DevKit and the RJ12 jack on it before ordering)"
"$KICAD_CLI" pcb export pdf --mode-single --scale 1 -l "Edge.Cuts,F.Cu,F.Silkscreen" \
  --drill-shape-opt 2 -o "$OUT/$NAME-1to1.pdf" "$PCB"

echo "== Parts list (hand soldering)"
"$KICAD_CLI" sch export bom -o "$OUT/$NAME-parts.csv" \
  --fields 'Reference,Value,${FOOTPRINT_NAME},${DNP},${QUANTITY}' \
  --labels 'Refs,Value,Footprint,DNP,Qty' \
  --group-by 'Value,${FOOTPRINT_NAME},${DNP}' \
  --ref-delimiter ',' --ref-range-delimiter '' "$SCH"

echo "== Done: $OUT/"
ls -1 "$OUT"
