# Controller (priority 6)

Owner of the tracker state, both servos, the button edge stamp and the lockout. Handles T2,
T3 and E1 of `docs/tasks.md`. The logic of the dead band, the dark counter and the park rule
stays in `tracker.c` (unchanged); the state chart is the mode that logic is in.

```mermaid
stateDiagram-v2
    [*] --> Active
    state Active {
        [*] --> Auto
        state Auto {
            [*] --> Tracking
            Tracking --> Parked : SAMPLE_READY [parked_now] / servos to zero, LOG_NOTE park
            Parked --> Tracking : SAMPLE_READY [light seen] / tracker_update, servos, LOG_NOTE
        }
        state resume_choice <<choice>>
        Auto --> Stowed : BTN_EDGE [accepted] or CTRL_REQ stow
        Fault --> Stowed : BTN_EDGE [accepted] or CTRL_REQ stow
        Stowed --> resume_choice : CTRL_REQ resume
        resume_choice --> Auto : [sensor ok]
        resume_choice --> Fault : [sensor down]
        Auto --> Fault : SENSOR_FAULT
        Fault --> Auto : SENSOR_OK
    }
```

## Actions

| State | entry | exit | internal events |
|---|---|---|---|
| `Active` | (initial transition) `servo_init` for both channels, `tracker_init`, subscribe to `SENSOR_FAULT`, `SENSOR_OK` | none | `CTRL_REQ` track, button, deadband, zero, servo, servo-check, stats-reset: act and answer with a `PrintEvt`; `BTN_EDGE` rejected by the lockout: count as ignored |
| `Auto` | none | none | none |
| `Tracking` | none | none | `SAMPLE_READY` [light seen, nothing parked]: `tracker_update`, servo write, `LOG_NOTE` when a servo moved, measure `track` |
| `Parked` | none (the servos were sent to zero by the transition that led here) | none | `SAMPLE_READY` [dark]: `tracker_update` (counts, nothing moves) |
| `Stowed` | `tracker_stow`, servo write, probe `EVENT` low, measure `stow_latency`, `PRINT` of `EVT stow`, `LOG_NOTE` with the stow flag | `tracker_resume` (clears stowed, parked, dark counter) | `BTN_EDGE` [accepted]: stow again, same output as the first press (LR4 did the same); `CTRL_REQ` zero: servos follow the new zero |
| `Fault` | `sensor_ok = 0` | `sensor_ok = 1` | none |

Probe pins: `T2` high from the start of `SAMPLE_READY` handling to its end, `EVENT` high from the
start of `BTN_EDGE` handling to the servo update (both as in LR4, `plat_probe_set` and
`plat_probe_clear`).

## Events ignored on purpose

| State | Ignored event | Why |
|---|---|---|
| `Stowed` | `SAMPLE_READY` | FR-06: a stowed panel does not follow the light until `resume` (`tracker_update` returns at once when `stowed` is set); no log note is written either |
| `Fault` | `SAMPLE_READY` | the sensor is down; a late sample from before the fault is not used to move the panel |
| `Fault` | `SENSOR_FAULT` | already in the fault state |
| `Auto` (both substates) | `SENSOR_OK` | the sensor is already considered healthy |
| `Active` | `LOG_NOTE`, `BUS_*`, `PRINT_DONE` | not subscribed or never sent to this AO |

## Notes for the sequence and the report

- `BTN_EDGE` has the strictest deadline of this AO (10 ms from the edge to the servo update).
  The handler reads the stamp with `plat_button_take`, applies the 200 ms lockout (with the 2 ms
  stamp slack of LR4), stows, and only then formats and posts the output line.
- A tick that arrives while a stow is being handled waits in the Sensor queue for at most the
  stow handler (a few hundred microseconds); Sensor is above Controller, so a stow that starts
  at the same moment as a tick is delayed by the Sensor step instead (about 0.6 ms).
