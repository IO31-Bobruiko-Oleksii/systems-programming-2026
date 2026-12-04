# Self-test and console output format

The firmware talks over USART2 (PA2/PA3, 115200 8N1, ST-LINK virtual COM port). Every
message is one line of ASCII ending in `\r\n`. The lines are written to be read by a
person and parsed by a script: `scripts/check_selftest.sh` checks a serial log against this
page, and `tests/test_app.c` compares the firmware output with the same strings.

## 1. Start-up report

After reset the firmware prints a banner, then the self-test report:

```
Heliostat boot OK
SELFTEST BEGIN version=1
SELFTEST adc OK raw=1025,2050,3074,4095
SELFTEST spi OK
SELFTEST sd OK type=V2HC sig=55AA
SELFTEST servo1 OK pulse_us=1500
SELFTEST servo2 OK pulse_us=1500
SELFTEST END total=5 passed=5 failed=0
```

Rules:

1. `SELFTEST BEGIN version=1` opens the report, `SELFTEST END ...` closes it. The format
   version is bumped when a line changes.
2. Exactly five check lines in a fixed order: `adc`, `spi`, `sd`, `servo1`, `servo2`.
   A failed check never stops the later ones, so one report shows every problem.
3. `END` repeats the arithmetic: `total=5`, `passed` is the number of `OK` lines and
   `failed` the number of `FAIL` lines. A parser must reject an `END` line that disagrees
   with the lines above it, because that means the report was damaged in transit.
4. Lines that do not start with `SELFTEST` (the banner, anything else) are ignored by the parser.

### Check lines

| Check | OK line | FAIL line(s) |
|---|---|---|
| adc | `SELFTEST adc OK raw=<a>,<b>,<c>,<d>` four raw values 0..4095, channel order PA0, PA1, PB1, PB2 | `SELFTEST adc FAIL status=<s> at=<n>` where `at` is the channel index that failed, or `-1` if the ADC calibration failed before any conversion |
| spi | `SELFTEST spi OK` | `SELFTEST spi FAIL status=<s>` |
| sd | `SELFTEST sd OK type=<V1\|V2\|V2HC> sig=<XXXX>` where `sig` is bytes 510 and 511 of block 0 in upper-case hex (`55AA` is valid) | `SELFTEST sd FAIL step=init status=<s>`, `SELFTEST sd FAIL step=read status=<s>` or `SELFTEST sd FAIL step=signature sig=<XXXX>`. If SPI failed, the SD check fails at `step=init` without touching the bus |
| servo1, servo2 | `SELFTEST servoN OK pulse_us=<n>` after commanding neutral (90 degrees, 1500 us) | `SELFTEST servoN FAIL status=<s>`. If the PWM timer did not start, both servos fail |

### Status codes (`status=`)

| Value | Name | Meaning |
|---|---|---|
| 0 | PLAT_OK | success (never printed on a FAIL line) |
| 1 | PLAT_ERR_ARG | invalid argument |
| 2 | PLAT_ERR_TIMEOUT | no answer in time (for example no card in the slot) |
| 3 | PLAT_ERR_BUS | bus or peripheral error (for example the card returned an error token) |

## 2. Console commands

After the report the firmware reads commands from the same port. A command is one line
terminated by CR or LF; empty lines are ignored; tabs and spaces separate arguments; the
line is at most 48 characters. Every command answers with exactly one `CMD ...` line,
except `selftest`, which prints the report first, and `stats`, which prints its `STAT` lines
first.

