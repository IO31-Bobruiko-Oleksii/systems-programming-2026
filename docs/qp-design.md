# LR5 design: the product as QP/C active objects

## 1. Rules taken from the task and what stays unchanged

| Rule | How this design keeps it |
|---|---|
| Every LR4 task becomes an AO; priority n of an AO is FreeRTOS priority n | section 2, seven AOs, priorities 7 to 1 |
| An AO never blocks | no `vTaskDelay`, `xSemaphoreTake`, `xQueueReceive`, `ulTaskNotifyTake`, `HAL_Delay`, flag-wait loop in AO code; waiting is a state plus an event (section 7 lists the two bounded polled hardware accesses and why they are the only exceptions) |
| Events only; no shared variables except measurement counters | section 4 (events), section 11 (the counters); the data shared with ISRs is exception E-4 of section 12 |
| One AO owns each shared resource, requests carry `replyTo` | section 5: ADC to Sensor, servos and tracker state to Controller, SPI and SD to Bus, UART TX to Uart, log buffer to Logger |
| ISRs only post, with the `FromISR` calls | section 9 |
| FreeRTOS visible only in `bsp.c`, `main.c`, hooks and the measurement code | section 12 (grep check) |
| Same functions, command interface, log formats, measurement commands as LR3 and LR4 | section 6 (every old command has an owner); new commands only: `qstat`, `inject` |
| Three firmwares measured on the same day, same bench | step 5 of the plan, not part of this file |

## 2. Active objects

Priority is the FreeRTOS priority; larger is more urgent. The order follows the deadlines of
`docs/tasks.md` (shortest deadline first) with one extra rule: an owner is never below its
clients that wait for it, unless the client is a pure fire-and-forget sender.

| AO | Prio | Serves (PRD) | Why this priority | Owns | Queue (events) | Stack (words, final) |
|---|---|---|---|---|---|---|
| `Sensor` | 7 | T1 sense, FR-01, 5 ms | shortest deadline (5 ms) and it starts the T2 chain on a fixed 50 ms grid; body is short (about 0.6 ms in LR4) | ADC | 8 | 128 |
| `Controller` | 6 | T2 track, T3 park (FR-02 to FR-04, FR-06), E1 stow (10 ms) | E1 has the strictest deadline of the work it does; it must preempt everything that talks to a slow device | tracker state, both servos, button stamps and lockout | 16 | 136 |
| `Bus` | 5 | T5 log writes, `sd` commands | owner of SPI and the SD card; its clients are Logger (2) and Console (3), so it is above both; it is deliberately below Sensor and Controller so an 11 to 15 ms card write can never delay E1 or T1 | SPI, SD card, 512-byte scratch block | 8 + defer 4 | 124 |
| `Uart` | 4 | T4 reply path, every printed line | owner of UART TX; above its client Console; its polled byte slices (0.7 ms) must yield to Sensor, Controller and Bus | UART TX, the line buffer being sent | 8 + defer 4 | 100 |
| `Console` | 3 | T4 console, T6 selftest, FR-07, FR-08 | reply deadline is 100 ms, far longer than the others; UART RX itself is protected by the ISR ring, not by priority | UART RX line assembly, command routing, the reports (`stats`, `tasks`, `qstat`, `help`) | 16 + defer 2 | 216 |
| `Logger` | 2 | T5 log, FR-05, 10 s | longest deadline of the real-time work; a late flush costs nothing but a later write | log buffer (`logger_t`), flush bookkeeping | 16 + defer 8 | 136 |
| `Capture` | 1 | `load` and `time` diagnostics | background work; it must never take time from the product, exactly like `load` at priority 1 in LR4 | the CPU burn loop, the `time` probe loop | 8 | 116 |

Idle (priority 0) is the FreeRTOS idle task with its static memory hook (64 words). Seven AOs
need `QF_MAX_ACTIVE 7U`, `configMAX_PRIORITIES 8` (`qp_config.h`, `FreeRTOSConfig.h`) and
`QF_MAX_EPOOL 3U`. The stack column shows the final sizes, set from the high-water marks of the
S3 run plus a margin; the first guesses were 96, 160, 160, 96, 256, 128 and 96 words (the
measured peaks are in `docs/comparison.md`). The deferral queues are arrays of 4 (Bus), 4 (Uart),
2 (Console) and 8 (Logger) pointers; a `QEQueue` holds one more event than its array (the front
slot), so `qstat` shows capacities 5, 5, 3 and 9.

This is a change from the numbering in the plan note of step 0 (Bus 6, Sensor 5, Controller
4): a Bus above the Controller would hold the CPU for the whole card busy phase and miss E1,
the same failure LR3 showed in S3. The 9.3 scenario "mutex vs AO owner" keeps the wrong
variant for the report (build variants `mutex` and `bsem` of `tools/lr5_variants.tbl`).

Why Sensor above Controller although E1 is the more visible deadline: T1 is 5 ms and starts
the 50 ms grid that T2 measures; the Sensor body costs at most 0.6 ms, so E1 loses at most
that much when a press falls exactly on a tick. Both numbers are far from 10 ms and they are
measured in step 5.

## 3. Interaction

