# Comparison: super loop, FreeRTOS and QP/C

The three firmwares implement the same product (FR-01..FR-08, the same command interface, the same
`STAT`/`EVT`/`CMD` line formats) and were measured with the same scenarios, the same analyzer
scripts and the same Wokwi stand on 2026-12-04. The design of the QP/C firmware is in
[qp-design.md](qp-design.md), its state charts in [statecharts/](statecharts/README.md); the
LR4 comparison (two columns, measured on 2026-11-26) is kept as
[comparison-lab4.md](comparison-lab4.md). Times are microseconds (us) unless a unit is written;
"pm" is per mille of CPU time. Every table of this file comes from the files named in its last
column or under it; `python3 tools/lr5_table.py [en|uk]` prints the main tables again.

## 1. What was compared and how reliable each number is

| Column | Firmware | Build |
|---|---|---|
| Loop | LR3 super loop, commit `04eed11` (the merged LR3 pull request; the tag `lab3` was first set on the wrong commit and has been moved, see the report) | `OPT = -Os`, `arm-none-eabi-gcc` 13.2.1 (Docker image `ubuntu:24.04`), ELF `firmware/build/ref/loop/firmware.elf` |
| FreeRTOS | LR4 firmware, commit `b6c3b41` (tag `lab4`), FreeRTOS-Kernel V11.1.0 with the project copy `tasks_lr4.c`, port `ARM_CM0` | `-Os`, same compiler, ELF `firmware/build/ref/rtos/firmware.elf` |
| QP/C | this branch (`lab5`), final build (ELF `a51bb3143645`, commit `fd75190` with the failure-scenario variants compiled out), QP/C 8.1.6 on the same kernel | `-Os -flto -flto-partition=max`, same compiler, ELF `firmware/build/qp/firmware.elf` |
| QP/C, first build (`qp-23fc`) | the first complete QP pass (ELF `23fc69ac443b`, before the failure-scenario variants were added; the same application code); kept as the evidence of section 5.2 and used only in the rows named "first build" | same |

All three were rebuilt with the same toolchain on the day of the measurement (`tools/lr5_refs.sh`
for loop and RTOS). The LR3 and LR4 numbers of the earlier reports were taken with gcc 10.3.1 and
are not mixed into the tables below; the differences between a LR4 report number and the FreeRTOS
column here are therefore the effect of the compiler and of the day (section 11).

| Result directory | Firmware | Scenarios |
|---|---|---|
| `docs/metrics/lr5/loop` | loop | the 14 scenarios of `tools/lr5_pass.sh` |
| `docs/metrics/lr5/rtos` | FreeRTOS | the same 14 scenarios except `flood`, which stalled three times; its result comes from the shifted rerun `flood-p2` in `docs/metrics/lr5/rtos-p2` |
| `docs/metrics/lr5/qp` | QP/C | the same 14 scenarios |
| `docs/metrics/lr5/qp-p2`, `qp-r2`, `qp-r3` | QP/C | the `e1-idle-p2` run (first delay 2 ms longer: 6,027 ms instead of 6,025 ms) and two reruns of `s3-tasks` (product image; the ELF hash was not logged) |
| `docs/metrics/lr5/qp-trace` | QP/C with `QPF_TRACEPINS` | analyzer captures `stow-busy-mid` and `trace-load` |
| `docs/captures/lr5/faults/` | QP/C variants | 9.2 and 9.3 scenarios; the variants are builds of the same sources with `-DQPF_*` macros (`tools/lr5_variants.tbl`), none of them is set in the product |

Measurement rules that are the same for all three: core clock 12 MHz, UART 115200, tick 1000 Hz
(LR5 9.2 changes it once), the same `scenarios/*.yaml`, the same host scripts
(`tools/lr3_stats.py`, `lr3_analyze.py`), the cycle counter of the firmware plus the logic analyzer.
Pauses of 20 ms before a command that follows a reply and between two button presses are in all
scenarios of this pass (commit `45b09da`), for all three firmwares alike.

**Wokwi artefact that limits the evidence.** The Wokwi Cortex-M0+ core does not honour `PRIMASK`: a
probe image counted 5,589 of 6,000 UART receive interrupts that ran with `PRIMASK` set. Every
critical section of FreeRTOS or QP can therefore be interrupted in the simulator, which a real
Cortex-M0+ would not allow. It shows up as lost queue-count updates and lost wake-ups. Measured
consequences are listed where they occur: the receive ISR of the QP firmware posts nothing
(section 5.3 of qp-design.md), the first FreeRTOS `flood` run stalled three times out of three (the shifted rerun finished), the
QP `e1-idle` and `s3-tasks` runs and the `owner` variant of `s3-fault` show a phase-locked E1 delay of about 12.2 ms
into every 50 ms (section 5.2). These are reported, not removed from the tables.

## 2. Final table (LR5.pdf, section 9.4)

Maximum against maximum; averages are in section 5. The verdict column names the better firmware for the product, "~" means both meet the limit with a margin and the difference does not matter.

