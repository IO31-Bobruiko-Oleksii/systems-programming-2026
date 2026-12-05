#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."

which="${1:?usage: $0 must|extra [first]}"
first="${2:-1}"

must=(
  "fault-bus owner 60000 0"
  "fault-bus mutex 60000 0"
  "fault-bus bsem-hog 60000 0"
  "fault-bus mutex-hog 60000 0"
  "fault-spin faults 30000 1"
  "fault-qflood faults 30000 0"
  "fault-qfloodx faults 30000 0"
  "fault-isr faults 30000 0"
  "fault-isrx faults 30000 0"
  "fault-pool1 pool1 60000 0"
  "fault-tmo tmo 30000 0"
  "fault-stack stack 30000 0"
  "fault-onestep onestep 30000 0"
  "fault-onestep slim 30000 0"
  "fault-e1 ctl30 30000 0"
  "fault-e1 slim 30000 0"
  "fault-sensor product 30000 1"
  "fault-busfail product 30000 1"
)
extra=(
  "fault-bus owner-hog 60000 0"
  "fault-bus bsem 60000 0"
  "fault-bus bus-poll 60000 0"
  "fault-bus bus-5ms 60000 0"
  "s3-fault owner 120000 0"
  "s3-fault mutex 120000 0"
  "fault-spin2 faults 30000 0"
  "s3-worst tick200 120000 0"
)
case "$which" in
    must) list=("${must[@]}") ;;
    extra) list=("${extra[@]}") ;;
    *) echo "usage: $0 must|extra [first]" >&2; exit 2 ;;
esac

n=${#list[@]}
i=0
for line in "${list[@]}"; do
    i=$((i + 1))
    [ "$i" -ge "$first" ] || continue
    set -- $line
    echo "=== [$i/$n] $1 on $2  $(date +%H:%M:%S)"
    LR_VCD="$4" bash tools/lr5_fault.sh "$1" "$2" "$3" || echo "lr5_fault_set: $1 on $2 could not run"
done
echo "=== lr5_fault_set $which finished $(date +%H:%M:%S)"
