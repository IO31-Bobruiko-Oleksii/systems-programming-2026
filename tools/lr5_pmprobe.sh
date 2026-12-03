#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."
elf=firmware/build/pm/firmware.elf
out=docs/captures/lr5
[ -r "$elf" ] || { echo "lr5_pmprobe: no such firmware: $elf" >&2; exit 2; }
mkdir -p "$out"
rc=0
wokwi-cli --elf "$elf" --scenario scenarios/pmprobe.yaml --timeout 15000 \
    --serial-log-file "$out/pmprobe.serial.log" . > "$out/pmprobe.cli.txt" 2>&1 || rc=$?
echo "lr5_pmprobe: rc=$rc sha256=$(sha256sum "$elf" | cut -c1-12)"
grep -a PMPROBE "$out/pmprobe.serial.log"
