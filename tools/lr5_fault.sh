#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."

scn="${1:?usage: $0 <scenario> <variant|product> [timeout_ms]}"
var="${2:?usage: $0 <scenario> <variant|product> [timeout_ms]}"
timeout_ms="${3:-60000}"
wall="${LR5_WALL:-600}"
if [ "$var" = product ]; then
    elf="firmware/build/qp/firmware.elf"
else
    elf="firmware/build/v-$var/firmware.elf"
fi
out="docs/captures/lr5/faults"
base="$out/$scn.$var"

[ -r "$elf" ] || { echo "lr5_fault: no such firmware: $elf" >&2; exit 2; }
[ -r "scenarios/$scn.yaml" ] || { echo "lr5_fault: no such scenario: scenarios/$scn.yaml" >&2; exit 2; }
mkdir -p "$out"
rm -f "$base.serial.log" "$base.cli.log" "$base.vcd"
vcd_args=()
[ "${LR_VCD:-0}" = 1 ] && vcd_args=(--vcd-file "$base.vcd")
echo "lr5_fault $scn on $var: elf=$elf sha256=$(sha256sum "$elf" | cut -c1-12)"
timeout -k 15 "$wall" wokwi-cli --timeout "$timeout_ms" --scenario "scenarios/$scn.yaml" \
    --diagram-file scenarios/lr3.diagram.json --elf "$elf" \
    ${vcd_args[@]+"${vcd_args[@]}"} \
    --serial-log-file "$base.serial.log" > "$base.cli.log" 2>&1
rc=$?
echo "lr5_fault $scn on $var: rc=$rc (0 = scenario finished; 42 = simulated timeout; 124/137 = wall-clock limit)"
tr -d '\r' < "$base.serial.log" | grep -a -E '^(CMD (inject|sd|log|track|tasks|qstat|stats|load)|EVT|FATAL|QUEUE|STAT (os|name=(late|period|buswait|cmd|logflush)|count))' | cut -c1-170
exit 0