```mermaid
flowchart LR
    BTN([EXTI4_15 ISR]) -- "BTN_EDGE" --> CTRL
    RXI([USART2 ISR and tick hook]) -- "RX_NOTIFY" --> CON
    SEN["Sensor (7)"] -- "SAMPLE_READY" --> CTRL["Controller (6)"]
    CTRL -- "LOG_NOTE" --> LOGR["Logger (2)"]
    LOGR -- "BUS_REQ" --> BUS["Bus (5)"]
    CON["Console (3)"] -- "BUS_REQ" --> BUS
    BUS -- "BUS_DONE" --> LOGR
    BUS -- "BUS_DONE" --> CON
    CON -- "ADC_REQ" --> SEN
    CON -- "CTRL_REQ" --> CTRL
    CON -- "LOG_REQ" --> LOGR
    CON -- "LOAD_REQ" --> CAP["Capture (1)"]
    CAP -- "LOAD_DONE" --> CON
    SEN & CTRL & LOGR & CAP & CON -- "PRINT" --> UART["Uart (4)"]
    UART -- "PRINT_DONE" --> CON
    SEN -- "SENSOR_FAULT, SENSOR_OK" --> PS(("publish"))
    BUS -- "BUS_FAULT, BUS_OK" --> PS
    PS -.-> CTRL & CON & LOGR
```

Reading rule: an arrow is one event type posted from the source to the queue of the target.
Nothing else connects two AOs. There is no call from one AO into the data of another. The
dotted arrows are the publish-subscribe path (`QActive_publish`, subscribers Controller,
Console, Logger as in section 4). Not drawn: the self posts (`BUS_POLL`, `TX_STEP`,
`LOAD_SLICE`), `SENSOR_RESYNC` and `INJECT` from Console, and the time events, which the tick
hook delivers to Sensor, Bus, Logger, Console and Capture.

## 4. Events

Signals are declared in `firmware/qp/inc/signals.h`. The four published signals come first, so
`MAX_PUB_SIG` is the size of the subscriber table: `Q_USER_SIG` is 4, the published signals are 4
to 7 and the table has 8 entries (`QActive_psInit(l_subscrSto, Q_DIM(l_subscrSto))`).

Pools (ascending block size, `QF_poolInit` once per pool in `qp_start`):

| Pool | Block | Blocks | Events | RAM |
|---|---|---|---|---|
| P0 | 24 B | 12 | everything numeric below (the largest, `CtrlReq`, `BusReq`, `LogNote` and `LoadReq`, are 24 B) | 288 B |
| P1 | 52 B | 4 | `BusDone` (52 B, carries a 32-byte window of the block that was read) | 208 B |
| P2 | 144 B | 4 | `PrintEvt` (a whole reply line, up to 128 characters, 142 B) | 576 B |

Block sizes are checked with `Q_ASSERT_STATIC(sizeof(X) <= pool block)` next to each event
type. The header of every event is `QEvt`, 8 bytes in QP/C 8.1.6 (the first design assumed 4).
The sizes of the event types (Cortex-M0+, checked with static asserts): `SampleReadyEvt` 20,
`AdcReqEvt` 16, `InjectEvt` 12, `CtrlReqEvt` 24, `BusReqEvt` 24, `BusDoneEvt` 52, `LogNoteEvt` 24,
`LogReqEvt` 20, `LoadReqEvt` 24, `LoadDoneEvt` 16, `PrintDoneEvt` 12, `PrintEvt` 144 bytes.

