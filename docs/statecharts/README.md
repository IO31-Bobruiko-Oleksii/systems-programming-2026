# State charts of the LR5 active objects

One file per active object, drawn with Mermaid (GitHub renders the blocks; the PNG copies in
`png/` are for the Word report). The design they belong to is `docs/qp-design.md`.

| File | AO | Priority | Kind |
|---|---|---|---|
| `controller.md` | Controller | 6 | hierarchical (`Active` with `Auto` { `Tracking`, `Parked` }, `Stowed`, `Fault`) |
| `sensor.md` | Sensor | 7 | hierarchical (`Active` with `Ok`, `Degraded`, `Fault`) |
| `bus.md` | Bus | 5 | hierarchical (`Active` with `Uninit`, `Ready`, `Writing`, `Fault`) |
| `uart.md` | Uart | 4 | `Active` with `Idle`, `Sending` |
| `console.md` | Console | 3 | hierarchical (`Active` with `Idle`, `WaitReply`, `Reporting`, `SelfTest` { 6 substates }) |
| `logger.md` | Logger | 2 | hierarchical (`Active` with `Ready` { `Idle`, `Backoff` }, `Flushing`, `Reading`) |
| `capture.md` | Capture | 1 | hierarchical (`Active` with `Idle`, `Loading` { `Burning`, `Resting` }, `Timing`) |
| `sequence-s3.md` | all | | sequence diagram of scenario S3 (stow presses during SD writes) |

The interaction diagram (who posts which event to whom) is in section 3 of `docs/qp-design.md`.

Size of the model (counted from the charts, as the task asks: states including superstates;
transitions between different states without initial and internal ones): 41 states and 51
transitions in seven AOs. `grep -c 'Q_TRAN(' firmware/qp/src/*.c` gives 65 because it also finds the
initial transitions and the transitions that end in a state that is drawn once for several sources.

Conventions:

- A transition is written `EVENT [guard] / action`. `entry` and `exit` actions are in the table
  under each chart. A state not listed for an event ignores it; the tables name the events
  that are ignored on purpose (the PDF asks for them), the rest follow the QP rule that an
  unhandled event goes to the parent state and is dropped at the top.
- Code names are `<AO>_<state>` for the handlers (`Controller_tracking`, `Bus_writing`) and
  `<NAME>_SIG` for events; the charts use the short names.
- Static events and time events are never freed; pooled events are recycled by QP when the
  handler returns.

The PNG files are drawn from `src/*.mmd` (the same blocks) with the ELK layout, which keeps the
transition labels apart; GitHub may draw the blocks in the `.md` files with the default layout,
which is the same chart with more crossing lines. To redraw a PNG, put these four lines in front
of the block and use `npx @mermaid-js/mermaid-cli -i x.mmd -o x.png -s 2` (or paste it into
mermaid.live):

```
---
config:
  layout: elk
---
```
