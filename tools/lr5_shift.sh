#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.." || exit 1
what="${1:?usage: $0 e1|flood <tag> <elf>}"
tag="${2:?usage: $0 e1|flood <tag> <elf>}"
elf="${3:?usage: $0 e1|flood <tag> <elf>}"
[ -r "$elf" ] || { echo "lr5_shift: no such firmware: $elf" >&2; exit 2; }
export LR_ROOT=lr5 LR_TAG="$tag" LR_ELF="$elf"
case "$what" in
    e1) timeout -k 15 "${LR5_WALL:-900}" bash tools/lr3_run.sh e1-idle-p2 600000 ;;
    flood) timeout -k 15 "${LR5_WALL:-900}" bash tools/lr3_capture.sh flood-p2 flood 60000 ;;
    *) echo "usage: $0 e1|flood <tag> <elf>" >&2; exit 2 ;;
esac
