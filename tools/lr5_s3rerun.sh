#!/usr/bin/env bash
set -uo pipefail
cd "$(dirname "$0")/.." || exit 1
tag="${1:?usage: $0 <tag> <elf>}"
elf="${2:?usage: $0 <tag> <elf>}"
[ -r "$elf" ] || { echo "lr5_s3rerun: no such firmware: $elf" >&2; exit 2; }
LR_ROOT=lr5 LR_TAG="$tag" LR_ELF="$elf" bash tools/lr3_run.sh s3-tasks 600000
grep -E "^E1 \(stow\)|^  W1 " "docs/metrics/lr5/$tag/stats-s3-tasks.txt" || true