| Metric | Scenario | Loop (LR3) | FreeRTOS (LR4) | QP/C (LR5) | Limit (PRD) | Better | Source |
|---|---|---|---|---|---|---|---|
| E1 reaction (firmware stamp to servo update), max, us | S3, 30 presses | 17,196 | 928 | 1,295 | <= 10,000 (FR-06) | RTOS ~ QP (loop misses) | `stats-s3-worst.txt` |
| E1 reaction, median, us | S3 | 4,745 | 323 | 324 | - | RTOS ~ QP | `stats-s3-worst.txt` |
| E1 reaction, max, us | s3-tasks, 30 presses (S3, then `tasks`, `qstat`) | - | 951 | 49,070 | <= 10,000 | see 5.2 | `stats-s3-tasks.txt` |
| E1 reaction, max, us | e1-idle, 40 presses | 5,832 | 1,015 | 45,302 | <= 10,000 | see 5.2 | `stats-e1-idle.txt` |
| T2 start late, max, us | S1 / S2 / S3 | - | - | - | <= 25,000 (FR-03) |  |  |
| &nbsp;&nbsp;T2 start late, max, us | S1 | 5,899 | 339 | 229 | <= 25,000 | RTOS ~ QP | `stats-s1-idle.txt` |
| &nbsp;&nbsp;T2 start late, max, us | S2 | 10,680 | 339 | 229 | <= 25,000 | RTOS ~ QP | `stats-s2-nominal.txt` |
| &nbsp;&nbsp;T2 start late, max, us | S3 | 19,676 | 2,392 | 287 | <= 25,000 | QP (RTOS 8x the QP value, both far inside) | `stats-s3-worst.txt` |
| T2 period, max, us (nominal 50,000) | S3 | 66,848 | 52,307 | 50,107 | - | QP | `stats-s3-worst.txt` |
| T2 runs missed | S3 | 0 | 0 | 0 | 0 (FR-02) | tie | `stats-s3-worst.txt` |
| T1 sense, max, us | S3 | 726 | 3,070 | 543 | <= 5,000 (FR-01) | loop ~ QP (RTOS 4x the loop) | `stats-s3-worst.txt` |
| T4 command time, max, us | S3 | 18,356 | 26,657 | 28,237 | <= 100,000 (FR-07) | loop (all inside the limit) | `stats-s3-worst.txt` |
| T5 block write, max, us | S3 | 12,888 | 15,630 | 14,766 | <= 10 s after the first record | tie | `stats-s3-worst.txt` |
| longest wait of a client for the bus (Sensor stand-in, 243 requests), max, us | fault-bus, 12 s | - (no shared bus: one thread) | 9,755 (mutex variant of the QP image) | 11,191 (Bus AO) | - | mutex (average 598 against 1,976 us); owner for the bound (7.2) | `faults/fault-bus.*.serial.log` |
| lost UART bytes, six flood windows (1,440 bytes each) | flood | 1,648 | 0 | 0 | 0 | FreeRTOS and QP/C (tie) | `analyzer-flood.txt`; FreeRTOS: `rtos-p2/analyzer-flood-p2.txt` |
| lost UART bytes, reply of `stats` (486 bytes) | flood | 224 | 224 | 224 | 0 | none (all three equal) | `analyzer-flood.txt`; FreeRTOS: `rtos-p2/analyzer-flood-p2.txt` |
| replies on time (100 ms) in a burst of 20 `track` lines | burst | 8 | 9 | 8 | 20 of 20 | RTOS (wire limit about 9) | `analyzer-burst.txt` |
| CPU load, per mille | S1 | 16 | 52 | 24 | - | loop | `stats-s1-idle.txt` |
| CPU load, per mille | S2 | 34 | 72 | 46 | - | loop | `stats-s2-nominal.txt` |
| CPU load, per mille | S3 | 57 | 101 | 77 | - | loop | `stats-s3-worst.txt` |
| receive interrupt, average, cycles | S3 | 109 | 216 | 156 | - | loop | `stats-s3-worst.txt` |
| start-up: first T2 run after reset, ms | stats capture | 98.4 | 105.1 | 66.4 | <= 1,000 (FR-08) | QP | `startup.txt` |
| flash (`.text + .data`), bytes of 32,768 | - | 28,508 (87.0 %) | 32,144 (98.1 %) | 32,736 (99.9 %) | <= 32,768 | loop | `refs/sizes.txt`, build log |
| flash with `-flto` (same sources), bytes | - | 23,700 | 27,512 | 32,736 (the product is built with it; without it it does not fit) | - | loop | `refs/sizes.txt` |
| static RAM (data + bss) incl. 1,536 B linker reserve, bytes of 12,288 | - | 4,132 (33.6 %) | 10,768 (87.6 %) | 11,660 (94.9 %) | <= 12,288 | loop | `refs/sizes.txt`, build log |
| application code, lines (`tools/lr5_loc.py`) | - | 3,283 | 4,219 (+117 measurement) | 5,948 linked without `app.c` (7,130 with it; +536 measurement and variant lines) | - | loop | section 9 |
| states / transitions | - | 17 / 22 (implicit, counted in 10) | 26 / 34 (implicit) | 41 / 51 (explicit, drawn) | - | not comparable (10) | section 10 |
| mutexes / binary semaphores in the application layer | - | 0 / 0 | 3 / 3 | 0 / 0 | - | QP | section 10 |
| data shared between tasks (written by more than one task) / with an ISR | - | 0 / 3 | 5 / 3 | 0 / 3 (2 documented, 1 in the BSP) | - | QP (tasks) | section 10 |
| places to edit for one more periodic task | - | at least 4 | 2 | 1 new file plus 11 lines in 5 files | - | RTOS | section 10 |

Differences in the text, as the task asks (absolute / relative):

- **E1 in S3.** Loop 17,196 us (9 of 30 presses over the limit), FreeRTOS 928 us, QP/C 1,295 us: against the loop 16,268 us and 15,901 us less, i.e. x0.05 and x0.08. QP/C against FreeRTOS: 367 us more at the maximum, 1 us more at the median (323 and 324 us): the same order, both far inside 10,000 us. The slow presses (FreeRTOS: 928 us at 0.4 s; QP/C final build `a51bb3143645`: 1,168 us at 10.9 s, 1,295 us at 32.0 s; first QP/C build `23fc69ac443b`: 1,093 us at 10.9 s) are not explained; all the other presses are within 248 to 370 us.
- **T2 start late in S3.** Loop 19,676 us, FreeRTOS 2,392 us, QP/C 287 us: QP/C is x0.12 of FreeRTOS. FreeRTOS pays here, as the LR4 analysis found, for the print of `EVT stow` by the highest-priority task; in QP/C the same line is sent by Uart (4), below Controller (6) and Sensor (7).
- **T1 in S3.** QP/C 543 us against 3,070 us for FreeRTOS and 726 us for the loop; Sensor is the highest priority and shares the CPU with nothing above it.
- **Command time (T4).** QP/C 28,237 us, FreeRTOS 26,657 us, loop 18,356 us (limit 100,000 us). QP/C is the slowest by 1,580 us because its `cmd` figure includes the UART slices and the hand-over events (it ends at `PRINT_DONE`, qp-design.md section 11); none misses the limit.
- **Bus wait.** The loop has no shared bus (one thread); the mutex variant of the QP image (the structure of LR4) waits 598 us on average and 9,755 us at most, the Bus owner 1,976 us and 11,191 us. The owner is slower by about 1.4 ms per access (a request and a reply are two queue hand-overs and a task switch) and its maximum is bounded by the queue ahead of the request; the mutex wait is bounded only with priority inheritance (section 7).
- **Lost bytes.** QP/C 0 of 8,640 in the six flood windows. The loop lost 1,648. FreeRTOS: 0. The reply of `stats` loses 224 of 486 bytes in all three firmwares, because in each the code that drains the ring is the code that prints the reply (the same limit as in LR4, not solved by any of the three models).
- **CPU.** Kernel and framework cost: S2 3.4 % (loop), 7.2 % (FreeRTOS), 4.6 % (QP/C); S3 5.7, 10.1, 7.7 %. QP/C is x1.35 of the loop and x0.76 of FreeRTOS: the FreeRTOS figure carries the 8 ms watchdog wake-up of the event task (125 wake-ups per second) that QP/C does not have.
- **Memory.** QP/C needs 592 B more flash than FreeRTOS (+1.8 %) and 892 B more static RAM (+8.3 %); 32 B of flash are left, and the product only fits with `-flto` (section 9).
- **States.** QP/C has more states because they are written down: the loop and FreeRTOS hide the same behaviour in flag combinations, and QP/C adds two behaviours that LR3 and LR4 do not have (sensor fault and bus fault, LR5 9.3). Do not read 41 against 15 as a measure of quality.

Verdicts above are against the PRD limit first, then against each other. Where all three meet the limit with a margin the answer is "tie" or "~".

## 3. Qualitative comparison

| Property | Super loop | FreeRTOS (LR4) | QP/C on FreeRTOS (LR5) |
|---|---|---|---|
| Execution model | one loop; every part waits for the others (one SD block write holds the loop for 13 ms) | tasks that block and preempt each other; 5 tasks, priorities 1 to 5 | 7 AOs, each a task; handlers run to completion and never block; one idle task |
| Interaction | globals and flags (`app_t`), ISR sets a flag | queue, binary semaphores, mutexes, task notifications are off | events only (28 signals, 3 pools); two data sets shared with ISRs |
| Shared resources | taken in turn inside the loop | three mutexes (`state`, `sd`, `uart`); an inversion costs 83 ms against 21 ms with inheritance (LR4 7.2.1) | one owner per resource (Sensor, Controller, Bus, Uart, Console, Logger); no lock; the Bus owner has no inversion because nothing waits inside it |
| Memory for execution | one stack (about 1.1 KB used) | one stack per task: 3,840 B, heap 6,144 B | one stack per AO: 3,824 B plus idle 256 B, no heap, event pools 1,072 B |
| What decides the reaction time | the longest section of the loop (E1: up to 18 ms) | priority and the time a mutex is held | priority and the run-to-completion step of the AO that receives the event (a 30 ms step in Controller makes E1 27 ms, section 8) |
| Typical mistakes seen in this project | missed events, lost bytes, a 13 ms block write inside the loop | lost wake-up of the event task (two kernel mechanisms), a silent stack-overflow hook, inversion with the wrong primitive, log records dropped by a drain that does not flush | a blocking call in a handler (QP/C lets it compile), a long step, pools and queues sized by guess (P2 min free 2 of 4), a lost `PRINT_DONE`, a poll-only flush that dropped records, the Wokwi PRIMASK artefact |
| Description of behaviour | comments | a task diagram | state charts that match the code (`docs/statecharts/`; names are the same as in the code) |
| Entry threshold | lowest | medium | highest: events, HSM, ownership rules, and a grep gate to keep the rules |