| Signal | Payload | From to | Kind | Handled in |
|---|---|---|---|---|
| `SENSOR_FAULT_SIG`, `SENSOR_OK_SIG` | none | Sensor to all subscribers (Controller, Console) | published, static | `Controller.Active` (to `Fault` or back), `Console.Active` (prints `EVT sensor fault` / `EVT sensor ok`) |
| `BUS_FAULT_SIG`, `BUS_OK_SIG` | none | Bus to all subscribers (Logger, Console) | published, static | `Logger.Idle` (to `Backoff`), `Logger.Backoff` (back to `Idle` on `BUS_OK`), `Console.Active` (prints `EVT bus fault` / `EVT bus ok`) |
| `SENSOR_TICK_SIG` | none | Sensor time event to Sensor, period 50 ticks | `QTimeEvt` | `Sensor.Active` |
| `SAMPLE_READY_SIG` | `t_start` (cycles), `raw[4]` | Sensor to Controller | pooled P0, 20 B | `Controller.Tracking`, `Controller.Parked`; ignored in `Stowed`, `Fault` |
| `ADC_REQ_SIG` | `done_to`, `variant` (CMD or SELFTEST) | Console to Sensor | pooled P0 | `Sensor.Active` (reply is a `PrintEvt`) |
| `SENSOR_RESYNC_SIG` | none | Console to Sensor (`load` restarts the T2 grid, as in LR4) | static | `Sensor.Active` |
| `INJECT_SIG` | `target` (SENSOR or BUS), `count` | Console to Sensor or Bus | pooled P0 | `Sensor.Active`, `Bus.Active` (next `count` operations fail; used for the failure scenarios) |
| `BTN_EDGE_SIG` | none (the ISR keeps the first-edge stamp and the edge count in `plat_button`, the handler calls `plat_button_take`) | EXTI ISR to Controller | static, `QACTIVE_POST_FROM_ISR` | `Controller.Active` |
| `CTRL_REQ_SIG` | `done_to`, `id` (TRACK, BUTTON, STOW, RESUME, DEADBAND, ZERO, SERVO, SERVO_CHECK), `variant`, `a`, `b` | Console to Controller | pooled P0 | `Controller.Active` |
| `LOG_NOTE_SIG` | `t_ms`, `raw[4]`, `az`, `tilt`, `flags` | Controller to Logger | pooled P0, 24 B | `Logger.Idle` (adds the record and flushes at once when the block is full), `Logger.Ready` (adds), `Logger.Reading` (adds); deferred in `Flushing`; dropped while logging is off |
| `LOG_REQ_SIG` | `done_to`, `id` (ON, OFF, STATUS, FLUSH, GET), `n` | Console to Logger | pooled P0 | `Logger.Active` (ON, OFF, STATUS), `Logger.Ready` (FLUSH, GET); FLUSH and GET deferred in `Flushing` and `Reading` |
| `LOGGER_POLL_SIG` | none | Logger time event, periodic 100 ticks | `QTimeEvt` | `Logger.Idle` (is a block due?); ignored in `Backoff` |
| `LOGGER_RETRY_SIG` | none | Logger time event, one shot: 1000 ticks in `Backoff` (retry), 3000 ticks in `Flushing` and `Reading` (watchdog) | `QTimeEvt` | `Logger.Backoff`, `Logger.Flushing`, `Logger.Reading` |
| `BUS_REQ_SIG` | `replyTo`, `op` (INIT, READ, WRITE_FILL, WRITE_DATA, SPI_STATUS), `block`, `data` (loan, WRITE_DATA only), `win_off`, `win_len` | Logger or Console to Bus | pooled P0, 24 B | `Bus.Uninit`, `Bus.Ready`; deferred in `Writing`; answered with an error in `Fault` |
| `BUS_DONE_SIG` | `status`, `op`, `type`, `step`, `us`, `sig[2]`, `win[32]` | Bus to `replyTo` | pooled P1, 52 B | `Logger.Flushing`, `Logger.Reading`, `Console.WaitReply`, `Console.SelfTest.*` |
| `BUS_POLL_SIG` | none | Bus to Bus (next 16 busy-poll bytes) | static, self post | `Bus.Writing` |
| `BUS_RETRY_SIG` | none | Bus time event, one shot 1000 ticks | `QTimeEvt` | `Bus.Fault` |
| `PRINT_SIG` | `done_to` (or NULL), `last`, `ok`, `text[128]` | any AO to Uart | pooled P2 | `Uart.Idle`; deferred in `Sending` |
| `PRINT_DONE_SIG` | `last`, `ok` | Uart to `done_to` (Console) | pooled P0 | `Console.WaitReply`, `Console.Reporting`, `Console.SelfTest.*`; ignored in `Idle` (late reply after a time-out) |
| `TX_STEP_SIG` | none | Uart to Uart (next 8 bytes) | static, self post | `Uart.Sending` |
| `RX_NOTIFY_SIG` | none | the USART2 ISR counts bytes, the tick hook posts it to Console (at most once until acknowledged); Console also posts it to itself when the ring is not empty | static, `QACTIVE_POST_FROM_ISR` | `Console.Idle`; deferred by `Console.Active` in the busy states (`WaitReply`, `Reporting`, `SelfTest`) |
| `CONSOLE_TMO_SIG` | none | Console time event, one shot: 5 s for a command reply, 1 s for a selftest step | `QTimeEvt` | `Console.WaitReply`, `Console.SelfTest.*` |
| `LOAD_REQ_SIG` | `done_to`, `id` (LOAD, TIME, STATUS), `us`, `ms` | Console to Capture | pooled P0 | `Capture.Idle`; `LOAD` restarts the run in `Loading` (as in LR4); `TIME` while busy is answered with `FAIL reason=busy` |
| `LOAD_SLICE_SIG` | none | Capture to Capture (next burn slice of at most 0.5 ms) | static, self post | `Capture.Burning`, `Capture.Timing` |
| `LOAD_PASS_SIG` | none | Capture time event, one shot 5 ticks (`LOAD_PASS_MS` of LR4) | `QTimeEvt` | `Capture.Resting` |
| `LOAD_DONE_SIG` | `us`, `ms` | Capture to Console | pooled P0 | `Console.Idle` (starts the `stats` report and prints `EVT load done`); deferred otherwise |

Ownership of event memory: an event is owned by the QP framework (reference counting); an AO
never keeps a pointer to a received event after its handler returns. The one loan is
`BusReq.data` for `WRITE_DATA`: Logger lends its 512-byte buffer to Bus until the matching
`BUS_DONE`; Logger defers `LOG_NOTE` for exactly that time (state `Flushing`) so the buffer is
not touched.

## 5. Resource owners

Each section lists resources, clients, protocol, owner priority and failure handling, as the
report has to.

### 5.1 ADC: Sensor

