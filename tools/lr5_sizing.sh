#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."
elf="${LR_ELF:-firmware/build/qp/firmware.elf}"
out=docs/captures/lr5/sizing
[ -r "$elf" ] || { echo "lr5_sizing: no such firmware: $elf" >&2; exit 2; }
mkdir -p "$out"
names=("$@")
[ "${#names[@]}" -gt 0 ] || names=(s3-worst)
echo "lr5_sizing: elf=$elf sha256=$(sha256sum "$elf" | cut -c1-12)"

for n in "${names[@]}"; do
    scn="scenarios/$n.yaml"
    [ -r "$scn" ] || { echo "lr5_sizing: no such scenario: $scn" >&2; continue; }
    gen="$out/$n.sizing.yaml"
    {
        tr -d '\r' < "$scn"
        printf '\n  - delay: 300ms\n'
        printf '  - write-serial: "tasks\\n"\n'
        printf "  - wait-serial: 'CMD tasks OK count=8'\\n"
        printf '  - delay: 50ms\n'
        printf '  - write-serial: "qstat\\n"\n'
        printf "  - wait-serial: 'CMD qstat OK count=14'\\n"
        printf '  - delay: 100ms\n'
    } > "$gen"
    diagram=scenarios/lr3.diagram.json
    [ -r "scenarios/$n.diagram.json" ] && diagram="scenarios/$n.diagram.json"
    rc=0
    t0=$(date +%s)
    wokwi-cli --elf "$elf" --scenario "$gen" --diagram-file "$diagram" --timeout 900000 \
        --serial-log-file "$out/$n.serial.log" . > "$out/$n.cli.txt" 2>&1 || rc=$?
    t1=$(date +%s)
    if [ "$rc" -eq 0 ]; then res=PASS; else res="FAIL rc=$rc"; fi
    printf '%-12s %-12s %s s\n' "$n" "$res" "$((t1 - t0))"
    tr -d '\r' < "$out/$n.serial.log" | grep -a -E 'FATAL|STAT task name=|QUEUE |DEFER |POOL |LOST |CMD qstat' | tail -26
done
echo "lr5_sizing: done, logs in $out"
