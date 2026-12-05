# Logger (priority 2)

Owner of the log buffer (`logger_t`: records, block and error counters). Takes a `LOG_NOTE` from
the Controller for every movement or stow, asks the Bus to write a full block (or one that is
10 s old), reads records back for `log get`. The buffer logic stays in `logger.c`.

```mermaid
stateDiagram-v2
    [*] --> Active
    state Active {
        [*] --> Idle
        Idle --> Idle : LOG_NOTE [log on, block not full] / add note
        Idle --> Flushing : LOG_NOTE [log on, block full] / add note, BUS_REQ write-data
        Idle --> Flushing : LOGGER_POLL [log on, block due] / BUS_REQ write-data
        Idle --> Flushing : LOG_REQ flush [records pending] / BUS_REQ write-data
        Idle --> Reading : LOG_REQ get [n below stored] / BUS_REQ read
        Idle --> Backoff : BUS_FAULT
        Backoff --> Idle : LOGGER_RETRY or BUS_OK
        Backoff --> Backoff : LOG_NOTE [log on] / add note
        Backoff --> Flushing : LOG_REQ flush [records pending]
        Backoff --> Reading : LOG_REQ get [n below stored]
        Flushing --> Idle : BUS_DONE [ok] / bookkeeping, log_flush
        Flushing --> Backoff : BUS_DONE [error] or LOGGER_RETRY (watchdog)
        Flushing --> Flushing : LOG_NOTE, LOG_REQ flush or get / defer
        Reading --> Idle : BUS_DONE or LOGGER_RETRY (watchdog) / print log-get line
        Reading --> Reading : LOG_NOTE [log on] / add note
        note right of Backoff
            Idle and Backoff are substates of Ready
            (Logger_ready): LOG_NOTE, LOG_REQ flush and
            LOG_REQ get are handled there once for both
        end note
    }
```

Handlers in `firmware/qp/src/logger_ao.c`: `Logger_active` (top), `Logger_ready` (superstate of
`Idle` and `Backoff`, drawn as the note in the chart because Mermaid cannot draw a state that has
arrows to substates and to the outside at once), `Logger_idle`, `Logger_backoff`, `Logger_flushing`,
`Logger_reading`.
`Idle` and `Backoff` inherit from `Ready` (the `LOG_REQ` flush and get commands and the recall of
deferred events); `Flushing` and `Reading` are direct substates of `Active`, so a flush or read
in flight is not interrupted by a command.

## Actions

| State | entry | exit | internal events |
|---|---|---|---|
| `Active` | (initial transition) `logger_init`, `log_on = 0`, subscribe to `BUS_FAULT` and `BUS_OK`, arm the periodic time event `LOGGER_POLL` (100 ticks) | none | `LOG_REQ` on, off, status: set the flag or print `CMD log OK on= seq= stored= ...` (the LR4 line) |
| `Ready` | recall one deferred event | none | `LOG_NOTE` [log on]: add the record, recall one deferred event; `LOG_REQ` flush with nothing pending: answer `CMD log-flush OK` at once; `LOG_REQ` get out of range: `CMD log-get FAIL reason=range` |
| `Idle` | (inherited from `Ready`) | none | `LOG_NOTE` [log on]: add the record; if the block is full, flush at once (`LOGGER_POLL` is not awaited); `LOGGER_POLL`: flush if a block is due (full, or 10 s old) |
| `Backoff` | arm `LOGGER_RETRY` (`LOGGER_RETRY_MS` = 1 s) | disarm | `LOG_NOTE` [log on]: add the record (inherited) |
| `Flushing` | arm the watchdog (`LOGGER_RETRY`, 3 s), the buffer is on loan to Bus | disarm | `LOG_NOTE`, `LOG_REQ` flush and get: defer |
| `Reading` | arm the watchdog (`LOGGER_RETRY`, 3 s) | disarm | `LOG_NOTE` [log on]: add the record (the buffer is not on loan); `LOG_REQ` flush and get: defer |

On `BUS_DONE` [ok] in `Flushing` the bookkeeping is `logger_flush` of LR4 without the card write:
`saved = count`, and a full block moves `blocks`, clears the buffer and the counters. If the
request came from `log flush`, the answer `CMD log-flush OK stored= blocks= us=` is printed then.
A flush that fails (error status or the 3 s watchdog) goes through `logger_failed` and leaves for
`Backoff`.

## Events ignored on purpose

| State | Ignored event | Why |
|---|---|---|
| `Idle`, `Reading`, `Backoff`, `Flushing` | `LOG_NOTE` while `log_on = 0` | logging is off; the note is dropped as in LR4 |
| `Idle` | `LOGGER_RETRY` | the timer is disarmed on leaving `Backoff`; a late one is dropped |
| `Backoff` | `LOGGER_POLL` | no flush is attempted until `LOGGER_RETRY` or `BUS_OK`, so a missing card is not asked every 100 ms |
| `Backoff` | `BUS_FAULT` | already in the fault state |
| `Idle`, `Backoff` | `BUS_DONE` | a late answer to a request that was already abandoned |
| `Flushing`, `Reading` | `BUS_FAULT`, `BUS_OK` | the answer to the request in flight (an error `BUS_DONE` or the watchdog) decides the next state |
| `Flushing`, `Reading` | `BUS_DONE` of the other kind (read answer in `Flushing`, write answer in `Reading`) | not the answer to the request in flight |

## Deferral

`LOG_NOTE` and `LOG_REQ` get, flush are deferred in `Flushing` (8 entries: at most one note per
50 ms and one stow note per 200 ms; a block write is 11 to 15 ms, so a few at most) and
`LOG_REQ` get and flush also in `Reading`. The buffer is on loan to the Bus for the whole
`Flushing` state, so nothing may touch it. If the deferral queue overflows, `QActive_defer`
fails and the note is counted in `dropped` (the LR4 counter and the `log_dropped` count of
`stats`), not lost silently. In the step-5 pass the counter stays at 0 (S2 and S3).

An earlier version of this AO flushed only on the `LOGGER_POLL` time event (every 100 ms). A
note that arrived between the 16th record and the next poll found the block full and was dropped
by `logger_add` (`dropped` 4 in S3 and 5 in S2, against 0 in the loop and RTOS firmwares, which
flush as soon as the 16th record is added). The `Idle` handler now flushes when the block is full;
the age rule (a block that is 10 s old) stays on the poll. After the change `dropped` is 0 in S2
and S3 (problem log of the report).
