# Sensor (priority 7)

Owner of the ADC. Samples the four channels every 50 ms (T1, FR-01), pushes the result to the
Controller, answers the `adc` command and the ADC part of the selftest, and reports failure of
the sensor chain.

```mermaid
stateDiagram-v2
    [*] --> Active
    state Active {
        [*] --> Ok
        Ok --> Degraded : SENSOR_TICK [read failed] / fails = 1
        Degraded --> Degraded : SENSOR_TICK [read failed, fails = 1] / fails = 2
        Degraded --> Ok : SENSOR_TICK [read ok] / SAMPLE_READY
        Degraded --> Fault : SENSOR_TICK [read failed, fails = 2] / fails = 3, publish SENSOR_FAULT
        Fault --> Ok : SENSOR_TICK [read ok] / publish SENSOR_OK, SAMPLE_READY
        Ok --> Ok : SENSOR_TICK [read ok] / SAMPLE_READY
    }
```

## Actions

| State | entry | exit | internal events |
|---|---|---|---|
| `Active` | (initial transition) arm the periodic time event `SENSOR_TICK` with 50 ticks, `fails = 0`, the T2 grid base is unset | none | `ADC_REQ`: read the channels now, answer with a `PrintEvt` (`CMD adc OK raw=...` or the SELFTEST line), no effect on `fails`; `INJECT` sensor n: the next n reads count as failed; `SENSOR_RESYNC`: unset the grid base (`load` restarts the T2 grid, as in LR4) |
| `Ok` | none | none | `SENSOR_TICK` [read ok]: measure `late`, `period`, `sense`, post `SAMPLE_READY` with the start stamp |
| `Degraded` | none | none | counts failures; no `SAMPLE_READY` is posted for a failed read |
| `Fault` | none | none | still reads every period so the recovery is found within one period |

The grid: the first tick after the start or after `SENSOR_RESYNC` sets the base; the nominal
time of tick n is `base + n * 50 ticks`; `late` is the start of the handler minus the nominal
time. QP time events do not skip: if the Sensor is delayed, its ticks queue up and `late` grows,
instead of `missed` (LR4 counted skipped periods; in this build `missed` stays 0 unless the
queue overflows).

## Events ignored on purpose

| State | Ignored event | Why |
|---|---|---|
| all | `SAMPLE_READY`, `BTN_EDGE`, `BUS_*` | not sent to this AO |
| `Fault` | `SENSOR_TICK` read failed | no second `SENSOR_FAULT`; the AO is already reported as down |
| `Active` | `ADC_REQ` read failed | the command gets `FAIL status=`; the state of the sensor chain is decided by the periodic reads only |

Failure and recovery (scenario 9.3, sensor failure): the third failed read in a row (the third
period) gives `SENSOR_FAULT`; the first good read after that gives `SENSOR_OK` within one
period of 50 ms (the target is at most 100 ms).
