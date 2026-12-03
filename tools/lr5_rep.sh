#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."
elf="${1:-firmware/build/qp/firmware.elf}"
out=docs/captures/lr5/rep
[ -r "$elf" ] || { echo "lr5_rep: no such firmware: $elf" >&2; exit 2; }
mkdir -p "$out"
echo "lr5_rep: elf=$elf sha256=$(sha256sum "$elf" | cut -c1-12)"

run() {
    local rc=0 recs res
    wokwi-cli --elf "$elf" --scenario "$2" --timeout "$3" \
        --serial-log-file "$out/$1.serial.log" . > "$out/$1.cli.txt" 2>&1 || rc=$?
    recs=$(grep -aoE 'CMD |EVT |STAT |SELFTEST ' "$out/$1.serial.log" | wc -l)
    if [ "$rc" -eq 0 ]; then res=PASS; else res="FAIL rc=$rc"; fi
    printf '%-18s %-12s records=%s\n' "$1" "$res" "$recs"
    if [ "$rc" -ne 0 ]; then
        printf '    last bytes: '
        tail -c 150 "$out/$1.serial.log" | tr '\r\n' '  '
        echo
    fi
}

run rep-load-pair     scenarios/rep/rep-load-pair.yaml     15000
run rep-log-load      scenarios/rep/rep-log-load.yaml      15000
run rep-resume-stats  scenarios/rep/rep-resume-stats.yaml  15000
run rep-button-stats  scenarios/rep/rep-button-stats.yaml  15000
run rep-overlap       scenarios/rep/rep-overlap.yaml       15000
run rep-stats10       scenarios/rep/rep-stats10.yaml       20000
run rep-tasks10       scenarios/rep/rep-tasks10.yaml       20000
run orig-qp-3b        scenarios/qp-3b.yaml                 25000
run orig-qp-3a        scenarios/qp-3a.yaml                 25000
run qp-3b-p3          scenarios/rep/qp-3b-p3.yaml          25000
run qp-3b-p20         scenarios/rep/qp-3b-p20.yaml         25000
echo "lr5_rep: done, logs in $out"