## 4. FR status for the three firmwares

Status as in LR3 and LR4: **met** (criterion met in every measured scenario), **met with a limit** (implemented, but in the stated conditions the criterion is missed or the check is incomplete), **not reachable**. A verdict "met" needs the maximum of the worst scenario inside the limit. Function = the functional scenario of LR3 on that firmware (`tools/lr5_func.sh`, logs in `docs/captures/lr5/func/<tag>/`).

**The `log` function on QP/C.** The shared scenario `scenarios/log.yaml` (the same for the loop and FreeRTOS) waits for `CMD log OK on=1 seq=90`. On QP/C the first pass printed `seq=89 stored=80 blocks=5 dropped=0 errors=0` and stopped waiting for `seq=90` (exit code 42); there is no loss and no write error. The difference is the start time of tracking: in QP/C the first T2 starts 66.4 ms after reset, 8.6 ms after `SELFTEST END` (57.8 ms), while the scenario turns the log on 25 ms after that line plus the reply time, i.e. after the first step; in FreeRTOS the first T2 starts 62.1 ms after `SELFTEST END` (105.1 ms after reset), so every step is logged. This is a start-up difference, not a log defect, so QP/C has `scenarios/log.qp.yaml`: the same commands and delays, expecting `seq=89`, `stored=89`, the last log position `az=180 tilt=0`, and `log get 89` giving `FAIL reason=range stored=89`; `tools/lr5_func.sh` picks the variant `scenarios/<scenario>.<tag>.yaml` when it exists. Pass with the variant: PASS; `seq=89`; record 0 has `az=92 tilt=88` (FreeRTOS: `az=91 tilt=89`), so the first step is not in the log, as the explanation says. The log of the pass with the shared scenario is kept as `log.common.serial.log` (it is the rerun at 21:12; the log of the first pass at 20:22 was overwritten with the same content); `summary.txt` keeps the headers of all runs, the last one (21:22:47) with the variant.

| FR | Loop | FreeRTOS | QP/C | Evidence |
|---|---|---|---|---|
| FR-01 sensor reading (T1 <= 5 ms) | met: T1 max 726 us; passed (adc) | met: T1 max 3,070 us in S3 (LR4 saw 5.2 ms in one run); passed (adc) | met: T1 max 543 us; passed (adc) | `stats-s3-worst.txt` |
| FR-02 tracking, no missed periods | met: 0 missed in S1..S3 (5,000, 2,582, 946 runs); passed (track) | met: 0 missed; passed (track) | met: 0 missed; passed (track) | `stats-s*.txt` |
| FR-03 servo update, T2 start <= 25 ms | met with a margin of 5,324 us (late max 19,676 us); passed (servo) | met: late max 2,392 us; passed (servo) | met: late max 287 us; passed (servo) | `stats-s3-worst.txt` |
| FR-04 calibration (dead band, zero) | met; passed (calibrate) | met; passed (calibrate) | met; passed (calibrate) | `calibrate.yaml` |
| FR-05 log on SD | met with a limit: not circular, a block write holds the loop 13 ms; no card: 144 of 160 events dropped; passed (log, sdread) | met with a limit: same format limits, `dropped=144` without card; the 16-record queue loses records under a flood; passed (log, sdread) | met with a limit: same format limits, `dropped=144` without card; the Bus goes to Fault after three failed writes and retries every second; passed (log, sdread) | `stats-nosd-log.txt`, `stats-s3-worst.txt` |
| FR-06 button E1 <= 10 ms, park | met with a limit: S3 E1 max 17,196 us, 9 of 30 presses over 10 ms; passed (park) | met: E1 max 928 us (S3), 1,015 us (e1-idle); passed (park) | met with a limit: E1 max 1,295 us (S3, `s3-worst`); `e1-idle` (2 of 40 over 10 ms) and `s3-tasks` (21 of 30 over 10 ms), see 5.2, simulator artefact not proven; passed (park) | `stats-s3-worst.txt`, `stats-s3-tasks.txt`, `stats-e1-idle.txt`, `stats-park.txt` |
| FR-07 console, T4 <= 100 ms, no lost byte | met with a limit: bytes lost under a flood (1,648 of 8,640), burst of 20: 8 on time; passed (console) | met with a limit: burst 9 on time, `stats` reply loses 224 of 486; passed (console) | met with a limit: flood 0 lost, burst 8 of 20 on time (wire limit), `stats` reply loses 224 of 486; passed (console) | `analyzer-flood.txt`, `analyzer-burst.txt` |
| FR-08 start-up <= 1 s, self-test | met: first T2 run at 98.4 ms; passed (boot) | met: 105.1 ms; passed (boot) | met: 66.4 ms; passed (boot) | `startup.txt` |

No requirement is not reachable. FR-07 and FR-05 stay "met with a limit" in all three: the limits come from the log format and from the 115200 baud wire, not from the execution model.

## 5. Details

### 5.1 S1, S2, S3

| Metric | S1 loop | S1 rtos | S1 QP | S2 loop | S2 rtos | S2 QP | S3 loop | S3 rtos | S3 QP |
|---|---|---|---|---|---|---|---|---|---|
| T2 runs / missed | 5,000 / 0 | 5,002 / 0 | 5,002 / 0 | 2,582 / 0 | 2,584 / 0 | 2,584 / 0 | 946 / 0 | 948 / 0 | 948 / 0 |
| T2 start late, avg, us | 3,895 | 149 | 204 | 3,344 | 117 | 204 | 3,558 | 130 | 204 |
| T2 start late, max, us (limit 25,000) | 5,899 | 339 | 229 | 10,680 | 339 | 229 | 19,676 | 2,392 | 287 |
| T2 period, max, us | 54,005 | 50,254 | 50,049 | 59,780 | 50,254 | 50,051 | 66,848 | 52,307 | 50,107 |
| T1 sense, max, us (limit 5,000) | 629 | 672 | 483 | 763 | 672 | 595 | 726 | 3,070 | 543 |
| T2 body, max, us (with preemption) | 820 | 930 | 918 | 1,085 | 1,302 | 1,138 | 1,085 | 3,318 | 2,155 |
| T4 command, max, us (limit 100,000) | 2,313 | 2,507 | 3,214 | 11,893 | 14,791 | 14,497 | 18,356 | 26,657 | 28,237 |
| T5 block write, max, us | - | - | - | 12,649 | 13,472 | 12,632 | 12,888 | 15,630 | 14,766 |
| E1 presses / accepted | - | - | - | 4 / 4 | 4 / 4 | 4 / 4 | 30 / 30 | 30 / 30 | 30 / 30 |
| E1 stow, avg / max, us (limit 10,000) | - | - | - | 438 / 1,059 | 419 / 489 | 401 / 464 | 6,885 / 17,196 | 343 / 928 | 378 / 1,295 |
| CPU load, % | 1.6 | 5.2 | 2.4 | 3.4 | 7.2 | 4.6 | 5.7 | 10.1 | 7.7 |
| bytes lost | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| rx ring, max (of 256) | 1 | 6 | 6 | 55 | 55 | 55 | 114 | 114 | 114 |
| rx interrupt, avg, cycles | 111 | 260 | 164 | 110 | 226 | 160 | 109 | 216 | 156 |

