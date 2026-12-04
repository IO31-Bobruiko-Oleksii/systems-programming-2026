#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root="$PWD"
IMAGE="${IMAGE:-stm32-build}"
LOOP_REV="${LOOP_REV:-04eed11}"
RTOS_REV="${RTOS_REV:-b6c3b41}"
out="$root/firmware/build/ref"
met="$root/docs/metrics/lr5/refs"
kernel=firmware/Middlewares/FreeRTOS-Kernel
mkdir -p "$out" "$met"

make image > /dev/null
{
    echo "image=$IMAGE"
    docker run --rm "$IMAGE" arm-none-eabi-gcc --version | head -1
} | tee "$met/toolchain.txt"

[ -r "$root/$kernel/tasks.c" ] || git submodule update --init "$kernel"
have=$(git -C "$root/$kernel" rev-parse HEAD)
want=$(git ls-tree "$RTOS_REV" "$kernel" | awk '{print $3}')
[ "$have" = "$want" ] || { echo "lr5_refs: FreeRTOS-Kernel is $have, $RTOS_REV pins $want" >&2; exit 1; }

build_one() {
    local name=$1 rev=$2 mk=$3 var=$4
    shift 4
    local wt="${TMPDIR:-/tmp}/lr5-ref-$name"
    if [ ! -d "$wt" ]; then
        git worktree prune
        git worktree add --detach "$wt" "$rev" > /dev/null
        if [ "$name" = rtos ]; then
            mkdir -p "$wt/$kernel"
            cp -a "$root/$kernel/." "$wt/$kernel/"
        fi
    fi
    rm -rf "$wt/firmware/build/$var"
    docker run --rm -v "$wt":/workspace -w /workspace --user "$(id -u):$(id -g)" "$IMAGE" \
        bash -c 'mkdir -p firmware/build && make -C firmware -f "$0" all BUILD_DIR="build/$1" "${@:2}"' \
        "$mk" "$var" "$@" > "$met/build-$name-$var.log" 2>&1 \
        || { echo "lr5_refs: build $name/$var FAILED, see $met/build-$name-$var.log" >&2; return 1; }
    mkdir -p "$out/$name-$var"
    cp "$wt/firmware/build/$var/firmware.elf" "$wt/firmware/build/$var/firmware.map" \
       "$wt/firmware/build/$var/firmware.bin" "$out/$name-$var/"
}

FLTO_OPT='-Os -flto'
FLTO_LIBS='-lc -lm -lnosys -flto -flto-partition=max'

build_one loop "$LOOP_REV" build.mk ref OPT=-Os
build_one rtos "$RTOS_REV" build_rtos.mk ref
build_one loop "$LOOP_REV" build.mk flto OPT="$FLTO_OPT" LIBS="$FLTO_LIBS" || true
build_one rtos "$RTOS_REV" build_rtos.mk flto OPT="$FLTO_OPT" LIBS="$FLTO_LIBS" || true

rm -rf "$out/loop" "$out/rtos"
cp -r "$out/loop-ref" "$out/loop"
cp -r "$out/rtos-ref" "$out/rtos"

{
    echo "# LR5 reference builds, $(date +%F), commits loop=$LOOP_REV rtos=$RTOS_REV"
    for d in loop-ref rtos-ref loop-flto rtos-flto; do
        [ -r "$out/$d/firmware.elf" ] || { echo "$d: build failed"; continue; }
        echo "## $d sha256=$(sha256sum "$out/$d/firmware.elf" | cut -c1-12)"
        docker run --rm -v "$out":/o "$IMAGE" arm-none-eabi-size "/o/$d/firmware.elf" | tail -1
    done
} | tee "$met/sizes.txt"

for n in loop rtos; do git worktree remove --force "${TMPDIR:-/tmp}/lr5-ref-$n" 2> /dev/null || true; done
echo "lr5_refs: done; firmware/build/ref/loop/firmware.elf and firmware/build/ref/rtos/firmware.elf are ready"
