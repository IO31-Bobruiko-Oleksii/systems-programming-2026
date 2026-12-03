#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

CC="${CC:-cc}"
CFLAGS="-std=c11 -Wall -Wextra -Werror -g -O0 -I. -Ifakes -I../firmware/app/inc -I../firmware/devices/inc -I../firmware/platform/inc"
OUT=build

# "<test source without .c>|<code under test and fakes it links against>"
TESTS=(
  "test_servo|../firmware/devices/src/servo.c fakes/fake_pwm.c"
  "test_perf|../firmware/devices/src/perf.c ../firmware/devices/src/fmt.c"
  "test_fmt|../firmware/devices/src/fmt.c"
  "test_tracker|../firmware/devices/src/tracker.c"
  "test_pots|../firmware/devices/src/pots.c fakes/fake_adc.c"
  "test_sdcard|../firmware/devices/src/sdcard.c fakes/fake_sdcard.c"
  "test_logger|../firmware/devices/src/logger.c ../firmware/devices/src/sdcard.c fakes/fake_sdcard.c"
  "test_app|../firmware/app/src/app.c ../firmware/devices/src/servo.c ../firmware/devices/src/pots.c ../firmware/devices/src/sdcard.c ../firmware/devices/src/perf.c ../firmware/devices/src/fmt.c ../firmware/devices/src/tracker.c ../firmware/devices/src/logger.c fakes/fake_uart.c fakes/fake_pwm.c fakes/fake_adc.c fakes/fake_sdcard.c fakes/fake_time.c fakes/fake_button.c fakes/fake_mem.c fakes/fake_probe.c"
  "test_ring|../firmware/platform/src/plat_ring.c"
  "test_sd_replay|../firmware/devices/src/sdcard.c fakes/replay_spi.c"
)

rm -rf "$OUT"
mkdir -p "$OUT"
failed=0
for entry in "${TESTS[@]}"; do
  name="${entry%%|*}"
  srcs="${entry#*|}"
  echo "== $name"
  # shellcheck disable=SC2086
  $CC $CFLAGS "$name.c" $srcs -o "$OUT/$name"
  "./$OUT/$name" || failed=$((failed + 1))
done

echo "== test_perf with PERF_NO_INT64 (the 32-bit arithmetic of the QP build)"
# shellcheck disable=SC2086
$CC $CFLAGS -DPERF_NO_INT64 test_perf.c ../firmware/devices/src/perf.c ../firmware/devices/src/fmt.c \
  -o "$OUT/test_perf_int32"
"./$OUT/test_perf_int32" || failed=$((failed + 1))

echo "== test_tinylibc (the string functions of the QP build, under other names)"
# shellcheck disable=SC2086
$CC $CFLAGS -fno-builtin '-DTL_NAME(n)=tl_##n' -DTL_NO_ERRNO test_tinylibc.c \
  ../firmware/qp/src/tinylibc.c -o "$OUT/test_tinylibc"
"./$OUT/test_tinylibc" || failed=$((failed + 1))

echo "== test_qp_ao (the QP active objects on the host)"
bash ./run_qp.sh || failed=$((failed + 1))

if [ "$failed" -ne 0 ]; then
  echo "TEST FAILED: $failed test program(s)"
  exit 1
fi
echo "ALL TESTS PASSED"
