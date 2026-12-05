#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."

tag="${1:?usage: $0 <tag> <elf> [scenario...]}"
elf="${2:?usage: $0 <tag> <elf> [scenario...]}"
shift 2
[ -r "$elf" ] || { echo "lr5_func: no such firmware: $elf" >&2; exit 2; }
all=(boot adc servo track calibrate log sdread park console)
list=("$@")
partial=1
if [ "${#list[@]}" -eq 0 ]; then list=("${all[@]}"); partial=0; fi

out="docs/captures/lr5/func/$tag"
old="$out/summary.txt"
mkdir -p "$out"
tmp="$(mktemp -d)"
what="elf=$elf sha256=$(sha256sum "$elf" | cut -c1-12) date=$(date '+%F %T')"
if [ "$partial" -eq 1 ]; then header="lr5_func $tag: rerun ${list[*]}: $what"; else header="lr5_func $tag: $what"; fi
echo "$header"
: > "$tmp/results"
: > "$tmp/variants"
bad=0
for s in "${list[@]}"; do
    src="scenarios/$s.yaml"
    if [ -r "scenarios/$s.$tag.yaml" ]; then
        src="scenarios/$s.$tag.yaml"
        echo "variant $s: $src" >> "$tmp/variants"
        for ext in serial cli; do
            if [ -e "$out/$s.$ext.log" ] && [ ! -e "$out/$s.common.$ext.log" ]; then
                mv "$out/$s.$ext.log" "$out/$s.common.$ext.log"
            fi
        done
    fi
    [ -r "$src" ] || { echo "lr5_func: no such scenario: $src" >&2; bad=$((bad + 1)); continue; }
    sed -E 's/^(\s*- delay: )([0-5])ms\s*$/\120ms/' "$src" > "$tmp/$s.yaml"
    rc=0
    timeout -k 15 300 wokwi-cli --timeout 120000 --scenario "$tmp/$s.yaml" \
        --diagram-file scenarios/lr3.diagram.json --elf "$elf" \
        --serial-log-file "$out/$s.serial.log" . > "$out/$s.cli.log" 2>&1 || rc=$?
    if [ "$rc" -eq 0 ]; then res=PASS; else res="FAIL rc=$rc"; bad=$((bad + 1)); fi
    printf '%-10s %s\n' "$s" "$res" | tee -a "$tmp/results"
    if [ "$rc" -ne 0 ]; then
        printf '    last bytes: '
        tail -c 200 "$out/$s.serial.log" | tr '\r\n' '  '
        echo
    fi
done

{
    if [ "$partial" -eq 1 ] && [ -r "$old" ]; then grep 'sha256=' "$old"; fi
    echo "$header"
    names=("${all[@]}")
    for s in "${list[@]}"; do case " ${names[*]} " in *" $s "*) ;; *) names+=("$s") ;; esac; done
    fails=0
    for s in "${names[@]}"; do
        line="$(grep -E "^$s +(PASS|FAIL)" "$tmp/results" | head -1)"
        if [ -z "$line" ] && [ "$partial" -eq 1 ] && [ -r "$old" ]; then line="$(grep -E "^$s +(PASS|FAIL)" "$old" | head -1)"; fi
        [ -n "$line" ] || continue
        echo "$line"
        case "$line" in *PASS*) ;; *) fails=$((fails + 1)) ;; esac
    done
    cat "$tmp/variants"
    if [ "$partial" -eq 1 ] && [ -r "$old" ]; then
        grep '^variant ' "$old" | while read -r _ vs rest; do
            grep -q "^variant $vs " "$tmp/variants" || echo "variant $vs $rest"
        done
    fi
    echo "lr5_func $tag: $fails failed"
} > "$tmp/summary.new"
cp "$tmp/summary.new" "$old"
echo "lr5_func $tag: $fails failed (summary: $old)"
rm -rf "$tmp"
