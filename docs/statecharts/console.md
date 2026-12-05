# Console (priority 3)

Owner of UART RX line assembly and of the command layer: it parses a line, routes it to the AO
that owns the data, waits for the answer to leave the wire, and prints the multi-line reports.
At boot it runs the selftest (T6) through the same state `SelfTest` as the `selftest` command.

Top level (the selftest is drawn as one state here and opened in the second chart):

```mermaid
stateDiagram-v2
    direction LR
    [*] --> Active
    state Active {
        [*] --> SelfTest
        SelfTest --> Idle : done
        Idle --> SelfTest : RX_NOTIFY selftest
        Idle --> WaitReply : RX_NOTIFY owner command
        WaitReply --> Idle : PRINT_DONE last
        WaitReply --> Idle : CONSOLE_TMO
        WaitReply --> WaitReply : RX_NOTIFY defer
        Idle --> Reporting : RX_NOTIFY report, LOAD_DONE
        Reporting --> Reporting : PRINT_DONE more lines
        Reporting --> Idle : PRINT_DONE last line
        Reporting --> Reporting : RX_NOTIFY defer
    }
```

Inside `SelfTest` (the same states run at boot and for the `selftest` command):

```mermaid
stateDiagram-v2
    direction LR
    [*] --> AdcCheck
    AdcCheck --> SpiCheck : PRINT_DONE or CONSOLE_TMO
    SpiCheck --> SdCheck : BUS_DONE, PRINT spi line
    SdCheck --> Servo1Check : 2nd BUS_DONE, PRINT sd line
    Servo1Check --> Servo2Check : PRINT_DONE or CONSOLE_TMO
    Servo2Check --> Summary : PRINT_DONE or CONSOLE_TMO
    Summary --> [*] : PRINT_DONE last
```

## Actions

| State | entry | exit | internal events |
|---|---|---|---|
| `Active` | (initial transition) subscribe to `SENSOR_FAULT`, `SENSOR_OK`, `BUS_FAULT`, `BUS_OK`, `rx_bytes = 0`; then straight into `SelfTest` with `boot = 1` | none | the four published signals: format an `EVT sensor fault`, `EVT sensor ok`, `EVT bus fault`, `EVT bus ok` line and post it to Uart with `done_to = NULL` (any substate) |
| `SelfTest` | print `SELFTEST BEGIN version=1`, `passed = 0` | none | none |
| `AdcCheck` | post `ADC_REQ` (SELFTEST), arm `CONSOLE_TMO` 1 s | disarm | `PRINT_DONE` [ok]: `passed++` |
| `SpiCheck` | post `BUS_REQ` spi-status, arm `CONSOLE_TMO` | disarm | `BUS_DONE`: print `SELFTEST spi OK` or `FAIL status=`, `passed++` if ok |
| `SdCheck` | post `BUS_REQ` init, arm `CONSOLE_TMO` | disarm | first `BUS_DONE`: post `BUS_REQ` read of block 0; second `BUS_DONE`: check the signature, print `SELFTEST sd OK type= sig=` or `FAIL step=`, `passed++` if ok |
| `Servo1Check`, `Servo2Check` | post `CTRL_REQ` servo-check n, arm `CONSOLE_TMO` | disarm | `PRINT_DONE` [ok]: `passed++` |
| `Summary` | print `SELFTEST END total=5 passed= failed=`; if `boot = 0` also `CMD selftest OK` or `FAIL failed=` | `boot = 0` | none |
| `Idle` | recall deferred events (`RX_NOTIFY`, `LOAD_DONE`) | none | `RX_NOTIFY`: drain at most 64 bytes of the ring, assemble the line (`APP_LINE_MAX` 48), count `rx_bytes` and `rx_errors`; `LOAD_DONE` handled as above |
| `WaitReply` | record `t_ready` (cycle stamp of the line end), arm `CONSOLE_TMO` 5 s | disarm | `BUS_DONE` (for `sd` commands): format the reply, post `PRINT` with `done_to = Console` and `last = 1`; `PRINT_DONE` [not last] is not possible (owners send one line) |
| `Reporting` | none | none | `PRINT_DONE`: format the next line of the report (`stats`: 12 `STAT` lines and `CMD stats OK`, after a `load` run the same and then `EVT load done us= ms=`; `tasks`: one `STAT task` line per AO and idle, `STAT os`, `CMD tasks OK`; `qstat`) |

Command routing is in section 6 of `docs/qp-design.md`. The `cmd` statistic ends in `WaitReply`
exit or in the last `PRINT_DONE` of `Reporting`: it covers parsing, the owner's work and the
transmission, as the host measures it.

## Events ignored on purpose

| State | Ignored event | Why |
|---|---|---|
| `Idle` | `PRINT_DONE` | a late answer to a command that ended with `CONSOLE_TMO`; the command is already reported as failed (scenario 9.3, unexpected event) |
| `Idle` | `BUS_DONE` | the same, from a late bus answer |
| `Idle` | `CONSOLE_TMO` | the timer was disarmed on exit of the waiting state; a time-out that was already in the queue is dropped |
| `SelfTest` substates | `RX_NOTIFY`, `LOAD_DONE` | deferred, not lost; recalled when `Idle` is entered |
| `SelfTest` substates | `BUS_DONE` in `AdcCheck`, `Servo1Check`, `Servo2Check`, `Summary` | belongs to a step that already timed out |

## Deferral

`RX_NOTIFY` and `LOAD_DONE` arriving in `WaitReply`, `Reporting` or `SelfTest` go to the
deferral queue (4 entries; `RX_NOTIFY` is a static event and posts at most once until the ring
is drained, `LOAD_DONE` can only come once per run) and are recalled on entering `Idle`.
Bytes that arrive meanwhile stay in the 256-byte ring; the longest wait is one SD write plus the
reply (about 20 ms, 2 bytes per 174 us), far below the 256 bytes of the ring (22 ms at full
speed).
