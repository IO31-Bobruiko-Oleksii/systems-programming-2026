#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."

tag="${1:?usage: $0 <tag> <elf> [scenario...]}"
elf="${2:?usage: $0 <tag> <elf> [scenario...]}"
shift 2
[ -r "$elf" ] || { echo "lr5_func: no such firmware: $elf" >&2; exit 2; }
list=("$@")
[ "${#list[@]}" -eq 0 ] && list=(boot adc servo track calibrate log sdread park console)

out="docs/captures/lr5/func/$tag"
mkdir -p "$out"
tmp="$(mktemp -d)"
echo "lr5_func $tag: elf=$elf sha256=$(sha256sum "$elf" | cut -c1-12) date=$(date '+%F %T')" | tee "$out/summary.txt"
bad=0
for s in "${list[@]}"; do
    src="scenarios/$s.yaml"
    [ -r "$src" ] || { echo "lr5_func: no such scenario: $src" >&2; bad=$((bad + 1)); continue; }
    sed -E 's/^(\s*- delay: )([0-5])ms\s*$/\120ms/' "$src" > "$tmp/$s.yaml"
    rc=0
    timeout -k 15 300 wokwi-cli --timeout 120000 --scenario "$tmp/$s.yaml" \
        --diagram-file scenarios/lr3.diagram.json --elf "$elf" \
        --serial-log-file "$out/$s.serial.log" . > "$out/$s.cli.log" 2>&1 || rc=$?
    if [ "$rc" -eq 0 ]; then res=PASS; else res="FAIL rc=$rc"; bad=$((bad + 1)); fi
    printf '%-10s %s\n' "$s" "$res" | tee -a "$out/summary.txt"
    if [ "$rc" -ne 0 ]; then
        printf '    last bytes: '
        tail -c 200 "$out/$s.serial.log" | tr '\r\n' '  '
        echo
    fi
done
rm -rf "$tmp"
echo "lr5_func $tag: $bad failed" | tee -a "$out/summary.txt"