Source: `docs/metrics/lr5/<tag>/stats-s1-idle.txt`, `stats-s2-nominal.txt`, `stats-s3-worst.txt`; the same scenario files for all three. In QP/C the periodic task starts from the tick, so its period stays within 107 us of 50,000 us even in S3 (loop: 16,848 us late). The QP/C "T2 start late" average is a constant 204 us, probably the path tick hook, time event, queue and task switch before the Sensor handler takes its stamp (not isolated); FreeRTOS shows 117 to 149 us. The T2 body of QP/C in S3 (2,155 us) is longer than in S1 (918 us), probably because the Controller step is preempted; it is wall time, not CPU time.

### 5.2 Reaction to the button (E1)

| Run | n | min | avg | median | p90 | max | over 10 ms |
|---|---|---|---|---|---|---|---|
| S3, loop | 30 | 210 | 6,885 | 4,745 | 14,651 | 17,196 | 9 |
| S3, FreeRTOS | 30 | 270 | 343 | 323 | 359 | 928 | 0 |
| S3, QP/C (final build) | 30 | 248 | 377 | 324 | 364 | 1,295 | 0 |
| S3, QP/C (first build) | 30 | 246 | 349 | 326 | 356 | 1,093 | 0 |
| S2, loop | 4 | 157 | 438 | 268 | 1,059 | 1,059 | 0 |
| S2, FreeRTOS | 4 | 345 | 418 | 420 | 489 | 489 | 0 |
| S2, QP/C (final build) | 4 | 341 | 401 | 400 | 464 | 464 | 0 |
| S2, QP/C (first build) | 4 | 278 | 334 | 299 | 460 | 460 | 0 |
| e1-idle, loop | 40 | 405 | 2,892 | 2,573 | 5,293 | 5,832 | 0 |
| e1-idle, FreeRTOS | 40 | 254 | 335 | 319 | 349 | 1,015 | 0 |
| e1-idle, QP/C (final build) | 40 | 248 | 2,558 | 324 | 787 | 45,302 | 2 |
| e1-idle, QP/C (first build) | 40 | 333 | 20,456 | 19,115 | 39,313 | 49,057 | 29 |

Values in microseconds, from the interrupt stamp to the end of the handler. In S3 the loop pays up to the length of a block write (17,196 us, 9 of 30 over the limit, median 4,745 us); FreeRTOS and QP/C hold the distribution between 246 and 378 us except one press each (928 and 1,295 us).

**The state "Controller one event behind" (QP/C).** The table lists every QP/C run that has button presses (the tag is the directory under `docs/captures/lr5/`; state = `T2 body max` over 40 ms, for the earlier `sizing` run without a statistics file: five or more presses over 10 ms). The table is reproduced by `python3 tools/lr5_census.py en`.

| run | scenario | presses | over 10 ms | E1 max, us | `T2 body max`, us | state |
|---|---|---|---|---|---|---|
| QP/C, first build (`qp-23fc`) | `s2-nominal` | 4 | 0 | 460 | 1,137 | no |
| QP/C, first build (`qp-23fc`) | `s3-worst` | 30 | 0 | 1,093 | 2,110 | no |
| QP/C, first build (`qp-23fc`) | `e1-idle` | 40 | 29 | 49,057 | 51,032 | yes, from press 3 |
| QP/C, final build (`qp`) | `s2-nominal` | 4 | 0 | 464 | 1,138 | no |
| QP/C, final build (`qp`) | `s3-worst` | 30 | 0 | 1,295 | 2,155 | no |
| QP/C, final build (`qp`) | `s3-tasks` | 30 | 21 | 49,070 | 50,981 | yes, from press 2 |
| QP/C, final build (`qp`) | `e1-idle` | 40 | 2 | 45,302 | 50,956 | yes, from press 38 |
| QP/C, shifted run (`qp-p2`) | `e1-idle-p2` | 40 | 29 | 48,713 | 50,957 | yes, from press 2 |
| QP/C, repeat 2 (`qp-r2`) | `s3-tasks` | 30 | 0 | 1,106 | 2,113 | no |
| QP/C, repeat 3 (`qp-r3`) | `s3-tasks` | 30 | 0 | 896 | 12,507 | no |
| QP/C, earlier build (step 4) (`sizing`) | `s3-worst` | 30 | 21 | 49,372 | - | yes, from press 2 |

In 4 of 10 runs of the product builds (and in one run of an earlier build) the slow presses do not come alone but as a state: from a certain press on (3, 2, 38, 2) every later press has a latency of 1 to 50 ms. Signs: (1) 126 of the 139 slow presses of these runs end at the same phase of the 50 ms grid, `(t_us + lat_us) mod 50000` = 12,131 to 12,548 us, i.e. where the `Sensor` sample reaches the `Controller` queue; (2) `T2 body max`, the time from the start of the `Sensor` sample to the end of its handling in the `Controller`, is 50,956 to 51,032 us in these runs: the normal 0.9 to 1.1 ms plus one 50 ms period, and at most 2,155 us in the runs without the state (in one, `qp-r3`, 12,507 us); (3) `T2 start late` and `T2 period` do not see it because `Sensor` measures them. So in the state every T2 sample is handled one period late, not only E1: this is a measurement of the state, not a guess. Whether a run gets into the state is decided neither by the scenario nor by the build (`e1-idle`: 3 of 3; `s2-nominal`: 0 of 2; `s3-tasks`: 1 of 3; `s3-worst`: 0 of 2). `s3-tasks` is `s3-worst` with two commands at the end (press instants in the two runs agree to within 3.5 ms) and the results are opposite; three runs of `s3-tasks` gave one state and two clean runs. FreeRTOS and the loop never got into the state in the same scenarios (`T2 body max` at most 5,550 us).

The cause is not established. The data fit a lost update of `uxMessagesWaiting` in the `Controller` queue: Wokwi ignores `PRIMASK` (see the note on the Wokwi artefact above), so an ISR (tick hook, EXTI) can enter the critical section of a task that works on the same queue; after such a loss the item sits in the queue but is not counted until the next one arrives, and the `Controller` stays one event behind; the `Console` queue behaved this way in the diagnostics of LR5 (`uxMessagesWaiting` = 0 with two items). There is no snapshot of the `Controller` queue in the state, so this is an inference by analogy. A timing-dependent defect of the firmware itself is not excluded; against it is only that the host rig that respects `PRIMASK` gives 70 us for all 40 presses of `e1-idle`, but it does not reproduce interrupts inside critical sections. The image of the runs `qp-p2`, `qp-r2`, `qp-r3` is not recorded in the run logs, and the ELF hash written by the functional run in the same build directory (`38488705e4c3`) differs from the hash of the final pass (`a51bb3143645`). This is not a code difference: an ELF holds debug tables (paths and line numbers). The product `firmware.bin` on the student's machine has sha256 `cf27465ad8dc7ea1…69ae6a60` (text 32,724, data 12, bss 11,648), and building every commit of the branch from `fd75190` to `c72e360` (`fd75190`, `f9f0242`, `ee02896`, `7cf1cac`, `91f94cb`, `c72e360`) with the same gcc 13.2.1 gives a byte-identical `firmware.bin`. So all product runs of QP/C were made on one machine code; whether `firmware/build/qp` held exactly this image at the time of each run is not logged. For FR-06 and T2 this means: in the simulator QP/C meets E1 and T2 unreliably, depending on the run; it was not checked on a board where `PRIMASK` works.

### 5.3 Console and receive buffer