| Item | Content |
|---|---|
| Resource | ADC1, channels 0 to 3 (four photoresistors), polled conversions through `plat_adc_read` |
| Clients | Controller (receives `SAMPLE_READY` every 50 ms, pushed, no request), Console (`adc` command and the selftest, `ADC_REQ`) |
| Protocol | periodic time event drives the sampling; `ADC_REQ` is answered by a `PrintEvt` with `done_to = replyTo`; no client ever calls `plat_adc_*` |
| Owner priority | 7, above both clients |
| Failure | a failed read counts; third failure in a row posts `SENSOR_FAULT` (state `Fault`), the first good read posts `SENSOR_OK`; the Controller holds the servos while the sensor is down; `ADC_REQ` still tries a read and answers `FAIL status=` |

### 5.2 Servos and tracker state: Controller

| Item | Content |
|---|---|
| Resource | `tracker_t` (angles, dead band, zero, dark counter, parked, stowed flags), PWM channels of both servos, the button edge stamp and the lockout |
| Clients | Sensor (`SAMPLE_READY`), the button ISR (`BTN_EDGE`), Console (`CTRL_REQ`: `track`, `button`, `stow`, `resume`, `deadband`, `zero`, `servo`, servo selftest) |
| Protocol | every change of the angles is made by the Controller inside one handler; the answer to a `CTRL_REQ` is a `PrintEvt` |
| Owner priority | 6, above its only waiting client (Console, 3) |
| Failure | a failed PWM write counts in `errors` and prints `FAIL status=` as in LR4 |

### 5.3 SPI and SD card: Bus

| Item | Content |
|---|---|
| Resource | SPI1, chip select, the SD card, one 512-byte scratch block, the card type after `INIT` |
| Clients | Logger (flush a block, read a record for `log get`), Console (`sd init`, `sd read`, `sd write`, the selftest) |
| Protocol | `BUS_REQ` with `replyTo`, one request at a time; a request that arrives while a write is in progress is deferred (`QActive_defer`) and recalled when the Bus is `Ready` again; the answer is `BUS_DONE` (status, elapsed microseconds, a 32-byte window and the two signature bytes of the block just read) |
| Owner priority | 5, above both clients, below Sensor and Controller |
| Simulated card (Wokwi) | 16 384 blocks (8 MiB), type V2HC. A read beyond the last block fails after 0.47 ms (the command is answered with an error), a write beyond it fails after the whole 10 ms transfer (data response not accepted); the card keeps working afterwards. Both give `PLAT_ERR_BUS` (status 3) |
| Failure | a failed operation is answered with `status`; three failures in a row move the Bus to `Fault`: it publishes `BUS_FAULT`, answers every request at once with an error and retries `INIT` every second (`BUS_RETRY`); a success publishes `BUS_OK` and returns to `Ready` |

### 5.4 UART TX: Uart

| Item | Content |
|---|---|
| Resource | USART2 transmitter |
| Clients | every AO that prints (Controller: `EVT stow`; Sensor, Logger, Capture, Console: replies and notices) |
| Protocol | `PRINT` carries a line; Uart copies it into its own 128-byte buffer, sends it in slices of 8 bytes (about 0.7 ms each at 115200) with `TX_STEP`, then posts `PRINT_DONE` to `done_to` if there is one; while sending, further `PRINT` events are deferred |
| Owner priority | 4, above Console (the only client that waits for the end of a line) |
| Failure | a failed `plat_uart_write` ends the line and answers `PRINT_DONE` with `ok = 0`; the counter `tx_errors` shows in `qstat`. A full pool makes `Q_NEW_X` return NULL: the sender drops the line and counts it (`print_dropped`) |

### 5.5 UART RX and the command layer: Console

RX is owned by the ISR ring (256 bytes, LR4) and drained by Console only. The USART2 ISR puts the
byte in the ring and counts it (`l_rxSeq++`); it calls nothing of QP or FreeRTOS. The tick hook
(every 1 ms) compares the counter with its own copy and posts the static `RX_NOTIFY` to Console
once, then not again until Console has emptied the ring (`bsp_rx_ack`), so a flood costs at most
one event per millisecond, not one per byte. A command is therefore dispatched 0 to 1 ms after
its last byte. Console drains at most 64 bytes per step and posts `RX_NOTIFY` to itself when more
are left, and when it goes back to `Idle` with bytes in the ring. This differs from the first
design (the ISR posted the event itself): the Wokwi core takes injected interrupts inside
`cpsid i` regions, a lost update of the queue count then stalled the Console for its 5 s time-out
(section 9 and the problem log of the report). With one writer per counter (ISR: `l_rxSeq`, hook:
`l_rxSeen`) no read-modify-write is shared between two contexts.

### 5.6 Log buffer: Logger

Logger owns `logger_t` (records, block and error counters). Controller gives it records with
`LOG_NOTE`; Console reads its state with `LOG_REQ`. It never touches the card; it asks Bus.
Owner priority 2 is below Console because Logger has only fire-and-forget senders (Controller)
and one waiting client (Console, whose reply only gets later, never blocked, when Bus is busy).

## 6. Where every command goes

Console parses the line (`tokenize` and `parse_uint` of LR4, unchanged) and routes it. The
line formats of the replies are the LR4 strings, produced by the AO that knows the data.

