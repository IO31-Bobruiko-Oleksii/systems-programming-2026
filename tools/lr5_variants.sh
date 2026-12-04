#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."

tbl=tools/lr5_variants.tbl
out=docs/metrics/lr5/faults
mkdir -p "$out"
want=("$@")
sizes="$out/sizes.txt"
if [ "${#want[@]}" -eq 0 ]; then
    : > "$sizes"
    printf '%-10s %7s %5s %6s %10s\n' name text data bss flash_free >> "$sizes"
fi

rc_all=0
while IFS='|' read -r name defs; do
    case "$name" in ''|'#'*) continue ;; esac
    if [ "${#want[@]}" -gt 0 ]; then
        hit=0
        for w in "${want[@]}"; do [ "$w" = "$name" ] && hit=1; done
        [ "$hit" -eq 1 ] || continue
    fi
    log="$out/build-$name.log"
    rm -rf "firmware/build/v-$name"
    echo "lr5_variants: $name  [$defs]"
    if make build-qp QP_BUILD="build/v-$name" \
        QP_DEFS="$defs -Wno-unused-function -Wno-unused-variable" > "$log" 2>&1; then
        line=$(grep -E '^[[:space:]]*[0-9]+[[:space:]]+[0-9]+[[:space:]]+[0-9]+[[:space:]]+[0-9]+[[:space:]]+[0-9a-f]+[[:space:]]+.*firmware\.elf' "$log" | tail -1)
        set -- $line
        text=${1:-0}; data=${2:-0}; bss=${3:-0}
        printf '%-10s %7s %5s %6s %10s\n' "$name" "$text" "$data" "$bss" "$((32768 - text - data))" \
            | tee -a "$sizes"
        echo "    sha256 $(sha256sum "firmware/build/v-$name/firmware.elf" | cut -c1-12)"
    else
        echo "    BUILD FAILED, see $log:"
        grep -m3 -E 'error|overflowed' "$log" | cut -c1-200
        printf '%-10s BUILD-FAILED\n' "$name" >> "$sizes"
        rc_all=1
    fi
done < "$tbl"
echo "lr5_variants: sizes in $sizes"
exit "$rc_all"
