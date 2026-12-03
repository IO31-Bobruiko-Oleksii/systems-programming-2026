# Sequence of scenario S3: a stow press during an SD write

S3 (`scenarios/s3-worst.yaml`) sends `sd write 16000` and presses the button 3 ms and 5 ms
after the command, 27 of the 30 presses fall into the 13 to 19 ms card write. LR3 missed E1 here
(18.5 ms against 10 ms); LR4 met it by priorities. This is the same case in the AO design: one
press, one write.

```mermaid
sequenceDiagram
    autonumber
    participant H as Host (wokwi-cli)
    participant RX as USART2 ISR
    participant CON as Console (3)
    participant BUS as Bus (5)
    participant BTN as EXTI ISR
    participant CTRL as Controller (6)
    participant UART as Uart (4)
    participant LOG as Logger (2)

    H->>RX: "sd write 16000" + newline (14 bytes, 1.2 ms)
    RX-)CON: RX_NOTIFY (static, FromISR)
    Note over CON: Idle: drain ring, line complete, t_ready
    CON-)BUS: BUS_REQ write-fill block 16000, replyTo Console
    Note over CON: WaitReply, CONSOLE_TMO armed
    Note over BUS: Ready to Writing: fill block, command, 512 bytes (about 1 ms)
    BUS-)BUS: BUS_POLL (16 busy-poll bytes per step)
    BTN-)CTRL: BTN_EDGE (static, FromISR), first-edge stamp kept by plat_button
    Note over CTRL,BUS: Controller (6) preempts Bus (5) in the middle of a poll step
    Note over CTRL: handler: lockout check, Stowed entry, servo update, probe EVENT low, stow_latency
    CTRL-)LOG: LOG_NOTE (stow flag)
    CTRL-)UART: PRINT "EVT stow t_us= lat_us=" (done_to NULL)
    Note over BUS: Controller is idle again, Bus continues, Uart, Console and Logger wait below it
    BUS-)BUS: BUS_POLL, BUS_POLL, ... (about 13 ms in all)
    BUS-)CON: BUS_DONE ok, us=13xxx
    Note over BUS: Writing to Ready, deferred requests recalled
    Note over UART: Bus idle, Uart (4) runs: sends the EVT stow line in 8-byte slices
    UART-)UART: TX_STEP ... line sent
    Note over CON: BUS_DONE in WaitReply: format CMD sd-write OK
    CON-)UART: PRINT "CMD sd-write OK block= us=" (done_to Console, last)
    UART-)UART: TX_STEP ... line sent
    UART-)CON: PRINT_DONE last
    Note over CON: WaitReply to Idle, cmd statistic closed
    Note over LOG: Logger (2) runs last: logger_add for the stow note, due check on the next LOGGER_POLL
```

## What the logic analyzer has to show (step 5)

The wiring of LR3 is kept (probe pins `T2`, `EVENT`, `BUSY`, SPI lines, UART TX). The capture of
`stow-busy` on the QP build is the proof of the preemption in the diagram:

1. `EVENT` rises within a few hundred microseconds of the button edge while chip select of the
   card is low (a write is in progress).
2. `EVENT` falls (servo updated) before chip select rises again: the write was preempted, not
   waited for. The time from the edge to `EVENT` low is the E1 latency (deadline 10 ms).
3. Chip select stays low through the `EVENT` pulse and rises about 13 ms after it went low: the
   write was not aborted or restarted.
4. The first UART TX byte of the `EVT stow` line comes after chip select has risen (Uart is below
   Bus), then the `CMD sd-write OK` line follows without a gap longer than one slice.

The AO timeline of the video uses the same capture with one pin per AO from the task-switch
hook (a separate diagram file, open point 3 in `docs/qp-design.md`).