| Command | Handled by | Request | Reply formatted by |
|---|---|---|---|
| `help` | Console | none | Console |
| `selftest` (also once at boot) | Console, state `SelfTest` | `ADC_REQ(SELFTEST)`, `BUS_REQ(SPI_STATUS)`, `BUS_REQ(INIT)` and `BUS_REQ(READ 0)`, `CTRL_REQ(SERVO_CHECK)` twice | Sensor and Controller print their `SELFTEST adc` and `SELFTEST servoN` lines; Console prints `BEGIN`, the `spi` and `sd` lines (from `BUS_DONE`), `END` and, for the command only, `CMD selftest`; the boot run is the same code, started by the initial transition of Console |
| `adc` | Sensor | `ADC_REQ` | Sensor |
| `servo`, `deadband`, `zero`, `stow`, `resume`, `track`, `button` | Controller | `CTRL_REQ` | Controller |
| `sd init`, `sd read n`, `sd write n` | Bus | `BUS_REQ` | Console from `BUS_DONE` |
| `time` | Capture | `LOAD_REQ(TIME)` (loop in slices of 100 pairs) | Capture |
| `log on`, `log off`, `log`, `log flush`, `log get n` | Logger | `LOG_REQ` | Logger |
| `stats`, `stats reset` | Console | none (reads the measurement counters; reset calls `meter_reset`) | Console |
| `load`, `load us ms` | Capture | `LOAD_REQ(STATUS)` or `LOAD_REQ(LOAD)`, plus `SENSOR_RESYNC` and `meter_reset` for the second | Capture; the end is `LOAD_DONE` to Console |
| `tasks` | Console | none (data from the BSP function that reads the run-time statistics) | Console, same `STAT task` lines as LR4 |
| `qstat` (new) | Console | none | `QUEUE <ao> max_used=n/len` (7 lines), `DEFER <ao> min_free=n/cap` (4), `POOL <n> min_free=n/blocks` (3), `LOST lines= logs=`, then `CMD qstat OK count=14` |
| `inject sensor n`, `inject bus n` (new, test only) | Sensor, Bus | `INJECT` | Console |

Not carried over: `heap`, `inv`, `starve`, `qflood`, `ctx`. `heap` reported the FreeRTOS heap of LR4, which this build does not have (the line `STAT mem` of `stats` shows `heap_used=0` and `heap_res=512`, the linker-script reserve); the command answers `CMD heap FAIL reason=unknown`. It is the one LR4 command that is dropped, and the only reader of it was the LR4 memory script. They exist only in the LR4 diagnostic build
variants of `rtos_app.c` (`RTOS_INV`, `RTOS_STARVE`, `RTOS_QFLOOD`, `RTOS_BENCH`) and have no
meaning without that code. The QP failure scenarios of section 9.3 have their own build
switches instead.

One command is in flight at a time: Console leaves `Idle` when it routes a line and returns
when the answer has left the wire (`PRINT_DONE` with `last`), so the reply order is the order
of the commands, as in LR4.

## 7. Run-to-completion budget

Rule: a handler runs at most about 1 ms. Steps longer than that are cut into slices that post
an event to the same AO. Where a hardware access is polled it is bounded and listed here.

| Work | LR4 cost | Step in LR5 | Exception |
|---|---|---|---|
| ADC, 4 channels | 0.6 ms max | one `Sensor` step | none (within the budget) |
| Track update, servo write, log note | under 0.3 ms | one `Controller` step | none |
| UART line, 13 to 130 characters | 1.1 to 11 ms polled (87 us per byte) | slices of 8 bytes, 0.69 to 0.74 ms each (probe, 216 slices) | **E-1**: each slice is a bounded busy wait on the USART flag (87 us per byte) inside `plat_uart_write`; no OS call, no `HAL_Delay`; Uart is below Sensor, Controller and Bus |
| SD read of a block | 10.2 ms (probe: 10.151 to 10.158 ms; the simulator costs about 20 us per byte of the 512-byte transfer) | one `Bus` step | **E-2**: bounded polled SPI transfer, 10.2 ms measured; Bus is below Sensor and Controller, so it holds up only Uart, Console, Logger and Capture |
| SD write of a block | 11.3 ms in all (probe: 9.92 to 9.93 ms for command, 512 bytes and data response, then 18 busy-poll bytes in 1.47 ms); 13.5 to 19 ms in LR4 with its other load | start in one step (9.9 ms), then the busy phase in `BUS_POLL` steps of 16 bytes (1.20 ms each, two steps for this card) | none for the busy phase; the first step is within **E-2** |
| SD init | 3.86 ms (probe: 3.853 to 3.864 ms) | one step | **E-3**: runs once per card (boot, retry in `Fault`); polled; 3.9 ms measured; Bus is below Sensor and Controller |
| `load us` (up to 50 ms per pass) | one burn | slices of at most 0.5 ms | none |
| `time` (20 000 read pairs) | one loop | slices of 100 pairs | none |
| UART RX drain | per byte | at most 64 bytes per step | none |

For E-1 to E-3 the report needs the measured length of the step (the step maxima of the probe
build above; `qstat` itself reports queue, deferral and pool levels, not step times) and the proof
that E1 and T1 are not delayed: the S3 run (27 of the 30 presses come 3 to 27 ms after an
`sd write` command, about half of them inside the write) and the capture `stow-busy-mid` (one
press in the middle of the write). The cut of the SD write into `BUS_POLL` steps uses
`sdcard_write_start` and `sdcard_write_poll` (added in step 2 with six host tests);
`sdcard_write_block` is now `start` plus one `poll` of the full length, so the LR3 and LR4
builds and the earlier host tests do not change.