| Command | Reply on success | Reply on failure |
|---|---|---|
| `help` | `CMD help OK commands=help,selftest,adc,servo,sd,time,track,deadband,zero,stow,resume,button,log,stats,load` | none |
| `selftest` | the report from section 1, then `CMD selftest OK failed=0` | the report, then `CMD selftest FAIL failed=<n>` |
| `adc` | `CMD adc OK raw=<a>,<b>,<c>,<d>` | `CMD adc FAIL status=<s> at=<n>` |
| `servo <1\|2> <0..180>` | `CMD servo OK ch=<c> angle=<deg> pulse_us=<us>` (1000 us at 0, 2000 us at 180) | `CMD servo FAIL reason=usage`, `reason=range` (angle above 180) or `status=<s>` |
| `sd init` | `CMD sd-init OK type=<T>` (runs the whole init sequence again) | `CMD sd-init FAIL status=<s>` |
| `sd read <block>` | `CMD sd-read OK block=<n> sig=<XXXX> first16=<32 hex digits>` | `CMD sd-read FAIL reason=usage`, or `step=init` / `step=read` with `status=<s>` |
| `sd write <block>` | `CMD sd-write OK block=<n> us=<t>`: writes 512 bytes, byte *i* = (*i* + block) mod 256; `us` is the time of the write | `CMD sd-write FAIL reason=usage`, `reason=protected` (block below 8192), or `step=init` / `step=write` with `status=<s>` |
| `sd` with a missing or unknown subcommand | none | `CMD sd FAIL reason=usage` |
| `time` | `CMD time OK hz=<f> read_cycles=<n> backsteps=<k>`: 20000 pairs of back-to-back readings of the time base; `read_cycles` is the smallest cost of one reading in cycles, `backsteps` counts pairs where the second reading was earlier | none |
| `track` | `CMD track OK az=<a> tilt=<t> band=<d> zero=<a>,<t> parked=<0\|1> stowed=<0\|1> dark=<n> runs=<n> missed=<n> errors=<n>`: current angles, dead zone, safe position, dark samples counted so far, runs of the 50 ms tracking task, releases skipped because the loop was late, runs that hit an ADC or servo error | none |
| `deadband <0..4095>` | `CMD deadband OK value=<n>` | `CMD deadband FAIL reason=usage` or `reason=range` |
| `zero <az> <tilt>` | `CMD zero OK az=<a> tilt=<t>`: sets the safe position (0..180 degrees each); a parked or stowed panel moves there at once | `CMD zero FAIL reason=usage`, `reason=range` or `status=<s>` |
| `stow` | `CMD stow OK az=<a> tilt=<t>`: moves to the safe position and holds it | `CMD stow FAIL status=<s>` |
| `resume` | `CMD resume OK`: tracking continues | none |
| `button` | `CMD button OK edges=<n> accepted=<n> ignored=<n>`: falling edges seen on the pushbutton pin, presses that stowed the panel, edges that were ignored (inside the 200 ms lockout or part of the same press) | `CMD button FAIL status=<s>` if the pin could not be started |
| `log` | `CMD log OK on=<0\|1> seq=<n> stored=<n> blocks=<n> dropped=<n> errors=<n> flushes=<n> flush_max_us=<us>`: log switch, records accepted, records on the card, full blocks written, records lost because the buffer was full, failed writes, block writes done, longest block write | none |
| `log on`, `log off` | `CMD log OK on=<0\|1>`: starts or stops recording tracking events (off after reset) | `CMD log FAIL reason=usage` |
| `log flush` | `CMD log-flush OK stored=<n> blocks=<n> us=<us>`: writes the records that are not yet on the card now | `CMD log-flush FAIL status=<s>` |
| `log get <n>` | `CMD log-get OK n=<n> t_ms=<ms> raw=<a>,<b>,<c>,<d> az=<a> tilt=<t> flags=<f> ok=<0\|1>`: record number n read back from the card, `ok=1` if its check word is right | `CMD log-get FAIL reason=usage`, `reason=range stored=<n>` or `step=<init\|read> status=<s>` |
| `stats` | twelve `STAT` lines (statistics of the loop, the tasks, the receive ring and the memory; format in [instrumentation.md](instrumentation.md)), then `CMD stats OK` | `CMD stats FAIL reason=usage` |
| `stats reset` | `CMD stats-reset OK`: clears the statistics and the counters and starts a new window; the state of the product is not touched | `CMD stats FAIL reason=usage` (any other argument) |
| `load` | `CMD load OK us=<last> active=<0\|1>`: the state of the load test | none |
| `load <us> <ms>` | `CMD load OK us=<us> ms=<ms>`: a test aid that starts a new window and makes every pass of the loop spend `<us>` microseconds in a busy wait for `<ms>` milliseconds; the window ends by itself with the `STAT` lines and `EVT load done us=<us> ms=<window>` | `CMD load FAIL reason=usage`, or `reason=range` (`<us>` above 50000, `<ms>` 0 or above 60000) |
| anything else | none | `CMD <word> FAIL reason=unknown` |
| a line longer than 48 characters | none | `CMD ? FAIL reason=too-long` |

Besides replies the firmware prints event lines on its own. `EVT stow t_us=<t> lat_us=<l>` follows a pushbutton press (falling edge on PB5) that has stowed the panel: `t_us` is the time of the edge in microseconds on the free-running time base (a 32-bit cycle counter that wraps every 357.9 s), `lat_us` the time from the edge until both servo outputs were written. `EVT stow FAIL status=<s>` means a servo write failed. `EVT load done us=<us> ms=<window>` closes a `load` window; the `STAT` lines before it have the same format as the reply of `stats` ([instrumentation.md](instrumentation.md)). A press less than 200 ms after the last accepted one is ignored and only counted.

## 2.1 Event log on the SD card (FR-05)

With `log on` every tracking run that moved a servo or parked the panel, and every accepted stow press, adds a 32-byte record to a 512-byte buffer in RAM. The buffer is written to the card when it holds 16 records, or when its oldest record not yet on the card is 10 s old (a partial block is rewritten in place when more records arrive). The log area is 4096 blocks from block 8192; when it is full new records are dropped and counted. A write that fails is not repeated for 1 s and the records stay in RAM. Writing a block blocks the main loop for about 13 ms, the longest single operation in the loop.

