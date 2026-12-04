#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
for pair in "rtos firmware/build/ref/rtos/firmware.elf" "qp firmware/build/qp/firmware.elf"; do
    set -- $pair
    LR_ROOT=lr5 LR_TAG="$1" LR_ELF="$2" bash tools/lr3_capture.sh stow-busy-mid event 20000
done