Decided in step 2 (probe, `docs/captures/lr5/sdprobe.serial.log`): the simulated card counts its
busy phase in clocked bytes, not in simulated time. The same write polled with 16 bytes per step
back to back, with 16 bytes per step and a 1 ms pause, and with 1 byte per step and a 1 ms pause
always needed 18 polls (17 busy bytes, ready on the 18th), while the busy phase took 1.47, 2.49
and 19.2 ms. A time event that paces the polls would not shorten the CPU work (the card needs
the clocked bytes either way); it would stretch a write from 11 ms to 20 ms and give the lower
AOs only the 1.5 ms of the busy phase. So `BUS_POLL` stays a self post, in two steps of
1.2 ms and 0.15 ms for this card. The state chart does not change.

## 8. Memory: plan and final build

| Item | Plan (step 1) | Final build (`firmware/build/qp`, gcc 13.2.1, LTO) |
|---|---|---|
| Flash | at most 32 768 B | `.text` 32 724 B + `.data` 12 B = 32 736 B, 32 B free (the 32 KB limit forced LTO and the switch to gcc 13, see the problem log) |
| Static RAM (data + bss) | at most 11.5 KB of 12 KB | 11 660 B (11.4 KB, 94.9 % of 12 288 B), including the linker-script reserve for the main stack and the unused heap area |
| Stacks | 96+160+160+96+256+128+96 words for the seven AOs, 64 for idle, about 4.2 KB | 128+136+124+100+216+136+116 words = 3 824 B for the AOs plus 256 B idle = 4 080 B |
| Event queues | 8+16+8+8+16+16+8 entries, 4 B each, plus 20 deferral entries | 80 entries = 320 B; deferral arrays 4+4+2+8 = 18 entries = 72 B |
| Event pools | 1 040 B | P0 12 x 24 = 288 B, P1 4 x 52 = 208 B, P2 4 x 144 = 576 B: 1 072 B |
| QP structures | seven `QActive` with queue and task control block (about 220 B each), time events, pools | static, inside the AO structs; no heap (`STAT mem` shows `heap_used=0` and `heap_res=512`, the linker-script reserve) |

The measured stack peaks, queue maxima and pool minima of the S3 run, and the comparison with the
other two firmwares, are in `docs/comparison.md`.

## 9. Interrupts

| ISR | NVIC priority | Does | Posts |
|---|---|---|---|
| `EXTI4_15_IRQHandler` | 0 | stamps the first edge (`plat_time_cycles`), counts edges, calls the notify callback once | `BTN_EDGE` (static) to Controller with `QACTIVE_POST_FROM_ISR`, then `portYIELD_FROM_ISR` |
| `USART2_IRQHandler` | 1 | puts the byte in the 256-byte ring and increments `l_rxSeq`; no call into QP or FreeRTOS | nothing |
| `SysTick_Handler` | kernel | `vApplicationTickHook` calls `QTIMEEVT_TICK_FROM_ISR`, then compares `l_rxSeq` with `l_rxSeen` | time events; `RX_NOTIFY` (static) to Console, at most once until Console drains |

Only static events are posted from interrupts, so a pool can never be empty inside an ISR.
The Cortex-M0+ port uses PRIMASK for its critical sections, so all `FromISR` calls are legal
at any NVIC level on real hardware. The Wokwi core does not honour PRIMASK: a probe image
(`PMPROBE`, step 3i) counted 5 589 of 6 000 UART receive interrupts running with PRIMASK set and
SysTick inside every masked window of the main loop, so in the simulator every critical section
of FreeRTOS and QP can be interrupted. Two consequences are in the design: the receive interrupt
posts nothing, and the scenarios pause 20 ms before a command that follows a reply. A full Controller queue in `BTN_EDGE` ends in `Q_onError`, which is the
queue overflow scenario of 9.3; the normal build has margin (16 entries, one press per 200 ms).

Time base: tick 1000 Hz as in LR4 (`QTimeEvt` rate 0), so 50 ms is 50 ticks. The 200 Hz
variant of 9.2 is the same build with the tick constant changed.

## 10. What replaces what (LR4 to LR5)

