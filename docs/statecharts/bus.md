# Bus (priority 5)

Owner of SPI1, the chip select, the SD card and one 512-byte scratch block. Serves Logger
(flush a block, read a record) and Console (`sd init`, `sd read`, `sd write`, selftest). One
request at a time.

```mermaid
stateDiagram-v2
    [*] --> Active
    state Active {
        [*] --> Uninit
        Uninit --> Ready : BUS_REQ [init step ok] / BUS_DONE ok, publish BUS_OK if it was down
        Uninit --> Uninit : BUS_REQ [step failed, fails below 2] / BUS_DONE error, fails++
        Uninit --> Fault : BUS_REQ [step failed, fails = 2] / BUS_DONE error, fails = 3
        Ready --> Ready : BUS_REQ init, read, spi-status [step ok] / BUS_DONE
        Ready --> Ready : BUS_REQ [step failed, fails below 2] / BUS_DONE error, fails++
        Ready --> Fault : BUS_REQ [step failed, fails = 2] / BUS_DONE error, fails = 3
        Ready --> Writing : BUS_REQ write [start step ok] / send block, BUS_POLL
        Writing --> Writing : BUS_POLL [card busy] / poll 16 bytes, BUS_POLL
        Writing --> Ready : BUS_POLL [card released] / BUS_DONE ok, fails = 0
        Writing --> Ready : BUS_POLL [timeout or bad token] / BUS_DONE error, fails++
        Writing --> Writing : BUS_REQ / defer
        Fault --> Ready : BUS_RETRY [init step ok] / publish BUS_OK
        Fault --> Fault : BUS_RETRY [init step failed] / arm BUS_RETRY
        Fault --> Fault : BUS_REQ / BUS_DONE error at once
    }
```

## Actions

| State | entry | exit | internal events |
|---|---|---|---|
| `Active` | (initial transition) `fails = 0`; SPI itself was initialised by `bsp` before `QF_run` | none | `INJECT` bus n: the next n steps count as failed |
| `Uninit` | none | none | any `BUS_REQ`: run `sdcard_init` first (step E-3), then the request |
| `Ready` | recall one deferred `BUS_REQ` | none | `BUS_REQ` read: `sdcard_read_block` into the scratch block (step E-2), copy the 32-byte window and the two signature bytes into `BUS_DONE`; `BUS_REQ` spi-status: answer with the SPI init status, no bus traffic; `BUS_REQ` write-fill: fill the scratch block with `i + block` first (the `sd write` command), `BUS_REQ` write-data: send the loaned buffer |
| `Writing` | `sdcard_write_start` (command, start token, 512 bytes, CRC, data response), start of the elapsed time | chip select released, elapsed time stored for the answer, recall deferred requests | `BUS_POLL`: `sdcard_write_poll(16)` |
| `Fault` | publish `BUS_FAULT`, arm `BUS_RETRY` (1000 ticks) | disarm `BUS_RETRY` | none |

Failure counter: `fails` counts operations that failed in a row; a success sets it to 0. The
third failure moves to `Fault`, also when it is the failure of a write (`Writing` then goes to
`Fault` instead of `Ready`; not drawn to keep the chart readable). In `Fault` no card traffic happens except the `INIT` attempt of
`BUS_RETRY`, so a missing card costs one init attempt per second (the `nosd-log` scenario).

## Events ignored on purpose

| State | Ignored event | Why |
|---|---|---|
| `Ready`, `Uninit`, `Fault` | `BUS_POLL` | a stray poll event from a write that ended with an error; the write is over |
| `Writing` | `BUS_RETRY` | the retry timer is only armed in `Fault` and is disarmed on exit; a late one is dropped |

`BUS_REQ` in `Fault` is not ignored: it is answered at once with `BUS_DONE` and an error status,
so no client waits.

## Deferral

`BUS_REQ` arriving in `Writing` goes to the deferral queue (4 entries: Logger has one request
outstanding at most, Console has one, the selftest is run by Console) and is recalled on
entering `Ready`. A fifth entry cannot happen by construction; `QActive_defer` returning false
ends in `Q_onError` (queue overflow scenario 9.3, with margin in the normal build).
