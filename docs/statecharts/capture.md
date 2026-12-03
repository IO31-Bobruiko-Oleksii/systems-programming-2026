# Capture (priority 1)

Owner of the CPU load generator (`load us ms`) and of the `time` probe loop. It is the lowest
AO, so both only use time nobody else wants, exactly like `load` at priority 1 in LR4. The name
follows the "long operation" of the task: it is the one that must be cut into slices.

```mermaid
stateDiagram-v2
    [*] --> Active
    state Active {
        [*] --> Idle
        state Loading {
            [*] --> Burning
            Burning --> Burning : LOAD_SLICE [quota left] / burn 0.5 ms, LOAD_SLICE
            Burning --> Resting : LOAD_SLICE [pass done, run not over]
            Resting --> Burning : LOAD_PASS
        }
        Idle --> Loading : LOAD_REQ load / meter_reset, SENSOR_RESYNC, answer CMD load OK
        Loading --> Loading : LOAD_REQ load / restart the run
        Loading --> Idle : LOAD_SLICE [run over] / LOAD_DONE to Console
        Idle --> Timing : LOAD_REQ time / pairs = 0
        Timing --> Timing : LOAD_SLICE [pairs left] / 100 read pairs, LOAD_SLICE
        Timing --> Idle : LOAD_SLICE [pairs done] / PRINT CMD time OK
    }
```

## Actions

| State | entry | exit | internal events |
|---|---|---|---|
| `Active` | (initial transition) none | none | `LOAD_REQ` status: answer `CMD load OK us= active=` in any state; `LOAD_REQ` with bad arguments is refused by Console before it gets here (`FAIL reason=usage`, `range`) |
| `Idle` | none | none | none |
| `Loading` | `quota = us` microseconds of burn for this pass, `end = now + ms` | disarm `LOAD_PASS`, `LOAD_SLICE` is not pending | none |
| `Burning` | post `LOAD_SLICE` | none | `LOAD_SLICE`: busy-wait on `plat_time_cycles` for at most 0.5 ms of the quota, add the burn to `meter.busy` as LR4 did |
| `Resting` | arm `LOAD_PASS` (5 ticks, `LOAD_PASS_MS` of LR4) | none | none |
| `Timing` | `pairs = 0`, `smallest = max`, `backsteps = 0` | none | `LOAD_SLICE`: 100 pairs of `plat_time_cycles`, update `smallest` and `backsteps` |

The burn is one pass of `us` microseconds, then 5 ms of rest, as the LR4 task (`app_service_load`
then `vTaskDelay(5 ms)`); only the pass is cut into slices of at most 0.5 ms so Capture meets the
run-to-completion budget: `LOAD_REQ` (restart) and the answer to `load` without arguments are handled between
slices, and a slice never holds a higher AO (they preempt Capture at any point anyway).

## Events ignored on purpose

| State | Ignored event | Why |
|---|---|---|
| `Idle`, `Timing` | `LOAD_PASS` | the timer is only armed in `Resting` and disarmed on exit; a late one is dropped |
| `Idle`, `Resting` | `LOAD_SLICE` | a slice that was still queued when the run ended or was restarted |
| `Timing` | `LOAD_REQ` load | `FAIL reason=busy` is printed instead of restarting; `time` is a short probe |
