# Logger (priority 2)

Owner of the log buffer (`logger_t`: records, block and error counters). Takes a `LOG_NOTE` from
the Controller for every movement or stow, asks the Bus to write a full block (or one that is
10 s old), reads records back for `log get`. The buffer logic stays in `logger.c`.

```mermaid
stateDiagram-v2
    [*] --> Active
    state Active {
        [*] --> Idle
        Idle --> Idle : LOG_NOTE [log on] / logger_add
        Idle --> Flushing : LOGGER_POLL [log on, block due] / BUS_REQ write-data
        Idle --> Flushing : LOG_REQ flush [records pending] / BUS_REQ write-data
        Idle --> Reading : LOG_REQ get [n below stored] / BUS_REQ read
        Idle --> Backoff : BUS_FAULT
        Flushing --> Flushing : LOG_NOTE / defer
        Flushing --> Flushing : LOG_REQ get, flush / defer
        Flushing --> Idle : BUS_DONE [ok] / bookkeeping, measure log_flush
        Flushing --> Backoff : BUS_DONE [error] / logger_failed
        Reading --> Idle : BUS_DONE / decode window, PRINT log-get line
        Reading --> Reading : LOG_NOTE [log on] / logger_add
        Backoff --> Backoff : LOG_NOTE [log on] / logger_add
        Backoff --> Idle : LOGGER_RETRY or BUS_OK
    }
```

## Actions

| State | entry | exit | internal events |
|---|---|---|---|
| `Active` | (initial transition) `logger_init`, arm the periodic time event `LOGGER_POLL` (100 ticks), subscribe to `BUS_FAULT`, `BUS_OK`, `log_on = 0` | none | `LOG_REQ` on, off, status: set the flag or print `CMD log OK on= seq= stored= ...` (the LR4 line); `LOG_REQ` flush with nothing pending: answer `CMD log-flush OK` at once |
| `Idle` | recall deferred events | none | none |
| `Flushing` | lend the buffer to Bus (`BUS_REQ` write-data, block `LOGGER_FIRST_BLOCK + blocks`), stamp the start time | none | none |
| `Reading` | none (the request was sent on the transition) | none | none |
| `Backoff` | arm `LOGGER_RETRY` (1000 ticks) | disarm | none |

On `BUS_DONE` [ok] the bookkeeping is `logger_flush` of LR4 without the card write: `saved = count`,
and a full block moves `blocks`, clears the buffer and the counters. If the request came from
`log flush`, the answer `CMD log-flush OK stored= blocks= us=` is printed then.

## Events ignored on purpose

| State | Ignored event | Why |
|---|---|---|
| `Idle`, `Reading`, `Backoff`, `Flushing` | `LOG_NOTE` while `log_on = 0` | logging is off; the note is dropped as in LR4 |
| `Idle` | `LOGGER_RETRY` | the timer is disarmed on leaving `Backoff`; a late one is dropped |
| `Backoff` | `LOGGER_POLL` | no flush is attempted until `LOGGER_RETRY` or `BUS_OK`, so a missing card is not asked every 100 ms |
| `Idle`, `Backoff` | `BUS_DONE` | a late answer to a request that was already abandoned |
| `Flushing` | `BUS_FAULT`, `BUS_OK` | the answer to the request in flight (an error `BUS_DONE`) decides the next state |

## Deferral

`LOG_NOTE` and `LOG_REQ` get, flush are deferred in `Flushing` (8 entries: at most one note per
50 ms and one stow note per 200 ms; a block write is 15 to 20 ms, so a few at most). The buffer
is on loan to the Bus for the whole state, so nothing may touch it. If the deferral queue
overflows, `QActive_defer` fails and the note is counted in `dropped` (the LR4 counter), not
lost silently.