| Window | loop | FreeRTOS | QP/C |
|---|---|---|---|
| X = 0 us | 0 of 1,440 | 0 of 1,440 | 0 of 1,440 |
| X = 8 us | 56 of 1,384 | 0 of 1,440 | 0 of 1,440 |
| X = 17 us | 153 of 1,287 | 0 of 1,440 | 0 of 1,440 |
| X = 34 us | 300 of 1,140 | 0 of 1,440 | 0 of 1,440 |
| X = 68 us | 521 of 919 | 0 of 1,440 | 0 of 1,440 |
| X = 100 us | 618 of 822 | 0 of 1,440 | 0 of 1,440 |
| reply of `stats` (486 bytes) | 224 of 262 | 224 of 262 | 224 of 262 |
| `sd write` (255 bytes) | 0 of 255 | 0 of 255 | 0 of 255 |
| **sum of the six flood windows** | **1,648** | **0** | **0** |

Flood: 1,440 bytes at line rate per window with an extra work item of X us between bytes (X = 0, 8, 17, 34, 68, 100); `stats-reply` and `sd-write` are the named windows of LR4. FreeRTOS: no loss in the six windows; this is the second, shifted run `flood-p2` (`tools/lr5_shift.sh flood`, tag `rtos-p2`, `docs/metrics/lr5/rtos-p2/analyzer-flood-p2.txt`); the first run stalled three times at load 34 us and gave no data. In QP/C the receive ISR only stores the byte and increments a counter; Console drains the ring every millisecond, so nothing is lost at any X. The `stats` reply loses 224 of 486 bytes in the loop and in QP/C alike: the drain and the printer are the same code path in both (in QP/C the Console AO prints through `PRINT` events but drains only when it is back in `Idle`).

Burst of 20 `track` lines: replies on time (100 ms) — loop 8, FreeRTOS 9, QP/C 8 of 20. One reply per 11,790 / 11,292 / 12,542 us end to end; the wire needs 9,882 us for 100 bytes. QP/C inserts about 2,746 us between two replies (the `PRINT_DONE` hand-over and the Console step), FreeRTOS 1,229 us, the loop 2,332 us. T2 in the burst: loop 59.3 ms, 47.3 ms, 47.3 ms, 47.3 ms, FreeRTOS 49.6 ms, 50.0 ms, 50.0 ms, 50.2 ms, QP/C 50.0 ms, 50.0 ms, 50.0 ms, 50.0 ms.

`sweep-uart` (11 windows of 192 bytes, extra work 0 to 100 us): no byte lost and no E1 or T2 violation in any of the three.

### 5.4 Long background work (`sweep-ms`)

| X | loop: T2 late max / E1 max | FreeRTOS: T2 late max / E1 max | QP/C: T2 late max / E1 max |
|---|---|---|---|
| 1 ms | 8,158 / 5,909 | 354 / 334 | 280 / 323 |
| 2 ms | 11,616 / 5,179 | 354 / 359 | 233 / 325 |
| 4 ms | 11,355 / 9,940 | 339 / 3,065 | 279 / 317 |
| 6 ms | 16,011 / 11,564 (E1 **MISSED**) | 3,739 / 344 | 280 / 328 |
| 10 ms | 20,090 / 12,405 (E1 **MISSED**) | 90 / 391 | 279 / 325 |
| 20 ms | 27,199 / 19,480 (T2 **MISSED**) (E1 **MISSED**) | 3,678 / 1,208 | 234 / 321 |
| 30 ms | 34,294 / 23,978 (T2 **MISSED**) (E1 **MISSED**) | 4,615 / 21,965 (E1 **MISSED**) | 234 / 327 |

Each row is a window with a background work item of X ms per pass (`load`), three presses; the cells are T2 start-late maximum and E1 maximum in us. The loop breaks E1 at 6 ms and T2 at 20 ms, as in LR3. QP/C stays at 233 to 280 us (T2) and 313 to 343 us (E1) up to 30 ms because `Capture` runs at priority 1 in slices of at most 0.5 ms. FreeRTOS in this pass is **not** clean: E1 3,065 us at X = 4 ms, 1,208 us at X = 20 ms and 21,965 us at X = 30 ms (one press of three), and T2 start late up to 4.6 ms; the LR4 report found no point of failure up to 30 ms. The cause is not isolated. The three outliers have no common X and the FreeRTOS `load` task sits at the lowest priority, so it points at the same simulator artefact class (an interrupted critical section of the kernel), not at the work item; the FreeRTOS firmware is the one with the 8 ms watchdog and the kernel patch, and neither bounds a 22 ms delay. The row is kept as measured.

### 5.5 Failing device, parking, start-up

| | Loop | FreeRTOS | QP/C |
|---|---|---|---|
| `nosd-log` (card wire cut, log on): T2 start late max, us | 4,203 | 339 | 238 |
| `nosd-log`: log `dropped` / `errors` | 144 / 12 | 144 / 12 | 144 / 11 |
| `nosd-log`: T4 command max, us | 10,137 | 10,593 | 12,041 |
| `park` (16 cycles): panel parked after 1,030 ms / not parked at 920 ms | 16 of 16 / 16 of 16 | 16 of 16 / 16 of 16 | 16 of 16 / 16 of 16 |
| `park`: T2 missed | 0 | 0 | 0 |
| start: first byte on the UART, ms | 3.5 | 5.2 | 5.4 |
| start: self-test report finished, ms | 46.5 | 55.8 | 62.6 |
| start: first T2 run, ms | 98.4 | 105.1 | 66.4 |

Without a card the QP/C Bus fails three operations in a row, goes to `Fault`, publishes `BUS_FAULT` and then answers every request with an error at once (so it counts 11 errors where the others count 12, and `dropped` is 144 in all three). T2 is unaffected in FreeRTOS and QP/C; in the loop the failed initialisation blocks the pass for about 4 ms once per second. QP/C starts T2 earlier than the others because the 50 ms tick of Sensor starts when the AOs start, about 16 ms after reset, while the self-test is run by Console afterwards; the self-test report ends at 62.6 ms against 46.5 ms in the loop (the SD self-test runs behind the Bus owner and the report goes through Uart).

### 5.6 One press during a card write (`stow-busy`)

The scenario starts an `sd write` and presses the button while the card is busy (the LR4 figure 2 situation). Times are from the first falling edge of the button, read from the logic analyzer capture (`tools/lr3_analyze.py`).

| | Loop | FreeRTOS | QP/C |
|---|---|---|---|
| EVENT pulse starts after the edge, us | 17,439.7 | 126.2 | 245.7 |
| EVENT pulse ends after the edge, us | 17,528.8 | 318.8 | 362.9 |
| handler length, us | 89.2 | 192.7 | 117.3 |
| firmware `lat_us`, us | 17,515 | 306 | 308 |
| new servo pulse starts after the edge, us (limit 30,000; adds up to one 20 ms PWM period) | 32,401.0 | 13,720.0 | 19,671.8 |

Capture `stow-busy-mid` (the press comes 12 ms after the `sd write 16000` command, in the middle of the card write; `scenarios/stow-busy-mid.yaml`, `docs/metrics/lr5/{rtos,qp}/analyzer-stow-busy-mid.txt`):

| `stow-busy-mid` | FreeRTOS | QP/C |
|---|---|---|
| card CS low, relative to the button edge, ms | −9.226 .. 8.301 (17.5 ms) | −8.211 .. 5.732 (13.9 ms) |
| EVENT pulse after the edge, start / end, us | 114.9 / 280.7 | 204.3 / 325.6 |
| firmware `lat_us`, us | 268 | 314 |
| first falling edge of UART TX after the button edge, ms | 1.004 | 6.448 |
| falling edges of UART TX between the button edge and the CS rise | 102 | 0 |
| new servo pulse starts after the edge, us (limit 30,000) | 3,675.9 | 9,753.0 |
| `CMD sd-write`, `us=` | 17,629 | 14,739 |