| LR4 mechanism | LR5 mechanism |
|---|---|
| tasks `event`, `track`, `cmd`, `logger`, `load` | AOs `Controller` and `Sensor`, `Console` with `Uart`, `Logger` with `Bus`, `Capture` |
| mutex `state` around `tracker_t` | state owned by Controller, changed only by its handlers |
| mutex `sd` between `cmd` and `logger` | Bus owns SPI and the card; `BUS_REQ` and `BUS_DONE` |
| mutex `uart` (`out_lock`) | Uart owns TX; `PRINT` events |
| binary semaphores `sem_event`, `sem_cmd`, `sem_load` given from ISRs | static events `BTN_EDGE`, `RX_NOTIFY` posted from the ISRs; `LOAD_SLICE` self posts |
| queue `log_q` (16 records of 16 B) | `LOG_NOTE` events from the pool and the Logger queue; deferral during a flush |
| `vTaskDelayUntil` in `track` | periodic time event of Sensor; no skipped periods, a late tick shows as `late` |
| `xQueueReceive` with 100 ms time-out in `logger` | `LOGGER_POLL` time event |
| `vTaskDelay` in `load` | `LOAD_PASS` time event |
| 8 ms watchdog wake of the `event` task (lost wake-up mitigation) | none; the kernel fix `tasks_lr4.c` stays; the e1-idle run (40 presses) is discussed in the report, section 9.5 |
| heap_1, 6 144 B array, `CMD heap` | static allocation, pools; no `heap` command (`STAT mem`: `heap_used=0`) |
| `app_os_t` hook table | removed |
| shared `app_t` | state inside the AOs; only measurement counters are shared |
| `xTaskGetStackHighWaterMark`, `STAT task` | same, through one BSP function; AO names through `QActive_setAttr(TASK_NAME_ATTR)` |
| EVT stow printed by the event task (about 3.3 ms of polled UART at priority 5) | `PRINT` to Uart; the Controller only formats the line |

## 11. Measurement counters (the allowed shared data)

The structures `perf_stat_t` and `perf_clock_t` and the counters of `app_meter_t` stay, each
field written by one AO and read by Console for `stats`, `tasks` and `qstat`. All accesses go
through three functions in `bsp.c` (`meter_add`, `meter_snapshot`, `meter_reset`) that use the
QP critical section, so a reader never sees half of a 64-bit sum.

| Line | Written by | Definition (as in LR4) |
|---|---|---|
| `STAT name=sense` | Sensor | duration of the 4-channel read |
| `STAT name=late` | Sensor | tick handler start minus the nominal time on the 50 ms grid |
| `STAT name=period` | Sensor | time between two tick handler starts |
| `STAT name=track` | Controller | from tick handler start to the end of the Controller step for that sample |
| `STAT name=cmd` | Console | line complete to the end of the last byte of the reply (`PRINT_DONE`); this includes the owner's work and the UART, as the host measures it |
| `STAT name=log_flush` | Logger | from `BUS_REQ` to `BUS_DONE` |
| `STAT name=stow_latency` | Controller | first edge to the servo update |
| `STAT name=loop` | none | stays in the format; in an AO build there is no loop, the line shows `n=0` (LR4 did the same) |
| `STAT load`, `STAT count`, `STAT rx`, `STAT mem` | BSP and Console | busy time from the idle-task run-time counter (as the LR4 hook `busy_cycles`), counts from the shared counters, ring info from `plat_uart`, memory from `plat_mem_info` |

`qstat` (new): per AO the queue capacity, the maximum fill (seen by the queue trace hook
because `QActive_getQueueMin` is not supported by this port), the deferral queue maximum, the
pool minimum free blocks (`QF_getPoolMin`), `print_dropped`, `tx_errors` and the step maxima
of Bus and Uart. `tasks` stays as in LR4 and shows the AO names.

## 12. Grep check and the list of exceptions

The check of the task, adapted to this repository (run in step 4 and put in the report):

```sh
grep -rnE 'xSemaphore|xQueue|vTaskDelay|TaskNotify|EventGroup|xTimer' firmware/qp/src \
     --exclude=bsp.c --exclude=main.c
grep -rn 'HAL_Delay' firmware/qp/src firmware/app firmware/devices
```

Both have to print nothing. Result on the final tree: the second command prints nothing; the
first prints two lines, `bus.c:86` (`vTaskDelay(pdMS_TO_TICKS(QPF_BUS_DELAY_MS))`) and `bus.c:213`
(`vTaskDelay(1U)` in a poll loop). Both lines are inside `#ifdef QPF_BUS_DELAY_MS` and
`#ifdef QPF_BUS_POLL_BLOCK`: they are the deliberately wrong variants of 9.3 scenario 2 (a
blocking call in a handler, `tools/lr5_variants.tbl`) and are not compiled into the product
image, where no `QPF_` macro is set. The other variant code (mutex, binary semaphore, hog task)
keeps all FreeRTOS calls in `bsp.c`. Exceptions E-1 to E-4, each with its text in the report:

| Id | Where | What | Measurement that shows it is short |
|---|---|---|---|
| E-1 | `Uart` slices | polled USART flag, 8 bytes per step | probe, 216 slices: 0.69 to 0.74 ms |
| E-2 | `Bus` read and the first write step | polled SPI transfer | probe: read 10.15 to 10.16 ms, write start 9.92 to 9.93 ms; Bus is below Sensor and Controller (S3: `E1` unaffected, `docs/comparison.md`) |
| E-3 | `Bus` init | polled SD init, runs once per card | probe: 3.85 to 3.86 ms |
| E-4 | data shared with ISRs: `plat_button` (edge count, first-edge stamp), the receive ring and its counters | written in an ISR, read in an AO handler without an event | `plat_button_take` reads and clears under PRIMASK; the ring has one producer (the ISR) and one consumer (Console); `l_rxSeq` has one writer (the ISR) and `l_rxSeen` one (the tick hook) |

The `plat_*` and `sdcard` drivers are outside `firmware/qp/src` and contain the polled loops
that E-1 to E-3 name; they contain no OS call.
E-4 is the one exception to "events only": the first-edge stamp of the button has to be taken in the
interrupt (E1 is counted from the edge, not from the wake-up), and one event per received byte would make the
ISR depend on the queue (problem 1 of the report).

