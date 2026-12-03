#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

CC="${CC:-cc}"
FW=../firmware
QPC=$FW/Middlewares/qpc
INC="-I. -Ifakes -Iqp -I$FW/qp/inc -I$QPC/include -I$QPC/ports/posix-qv -I$FW/app/inc -I$FW/devices/inc -I$FW/platform/inc"
OUT=build
QP_LIB="qep_hsm qep_msm qf_act qf_actq qf_defer qf_dyn qf_mem qf_ps qf_qact qf_qeq qf_qmact qf_time"

mkdir -p "$OUT/qp"
objs=()
for f in $QP_LIB; do
  $CC -std=c11 -Wall -Wextra -g -O0 $INC -c "$QPC/src/qf/$f.c" -o "$OUT/qp/$f.o"
  objs+=("$OUT/qp/$f.o")
done
$CC -std=c11 -Wall -Wextra -g -O0 $INC -c "$QPC/ports/posix-qv/qf_port.c" -o "$OUT/qp/qf_port.o"
objs+=("$OUT/qp/qf_port.o")

STRICT="-std=c11 -DQP_HOST_TEST -DPERF_NO_INT64 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -g -O0"
for f in $FW/qp/src/sensor.c $FW/qp/src/controller.c $FW/qp/src/bus.c $FW/qp/src/uart.c \
         $FW/qp/src/console.c $FW/qp/src/logger_ao.c $FW/qp/src/capture.c \
         $FW/devices/src/tracker.c $FW/devices/src/servo.c $FW/devices/src/logger.c \
         $FW/devices/src/pots.c $FW/devices/src/sdcard.c $FW/devices/src/perf.c \
         $FW/devices/src/fmt.c fakes/fake_uart.c fakes/fake_pwm.c fakes/fake_adc.c \
         fakes/fake_sdcard.c fakes/fake_time.c fakes/fake_button.c fakes/fake_mem.c \
         fakes/fake_probe.c qp/host_bsp.c; do
  o="$OUT/qp/$(basename "${f%.c}").o"
  $CC $STRICT $INC -c "$f" -o "$o"
  objs+=("$o")
done
$CC $STRICT $INC test_qp_ao.c "${objs[@]}" -lpthread -o "$OUT/test_qp_ao"
"./$OUT/test_qp_ao"
