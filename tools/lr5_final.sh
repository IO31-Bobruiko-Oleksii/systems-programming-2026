#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."
elf="${1:-firmware/build/qp/firmware.elf}"
out=docs/captures/lr5
[ -r "$elf" ] || { echo "lr5_final: no such firmware: $elf" >&2; exit 2; }
mkdir -p "$out"
echo "lr5_final: elf=$elf sha256=$(sha256sum "$elf" | cut -c1-12)"

run() {
    local rc=0 recs res
    wokwi-cli --elf "$elf" --scenario "$2" --timeout "$3" \
        --serial-log-file "$out/$1.serial.log" . > "$out/$1.cli.txt" 2>&1 || rc=$?
    recs=$(grep -aoE 'CMD |EVT |STAT |SELFTEST ' "$out/$1.serial.log" | wc -l)
    if [ "$rc" -eq 0 ]; then res=PASS; else res="FAIL rc=$rc"; fi
    printf '%-10s %-12s records=%s\n' "$1" "$res" "$recs"
    if [ "$rc" -ne 0 ]; then
        printf '    last bytes: '
        tail -c 150 "$out/$1.serial.log" | tr '\r\n' '  '
        echo
    fi
}

run qp-3a scenarios/qp-3a.yaml 30000
run qp-3b scenarios/qp-3b.yaml 30000
echo "lr5_final: done, logs in $out"