## 13. Files

| File | Content |
|---|---|
| `firmware/qp/inc/signals.h` | the signal enum (published signals first, then `MAX_PUB_SIG`) |
| `firmware/qp/inc/events.h` | the event structures of section 4 with the `Q_ASSERT_STATIC` size checks, pool constants |
| `firmware/qp/src/sensor.c`, `controller.c`, `bus.c`, `uart.c`, `console.c`, `logger_ao.c`, `capture.c` | one AO each: constructor, state handlers named `<AO>_<state>` (the buffer logic of `logger.c` stays in `firmware/devices`) |
| `firmware/qp/src/bsp.c` | the only file that calls FreeRTOS (besides `main.c`): task start, pools, hooks, ISR glue, the meter functions, `bsp_ms`, the task-info function for `tasks` and `qstat` |
| `firmware/qp/src/tinylibc.c` | small replacements for newlib functions, to fit the 32 KB flash |
| `firmware/devices/src/sdcard.c` | two added functions, `sdcard_write_start` and `sdcard_write_poll` (write of the data block and the busy poll in slices); `sdcard_write_block` is rewritten on top of them with the same result (+71 changed lines against the LR4 tree) |
| `firmware/devices/src/logger.c` | one added function, `logger_flushed()`: the Logger AO calls it when the block write has finished, so the buffer is cleared by the owner of the flush (+15 lines) |
| `firmware/devices/src/perf.c` | `perf_muldiv()` added; with `-DPERF_NO_INT64` (set by `build_qp.mk`) the 64-bit multiply and divide are done by two small functions, so libgcc's `__aeabi_uldivmod` and the 64-bit multiply stay out of the image (about 1 KB of flash; the host build keeps the plain code) |
| unchanged | `tracker.c`, `pots.c`, `servo.c`, `fmt.c`, `app.c` (not linked into the QP image: nothing calls it) and the `plat_*` layer; the LR3 and LR4 builds do not define `PERF_NO_INT64`, so their images are the same |

The grep check of section 12 covers `firmware/qp/src`, so all seven AO files are inside it.
The fault-variant code of 9.2 and 9.3 lives in the same files behind `QPF_*` macros (list in
`tools/lr5_variants.tbl`); none of them is defined in the product image.

## 14. Measured in step 2 and decisions that followed

1. Card busy model: decided, clocked bytes (section 7). `BUS_POLL` stays a self post.
2. `qstat` does not need the UART RX ring maximum: `STAT rx` already reports it.
3. Analyzer pins: the LR3 wiring stays for all measurements. In the product image the
   task-switch hook drives the `BUSY` pin only (high while any task but idle runs). The AO
   timeline is a separate image, `QPF_TRACEPINS` (`make build-qp QP_BUILD=build/qp-trace
   QP_DEFS=-DQPF_TRACEPINS`): the hook then writes the FreeRTOS priority of the task that is
   switched in as a 3-bit code on `D0` (bit 0, PB6), `D1` (bit 1, PB4) and `D7` (bit 2, PB3), and the
   `T2` and ADC marker pins are not driven (8 channels are all there is). `tools/lr5_timeline.py`
   decodes the code into one lane per AO. The product binary is the same with and without the
   variant sources (checked with `cmp` on `firmware.bin`); the code is behind `#ifdef`, and the new
   function is the last thing in `bsp.c` so that no `__LINE__` based assertion number moves.
   The sequence of S3 is confirmed with both: the product image with `BUTTON`, `EVENT`, `CS`,
   `TX` (`stow-busy-mid`), the trace image with the AO lanes; see
   `docs/statecharts/sequence-s3.md`.
4. The new lines `EVT bus fault`, `EVT bus ok`, `EVT sensor fault`, `EVT sensor ok`: checked,
   safe. `tools/lr3_*.py` match only `EVT stow t_us=... lat_us=...` and `EVT load done`; every
   other `EVT` line is ignored. The one trap is `lr3_stats.py`, which counts every record that is
   not a `SELFTEST` line and contains the text `FAIL`; the new lines therefore say `fault` and
   `ok`. They are printed once per state change, not once per retry.
5. Measured in step 2 (Wokwi, `docs/captures/lr5/sdprobe.serial.log`): SD init 3.85 to 3.86 ms
   (E-3); block read 10.15 to 10.16 ms (E-2); write start 9.92 to 9.93 ms (E-2) plus 1.47 ms of
   busy phase; UART slice of 8 bytes 0.69 to 0.74 ms, 216 slices (E-1). Step 5 repeats these
   with `qstat` inside the finished firmware.
6. Bus failure counter (decision for step 3): a read or write beyond the card (status 3) counts
   like any other failed operation, so three of them in a row put the Bus into `Fault`; it
   leaves `Fault` by itself with the next successful `INIT` (at most 1 s later) and publishes
   `BUS_OK`. This gives a bus-failure scenario for 9.3 without cutting a wire: three times
   `sd write 20000`.

The first probe run (`docs/captures/lr5/sdprobe-run1-block20000.serial.log`) wrote at block
20000 and every write failed with status 3 after 10 ms: the card has 16 384 blocks. It is kept
as a problem-log entry.
