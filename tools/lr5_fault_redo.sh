#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.." || exit 1
for line in "fault-qfloodx faults 30000 0" "fault-qflood faults 30000 0" "fault-isr faults 30000 0" "fault-stack stack 30000 0"; do
  set -- $line
  echo "=== $1 $2 ($(date +%H:%M:%S))"
  LR_VCD="${4:-0}" bash tools/lr5_fault.sh "$1" "$2" "$3" || echo "FAILED: $1"
done
echo "=== done $(date +%H:%M:%S)"