The four signs for QP/C: (1) EVENT rises 204.3 us after the edge while CS is low (low from −8.211 to +5.732 ms relative to the edge); (2) EVENT falls 325.6 us after the edge, 5.4 ms before CS rises; (3) CS is low in one uninterrupted interval of 13.9 ms that contains the edge, so the write was neither interrupted nor restarted; (4) the first falling edge on UART TX comes 6.448 ms after the button edge, 0.716 ms after CS rises, and there is no TX edge between the button edge and the CS rise (Uart is below Bus). For comparison FreeRTOS in the same scenario: EVENT 114.9 us after the edge, but the first falling edge on UART TX already 1.004 ms after it, 7.3 ms before CS rises (102 TX falling edges before the CS rise): the `EVT stow` line is printed by the event task itself (priority 5) in the middle of the write, which LR4 named as the probable cause of the larger T1 in S3 (not separately proven).

The loop starts the handler only when the write has ended (the 17.4 ms of the first column are what remained of the block write and its reply); both preemptive firmwares start it about 0.13 to 0.25 ms after the edge. QP/C is later than FreeRTOS by about 0.13 ms (a time-stamped static event, a queue hand-over and a task switch against a semaphore).

## 6. Load, stacks, queues and pools

QP/C, S3 (`tasks` and `qstat` after the run; source: docs/captures/lr5/qp/s3-tasks.serial.log).

| AO | Prio | CPU, pm | run time, ms | stack, B | peak, B | queue max / size | defer min free |
|---|---|---|---|---|---|---|---|
| Sensor | 7 | 16 | 800.8 | 512 | 376 | 1 / 8 | - |
| Controller | 6 | 10 | 481.1 | 544 | 408 | 2 / 16 | - |
| Bus | 5 | 16 | 787.0 | 496 | 356 | 1 / 8 | 5 / 5 |
| Uart | 4 | 28 | 1,337.4 | 400 | 260 | 2 / 8 | 4 / 5 |
| Console | 3 | 3 | 172.1 | 864 | 672 | 3 / 16 | 3 / 3 |
| Logger | 2 | 5 | 248.1 | 544 | 416 | 4 / 16 | 8 / 9 |
| Capture | 1 | 0 | 0.0 | 464 | 116 | 0 / 8 | - |
| IDLE | 0 | 919 | 43,754.8 | 256 | 72 | - | - |
| **sum** | | | | 3,824 | 2,604 | | |

Event pools after S3, minimum free blocks / blocks: P0 7/12, P1 3/4, P2 2/4 (P0 24 B, P1 52 B, P2 144 B). Stack figures are bytes reserved and the high-water mark of the whole run; the sum row counts the seven AOs only (the idle task is listed above it). Heap used: 0 (`STAT mem heap_used=0`, no allocator).

FreeRTOS, S3 (`tasks`), for the same table:

| AO | Prio | CPU, pm | run time, ms | stack, B | peak, B | queue max / size | defer min free |
|---|---|---|---|---|---|---|---|
| IDLE | 0 | 895 | 42,588.9 | 256 | 84 | - | - |
| **sum** | | | | 0 | 0 | | |

The AO stacks are 3,824 B for seven AOs (LR4: 3,840 B for five tasks). The measured peaks are 60 to 85 % of the reserved size, Console highest (the report line buffer and `snprintf`), which is the same ratio as LR4 (66 %). Queue lengths and deferral arrays were set from the first sizing run (S3, `docs/captures/lr5/sizing/`) plus a margin; no queue or deferral queue was ever more than 4 deep in S3 and no pool ran dry (P2 is the tightest with 2 of 4 blocks free at the worst moment, which is why the pool has 4 blocks and not 2).

## 7. Bus access: mutex against AO owner (LR5 9.3 scenario 1 and 9.2 inversion)

`fault-bus` (12 s): a stand-in client takes one SPI byte through the bus every 50 ms (243 requests), while the Logger writes blocks to the card in the background. The `hog` variants add a priority-4 task that burns 100 ms of CPU when the Logger starts a block write (the medium-priority task of the inversion scenario). The wait is measured by the client from the request to the answer (`STAT name=buswait`). The "mutex" and "binary semaphore" rows are builds of the same QP image in which the client and the Logger take the bus themselves (`-DQPF_MUTEX=1|2`), the structure of LR4; LR4 itself has no wait counter and the firmware of LR4 is not changed.

| Variant | wait min / avg / max, us | Sensor late max, us | Sensor period min .. max, us |
|---|---|---|---|
| Bus AO owner (request / reply) | 1,455 / 1,976 / 11,191 | 228 | 49,953 .. 50,047 |
| owner + hog task (100 ms) | 1,460 / 1,921 / 11,207 | 237 | 49,953 .. 50,047 |
| mutex with priority inheritance | 123 / 598 / 9,755 | 250 | 49,948 .. 50,051 |
| mutex + hog task | 124 / 753 / 11,906 | 250 | 49,950 .. 50,051 |
| binary semaphore | 118 / 582 / 9,470 | 249 | 49,950 .. 50,051 |
| binary semaphore + hog task | 119 / 1,579 / 64,793 | 15,745 | 34,474 .. 65,529 |
| owner, blocking poll loop in the handler | 1,459 / 3,602 / 25,553 | 252 | 49,929 .. 50,071 |
| owner, 5 ms blocking call in the handler | 6,094 / 6,612 / 12,140 | 231 | 49,950 .. 50,047 |

Reading, by section 5.8 of the task:

- **Owner.** A request costs at least 1,455 us: the Bus AO (5) runs only after Sensor (7) and Controller (6), and a reply is a second queue hand-over. The maximum (11,191 us) is the length of a block write already in progress: the Bus defers a request that arrives in its `Writing` state. The client never blocks, and its jitter is the same as in the other rows (late max 228 us).
- **Mutex with inheritance.** Direct access costs 123 us at best, 598 us on average. With the hog task the maximum rises only from 9,755 to 11,906 us: the lock holder (Logger, 2) inherits the client's priority and runs ahead of the hog.
- **Binary semaphore (no inheritance).** Same speed without the hog; with it the wait is **64,793 us**, the Sensor starts its tick up to 15,745 us late and the period varies from 34,474 to 65,529 us: the priority inversion of LR4 (83 ms against 21 ms there) reproduced in the new image. No tick was lost only because the delay stayed under one period.
- **A blocking call inside the owner** (`bus-poll`, `bus-5ms`) adds its whole length to every waiting client: minimum wait 6,094 us for a 5 ms call, maximum 25,553 us with a polling loop. The kernel lets such code compile and run; the model forbids it, and the grep gate (section 12 of qp-design.md) is what keeps it out of the product.

So the owner is not faster than a mutex on average (it is 3.3 times slower), and nothing in this scenario makes the Sensor miss a tick in either case except the semaphore with the hog. What the owner gives is a bound that does not depend on who else is running and does not depend on the type of lock, at the price of 1.4 ms per access; for this product the Sensor does not use the bus at all in the final design (the clients are Logger and Console), so the cost falls on a client that waits anyway.

## 8. The other scenarios of LR5 9.2 and 9.3

All runs are on the QP/C image (the product or a build variant of the same sources); the variant build and the scenario are named in the first column; logs in `docs/captures/lr5/faults/`.

