#!/usr/bin/env bash
set -uo pipefail
cd "$(dirname "$0")/.."
elf="${1:-firmware/build/qp-trace/firmware.elf}"
[ -r "$elf" ] || { echo "lr5_trace: no such firmware: $elf (build it as written in this script)" >&2; exit 2; }
python3 -c 'import matplotlib' 2>/dev/null || { echo "lr5_trace: matplotlib is missing: sudo apt install python3-matplotlib" >&2; exit 2; }
cap=docs/captures/lr5/qp-trace
met=docs/metrics/lr5/qp-trace
mkdir -p "$cap" "$met"
LR_ROOT=lr5 LR_TAG=qp-trace LR_ELF="$elf" bash tools/lr3_capture.sh stow-busy-mid event 20000 || echo "lr5_trace: stow-busy-mid capture failed" >&2
LR_ROOT=lr5 LR_TAG=qp-trace LR_ELF="$elf" bash tools/lr3_capture.sh trace-load event 20000 || echo "lr5_trace: trace-load capture failed" >&2
python3 tools/lr5_timeline.py "$cap/stow-busy-mid.vcd" --from -3 --to 40 \
    --out "$cap/stow-busy-mid-timeline.png" | tee "$met/timeline-stow-busy-mid.txt"
python3 tools/lr5_timeline.py "$cap/trace-load.vcd" --from -70 --to 70 \
    --out "$cap/trace-load-timeline.png" | tee "$met/timeline-trace-load.txt"