Record layout, little endian: bytes 0-3 record number, 4-7 time in ms since the tracking task started, 8-15 the four raw ADC values (top-left, top-right, bottom-left, bottom-right), 16 azimuth in degrees, 17 tilt in degrees, 18 flags (1 azimuth moved, 2 tilt moved, 4 parked, 8 stow press), 19-27 zero, 28-31 check word (sum of bytes 0-27 xor `0xA5A5A5A5`). Record n is in block 8192 + n / 16 at offset 32 * (n % 16).

## 2.2 Commands and event lines added in LR4 and LR5

The LR3 commands and replies above are unchanged in the FreeRTOS firmware (LR4) and in the QP/C
firmware (LR5): the host scripts of LR3 read the logs of all three. Added:

| Command | Firmware | Reply |
|---|---|---|
| `tasks` | LR4, LR5 | one `STAT task name=<n> prio=<p> run_us=<us> cpu_pm=<pm> stack=<bytes> peak=<bytes>` line per task (LR5: `Sensor`, `Control`, `Bus`, `Uart`, `Console`, `Logger`, `Capture`, and `IDLE`), then `STAT os tick_hz=<f> ticks=<n> switches=<n> log_dropped=<n>`, then `CMD tasks OK count=<n>`; `cpu_pm` is the share of the window in permille, `peak` the highest stack use in bytes |
| `qstat` | LR5 | `QUEUE <ao> max_used=<n>/<len>` for each AO (highest number of events waiting in its queue), `DEFER <ao> min_free=<n>/<len>` for Bus, Uart, Console and Logger (free places in the deferral queue, lowest value seen), `POOL <1..3> min_free=<n>/<blocks>` (free blocks of each event pool, lowest value seen), `LOST lines=<n> logs=<n>` (print lines and log notes dropped because a pool was empty), then `CMD qstat OK count=<n>` |
| `inject sensor <n>`, `inject bus <n>` | LR5 | `CMD inject OK target=<sensor\|bus> count=<n>` (`<n>` 0..60000): the next `<n>` ADC reads (Sensor) or bus operations (Bus) fail; this drives the Sensor and Bus state machines into `Fault`. `CMD inject FAIL reason=usage` for anything else |

The `STAT` lines of `stats` keep the LR3 format; the LR5 firmware prints the same twelve lines. Event lines
added in LR5, printed once per change of state:

| Line | Meaning |
|---|---|
| `EVT sensor fault` | three failed ADC reads in a row: the Sensor AO is in `Fault`; the Controller holds the servos |
| `EVT sensor ok` | the first good read after a fault |
| `EVT bus fault` | three failed bus operations in a row: the Bus AO is in `Fault` and answers every request at once with an error |
| `EVT bus ok` | the first successful card initialisation after a bus fault (retried every second) |

The words are `fault` and `ok`, not `FAIL`, because `tools/lr3_stats.py` counts every line that contains `FAIL`
outside a self-test as a failure. Fatal conditions print one line and stop the system:
`FATAL QP error module=<name> id=<n>` (`Q_onError`: a queue or a pool is full; ids 130 and 630 are a task and an
interrupt posting to a full queue) and `FATAL stack overflow in <task>` (the FreeRTOS stack hook). After the
self-test report the LR5 firmware prints nothing on its own at start-up except the banner line
`QP up tick_hz=<f> core_hz=<f> active=<n>` that precedes the report.

Builds made with `QP_DEFS` for the experiments of the LR5 report add commands that the product image does not
have (`inject qflood|qfloodx|isr|isrx|spin <n>` with `QPF_FAULTS`, `stats` with a `STAT buswait` line
after the others with `QPF_BUSCLI`); the macros are listed in `tools/lr5_variants.tbl`.

## 3. How it is checked

The tracking task starts after the self-test and runs every 50 ms without printing anything. A `servo` command sets the position from which tracking continues; `stow` holds the panel at the safe position until `resume`.

- Host tests (`make check`): `tests/test_app.c` runs the firmware logic against a fake UART and
  compares the output with the strings above, including every failure line.
- Simulator (`make flash`): the run succeeds only if the line
  `SELFTEST END total=5 passed=5 failed=0` appears within the timeout, so a failing
  check makes the target fail. The serial output is saved to `docs/screenshots/last-run-serial.log`.
- Log check: `scripts/check_selftest.sh docs/screenshots/last-run-serial.log` validates every
  line against section 1 and exits 0 (all passed), 1 (a check failed) or 2 (report missing or
  malformed). If a log holds several reports (the console command `selftest` prints another
  one), only the first is checked.