| Scenario (LR5) | Variant, scenario | Measured | Reading |
|---|---|---|---|
| 9.2 priority inversion; 9.3.1 mutex against owner | `fault-bus` x 8 variants | section 7 | the owner has no inversion; the semaphore has |
| 9.2 stack overflow | `stack`, `fault-stack` | Console with a 120-word stack instead of 216 (product peak 680 B of 864): `track` runs, the first reporting command (`stats`) ends with `FATAL stack overflow in Console`, printed by the overflow hook with a direct write to the UART register; the same in three runs. The overflow is found at a task switch, after the boundary was overwritten: the hook is a last resort, not protection | |
| 9.2 starvation (an AO that never yields) | `faults`, `fault-spin` (Bus posts to itself for 300 ms) | Bus 885 pm of CPU in the window; Sensor late max 233 us and period 49,951 to 50,049 us (unaffected: Bus is below Sensor and Controller); the Console reply to `inject` comes 325.6 ms after the command (spin + 25 ms) | priority order protects what is above the spinning AO and starves what is below it, as in LR4 (there T2 was starved 287 ms because `hog` sat above `track`) |
| 9.2 / 9.3.4 queue exhaustion, ISR post | `faults`, `fault-spin2` (Bus spins 1,500 ms), `fault-isr`, `fault-qflood` | `FATAL QP error module=qf_port id=630` in `fault-spin2` (an ISR-side post to the full Logger queue of 16); `fault-qflood` and `fault-isr`: `fault-qflood` (20 static events into the 16-deep Logger queue in one Sensor step, `QACTIVE_POST`): `FATAL QP error module=qf_port id=130`, followed by `id=630` (Wokwi ignores `PRIMASK`, so a post from the tick hook runs after `Q_onError` as well, report problem 1); `fault-isr` (20 events from the tick hook, `QACTIVE_POST_FROM_ISR`): `id=630`; the `qfloodx` variant (`QACTIVE_POST_X` with margin 2): 14 events accepted, 6 refused and counted (`LOST logs=6`, `log_dropped=6`), Logger maximum fill 14 of 16, no other AO touched, no `FATAL` | `QACTIVE_POST` of a full queue ends in `Q_onError` (module `qf_port`, id 130 from a task and 630 from an ISR); the product posts only static events from ISRs and `Q_NEW_X` with a margin where a drop is acceptable (`PRINT`), so a flood costs a counter, not a crash |
| 9.2 heap exhaustion; 9.3.5 pool exhaustion | `pool1` (P0 with one block), `fault-pool1` | `CMD stats FAIL reason=timeout` (three times), `CMD log FAIL reason=timeout`; single-line commands still work; no crash | there is no heap; a pool with too few blocks starves the commands that need a second event for a reply (the print handshake needs a free block for `PRINT_DONE`) instead of stopping the system |
| 9.2 tick 1,000 and 200 Hz | `tick200`, `s3-worst` | at 200 Hz: E1 avg 312 / max 650 us (1,000 Hz: 377 / 1,295); T2 late avg 186 / max 586 us (204 / 287); T2 period 49,595 to 50,406 us; CPU 74 pm (77); no record dropped | the tick quantum of 5 ms widens the jitter to +-0.4 ms and saves 3 pm of CPU; E1 does not depend on it (it starts from the interrupt) |
| 9.3.2 blocking call in a handler | `bus-poll` (`vTaskDelay(1)` poll loop in the Bus), `bus-5ms` (5 ms wait in the Bus handler) | `bus-poll`: client wait avg 3,602 / max 25,553 us, block write seen by the Logger 28.4 to 48.0 ms (normal 12.6), `cmd` max 47.8 ms (normal 21.1); `bus-5ms`: wait min 6,094 us, Logger 21.7 ms; Sensor late max 252 and 231 us (unchanged) | the handler blocks only the owner's own queue: the clients behind it wait the whole time, while Sensor and Controller above it are not touched; the cost of the wrong code is paid by the slowest clients, which is why it is easy to miss. FreeRTOS allows the call; the model forbids it |
| 9.3.3 long RTC step | `onestep` (`load` as one step), `ctl30` (Controller burns 30 ms in the sample handler) | `onestep`: command time 34,151 us against 6,449 us, E1 283 against 257 us; `ctl30`: E1 27,085 / 17,031 / 6,971 us against 229 to 332 us on the slim build | a long step delays the events of its own AO and of everything below it, not the AOs above: at Capture (1) it is harmless for E1, at Controller (6) it breaks E1 although Controller never blocks |
| 9.3.6 unexpected event (time-out shorter than the operation) | `tmo` (5 ms), `fault-tmo` | every `sd write` and `sd read` prints its result and then `CMD sd FAIL reason=timeout` (4 FAIL lines for 4 slow commands); the next commands run normally | the late `BUS_DONE` is dropped where the state does not handle it (Console `Idle`), nothing is mistaken for the next command's answer in these runs. Weakness: `BUS_DONE` carries no correlation id, and a command can report both a result and a time-out; the order (result before FAIL) is not what the Console code suggests and is not explained |
| 9.3.7 sensor failure | product, `fault-sensor` (`inject sensor 40`) | `EVT sensor fault` 100.2 ms after the inject (two bad cycles), `EVT sensor ok` 1,900.7 ms later (40 injected cycles = 2.0 s after the inject); T2 and E1 unaffected, the Controller holds the servos (`Fault`) | the Sensor AO goes to `Fault` and publishes; subscribers react without Sensor knowing them. LR3 and LR4 have no such state: a failed read there only counts |
| 9.3.8 bus failure | product, `fault-busfail` (three `sd write 20000`) | three `sd-write FAIL step=write status=3`, `EVT bus fault` 4.6 ms after the third, a fourth write in `Fault` fails at the normal cadence (answered at once), `EVT bus ok` 998.8 ms after the fault (retry 1,000 ticks), then `sd-write OK block=16000 us=12500` | no client hangs; after recovery the exchange continues |

## 9. Memory and code size

Sizes from `arm-none-eabi-size` (text, data, bss), gcc 13.2.1, `-Os`. The loop and FreeRTOS rows are `tools/lr5_refs.sh` builds of the commits `04eed11` and `b6c3b41` (`docs/metrics/lr5/refs/sizes.txt`), the QP/C row is the product image. Flash is `.text + .data`; RAM is `.data + .bss` including the 1,536 B stack and heap reserve of the linker script.

| Build | text | data | bss | flash B (of 32,768) | RAM B (of 12,288) |
|---|---|---|---|---|---|
| loop `04eed11` | 28,416 | 92 | 4,040 | 28,508 (87.0 %) | 4,132 (33.6 %) |
| loop, `-flto` | 23,612 | 88 | 4,040 | 23,700 (72.3 %) | 4,128 |
| FreeRTOS `b6c3b41` | 32,048 | 96 | 10,672 | 32,144 (98.1 %) | 10,768 (87.6 %) |
| FreeRTOS, `-flto` | 27,420 | 92 | 10,680 | 27,512 (84.0 %) | 10,772 |
| **QP/C, product (`-flto`)** | 32,724 | 12 | 11,648 | **32,736 (99.9 %)** | **11,660 (94.9 %)** |

With the same `-flto` the FreeRTOS firmware is 27,512 B and QP/C 32,736 B: the framework, the seven AOs, the events and the state machines cost 5,224 B of flash over LR4 (19 %). The loop is 3,812 B smaller than FreeRTOS under the same flags. Without LTO the QP/C image does not fit (at step 0, with two AOs and no application code, it already filled 32,764 B); LTO saves about 4.7 KB. The 32 KB limit also forced the move to gcc 13 and a small libc replacement (`tinylibc.c`, 82 lines).

