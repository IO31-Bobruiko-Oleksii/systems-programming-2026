#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."

tag="${1:?usage: $0 <tag> <elf> [all|long|short|<scenario>...]}"
elf="${2:?usage: $0 <tag> <elf> [all|long|short|<scenario>...]}"
shift 2
[ -r "$elf" ] || { echo "lr5_pass: no such firmware: $elf" >&2; exit 2; }

entries=(
    "s3-worst|run|-|600000"
    "s2-nominal|run|-|600000"
    "s1-idle|run|-|600000"
    "e1-idle|run|-|600000"
    "nosd-log|run|-|600000"
    "park|run|-|600000"
    "stow|cap|event|20000"
    "stow-busy|cap|event|20000"
    "stats|cap|loop|20000"
    "burst|cap|burst|20000"
    "flood|cap|flood|60000"
    "sweep-uart|cap|sweep|60000"
    "sweep-ms|cap|sweep|60000"
    "load|cap|loop|20000"
)

sel=("$@")
[ "${#sel[@]}" -eq 0 ] && sel=(all)

wanted() {
    local s
    for s in "${sel[@]}"; do
        case "$s" in
            all) return 0 ;;
            long) [ "$2" = run ] && return 0 ;;
            short) [ "$2" = cap ] && return 0 ;;
            *) [ "$s" = "$1" ] && return 0 ;;
        esac
    done
    return 1
}

wall="${LR5_WALL:-900}"
export LR_ROOT=lr5 LR_TAG="$tag" LR_ELF="$elf"
cap="docs/captures/lr5/$tag"
met="docs/metrics/lr5/$tag"
mkdir -p "$cap" "$met"
summary="$met/pass-summary.txt"
tmp="$(mktemp -d)"

sha=$(sha256sum "$elf" | cut -c1-12)
{
    echo "lr5_pass $tag: elf=$elf sha256=$sha date=$(date '+%F %T') selection=${sel[*]}"
} | tee -a "$summary"

bad=0
T0=$(date +%s)
for e in "${entries[@]}"; do
    IFS='|' read -r name kind mode tmo <<< "$e"
    wanted "$name" "$kind" || continue
    t0=$(date +%s)
    rc=0
    if [ "$kind" = run ]; then
        timeout -k 15 "$wall" bash tools/lr3_run.sh "$name" "$tmo" > "$tmp/$name.out" 2>&1 || rc=$?
    else
        timeout -k 15 "$wall" bash tools/lr3_capture.sh "$name" "$mode" "$tmo" > "$tmp/$name.out" 2>&1 || rc=$?
    fi
    t1=$(date +%s)
    fatal=$(grep -a -c 'FATAL' "$cap/$name.serial.log" 2> /dev/null || true)
    if [ "$rc" -eq 0 ] && [ "${fatal:-0}" -eq 0 ]; then
        res=OK
    else
        res="FAIL rc=$rc fatal_lines=${fatal:-0}"
        bad=$((bad + 1))
        cp "$tmp/$name.out" "$cap/$name.pass-error.txt"
    fi
    printf '%-11s %-26s %4d s\n' "$name" "$res" $((t1 - t0)) | tee -a "$summary"
done
echo "lr5_pass $tag: $bad failed, $(( $(date +%s) - T0 )) s in all" | tee -a "$summary"
rm -rf "$tmp"
[ "$bad" -eq 0 ]
