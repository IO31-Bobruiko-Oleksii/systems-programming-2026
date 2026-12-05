# Uart (priority 4)

Owner of the USART2 transmitter. Everything that is printed goes through a `PRINT` event, so
no other AO touches the transmitter and no mutex is needed.

```mermaid
stateDiagram-v2
    [*] --> Active
    state Active {
        [*] --> Idle
        Idle --> Sending : PRINT / copy text to txbuf, TX_STEP
        Sending --> Sending : TX_STEP [bytes left] / send next 8 bytes, TX_STEP
        Sending --> Idle : TX_STEP [line sent] / PRINT_DONE to done_to
        Sending --> Sending : PRINT / defer
    }
```

## Actions

| State | entry | exit | internal events |
|---|---|---|---|
| `Active` | (initial transition) `sent = 0`, `len = 0` | none | none |
| `Idle` | recall one deferred `PRINT` | none | `PRINT_DONE` is never received here |
| `Sending` | none | none | `TX_STEP`: `plat_uart_write` of at most 8 bytes (about 0.7 ms, exception E-1); a failed write ends the line with `ok = 0` and counts `tx_errors` |

`PRINT_DONE` carries the `last` and `ok` flags of the line so Console can end a command or count
a selftest check. If `done_to` is NULL (a notice, an `EVT` line) nothing is posted.

## Events ignored on purpose

| State | Ignored event | Why |
|---|---|---|
| `Idle` | `TX_STEP` | a step event that was already queued when the line ended with an error; there is nothing left to send |
| `Active` | every other signal | Uart receives only `PRINT` and its own `TX_STEP` |

## Deferral

`PRINT` events that arrive while a line is being sent are deferred (4 entries, the same as the
number of P2 blocks, so the deferral queue cannot overflow before the pool runs out) and are
recalled one at a time on entering `Idle`. Order of lines is order of arrival.