RAM, QP/C (`tools/lr5_variants.tbl` build log, qp-design.md section 8): AO stacks 3,824 B (128+136+124+100+216+136+116 words) and the idle stack 256 B; event queues 80 entries x 4 B = 320 B and deferral arrays 18 x 4 B = 72 B; event pools 288 + 208 + 576 = 1,072 B; the QP structures (seven `QActive`, each with its task control block and queue control block) are inside the AO objects; the table of subscribers is 8 entries; no heap (the 6,152 B array of LR4 is gone); 1,536 B linker reserve (main stack). Of the 11,660 B, about 4,080 B are task stacks, 1,072 B pools and 392 B queues.

Cost of one more AO (dry run on the tree with the real build: a new AO with a queue of 8, a stack of 128 words, one time event and one signal): +148 B of flash and +616 B of RAM; the image does not fit any more (32 B free). The same limit holds for a new FreeRTOS task (stack plus control block, about 0.6 KB of heap, 1,104 B left in LR4) and for a new loop step (code only).

## 10. Complexity metrics

Counted the same way for all three (LR5 8.5). **Lines of code** (`tools/lr5_loc.py`; code lines, no blanks or comments; variant and measurement code behind `QPF_*`, `RTOS_*`, `PERF_NO_INT64` counted separately): application layer `app` + `devices` + `platform` + `Core` + the OS layer.

| Tree | app | devices | platform | Core | OS layer | total | measurement and variant lines |
|---|---|---|---|---|---|---|---|
| loop | 1,031 | 924 | 612 | 716 | - | 3,283 | 0 |
| FreeRTOS | 1,182 | 1,058 | 648 | 709 | 622 (`rtos/src` 557 + `rtos/inc` 65; the kernel copy `tasks_lr4.c` is not counted) | 4,219 | 117 |
| QP/C | 1,182 (compiled, but no AO calls it; it only provides types, so the linker drops it) | 1,106 | 648 | 715 | 3,479 (`qp/src`, `qp/inc`) | 7,130; 5,948 without `app.c` | 536 (72 + 464) |

QP/C is {5948 / 3283:.2f} times the loop in lines and {5948 / 4219:.2f} times FreeRTOS: seven state machines, 28 signals with their event structs, the BSP, and the two behaviours that the other firmwares do not have (sensor fault, bus fault). The task asks for "lines of the application layer" only; the table gives both so the reader can drop `app.c`.

**States and transitions.** QP/C: from the diagrams (`docs/statecharts/`), 41 states including super-states and 51 transitions between states, without initial and internal ones; `grep -c 'Q_TRAN('` over `firmware/qp/src` finds more because it also counts initial transitions. Loop and FreeRTOS: implicit automata read from the mode variables and flag combinations of `app_t`.

| Implicit automaton (variables) | States | Transitions |
|---|---|---|
| tracker mode (`tracking`, `tracker.parked`, `tracker.stowed`, dark counter): Boot, Tracking, Parked, Stowed | 4 | 6 |
| button lock-out (`button_last` against 200 ms): Armed, Locked | 2 | 2 |
| log (`log_on`, `logger.count`, age): Off, Collecting, Flush-due | 3 | 4 |
| SD card driver (`sd.type`, init status): Uninit, Ready | 2 | 2 |
| console line assembly (`line_len`, `line_overflow`): Collecting, Discarding | 2 | 2 |
| load window (`load_active`, `load_end`): Idle, Running | 2 | 2 |
| **loop total** | **15** | **18** |
| FreeRTOS adds: 3 mutexes (free, taken), 3 binary semaphores (empty, given), the event watchdog (waiting, woken by the timer) | +14 | +14 |
| **FreeRTOS total** | **29** | **32** |

The QP/C count covers more behaviour (Sensor and Bus fault handling, the deferral states, the print and bus handshakes) than the other two, so the numbers measure what is written down, not how complex the firmware is; the loop and FreeRTOS have the same states hidden in flag combinations that nothing checks.

**Mutexes and semaphores in the application layer.** Loop 0 and 0; FreeRTOS 3 mutexes (`state`, `sd`, `uart`) and 3 binary semaphores (event, command, load); QP/C 0 and 0 (the grep gate, section 12 of qp-design.md, finds only the two variant lines in `bus.c`).

**Data shared between tasks or with an ISR.** Counted as variables written by more than one execution context. With an ISR, in all three: the button stamp and edge counter (`plat_button`), the receive ring (`plat_uart`) and the tick counter (`uwTick`): 3. Written by more than one task: loop none (one thread); FreeRTOS tracker and servos, the SD block and card, the UART transmitter: 3, each behind a mutex; QP/C none. The measurement counters (`app_meter_t`) are written by one context each and read by Console; in QP/C all three accesses go through `meter_add`, `meter_snapshot` and `meter_reset` in the BSP with a QP critical section. In QP/C the two ISR-shared sets are the documented exception E-4 of qp-design.md (single writer per counter: the ISR writes `plat_button` and the ring, the tick hook writes its own copy of the receive counter).

**Places to edit to add a periodic task** (dry run for QP/C and by reading for the others): loop at least 4 (state in `app_t`, the due-time check, the call in `app_poll`, the stats line); FreeRTOS 2 (the task function and one `add_task` line; the descriptor table is filled inside); QP/C a new source file for the AO plus about 11 lines in 5 files (signal, event type, `QActive_start` and its static storage, queue and stack arrays, the priority, the `qstat`/`tasks` hooks, the build list), and the build then no longer fits (+148 B, +616 B).

## 11. What the older firmwares still do better, and where the numbers differ from LR4

- **Loop.** Memory (flash 87.0 %, RAM 33.6 %), CPU (5.7 % in S3 against 7.7 %), receive interrupt (109 against 156 cycles), a T4 command time of 18 ms against 28 ms, code size (3,283 lines) and no inter-task bug class. It loses E1 under a block write and the start of T2.
- **FreeRTOS.** The shortest reaction to a button in the idle case (median 319 us), a command time (26,657 us in S3) between the loop and QP/C, one place for a new task. It costs more CPU than QP/C (10.1 %), the watchdog and the kernel patch.
- **QP/C.** Bounded latency regardless of the load (section 5.4), the smallest T2 jitter and T1 time, no lock and no inversion, state charts that match the code; it costs 5,224 B of flash against the FreeRTOS firmware at the same flags, 892 B of RAM, 1.4 ms per bus access, and the highest entry threshold.

Numbers of the FreeRTOS column against the LR4 report: S3 E1 max 928 against 370 us, T2 late max 2,392 against 2,421, T1 max 3,070 against 3,073, CPU 10.1 % against 10.2 %. The compiler (13.2.1 against 10.3.1) and the day differ; the shape is the same. The loop column differs likewise (E1 max 17,196 against 17,851 us). The LR4 report claimed no break point of `sweep-ms` up to 30 ms for FreeRTOS; this pass found three outliers (5.4).

## 12. Caveats

- All times are simulator times at 12 MHz; the three firmwares were measured on one stand with the same scenarios, so the differences between them are more reliable than the absolute figures. SPI (6 MHz), UART (86.7 us per byte) and the SD model are not silicon times.
- Wokwi does not honour `PRIMASK` (see section 1). It touched the FreeRTOS `flood` run and `sweep-ms` outliers, the QP/C `e1-idle` and `s3-tasks` runs and the `owner` variant of `s3-fault`. Where a result depends on it the text says so; nothing was removed from a table.
- The sample of E1 presses is 30 in S3, 40 in `e1-idle` and 4 in S2 per firmware, below the 100 of hypothesis H5 of LR3.
- The bus-wait rows for "mutex" are builds of the QP image, not the LR4 firmware; LR4 has no wait counter.
- QP/C has behaviour that the others lack (sensor fault, bus fault, 11 vs 12 card errors in `nosd-log`).
- Not measured, as in LR4: a run of more than an hour, loss of power during a write, T3 under S3 load.
