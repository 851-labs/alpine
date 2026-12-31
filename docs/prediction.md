# Responsive multiplayer clients

Run `make multiplayer-latency`. A Blood server and two client processes play [Arena](multiplayer.md) on an ephemeral loopback port. Each client holds outgoing moves for 120 ms and incoming replies for 60, 80 or 100 ms in stream order. These are wall-clock delays in the applications. The proof doesn't simulate internet routing or packet loss.

Both clients must predict four moves on the input frames, undo a deliberately late move, reuse its sequence, reconcile while another input is pending, show intermediate positions for the other drone and converge on the server's board with the correct charge. `first_confirmation_ms` measures time from staging the retry to observing its effect in a snapshot. Counts and timings vary. Use `make multiplayer-test` for deterministic checks, including a wall collision with each of six snapshots omitted in turn.

## Predict the local player

Keep an explicit, copyable local projection. Use the same pure movement rule on both sides. Decide which abilities are safe to predict in the game. Keep scoring and decisions that require hidden information authoritative. Sampling can call a rule many times, so emit no sound, save or network side effects there.

```blood
let p = net.prediction<Drone,Move>(own,msg.tick,msg.applied,32)
let target = p.head()?+1
let seq = p.stage(target,Move{dx:1})?
let preview = p.sample(p.head()?,drive)?
client.send(action(seq,0,1))?
```

See [the movement rule](../examples/arena/game.blood) and [the full loop](../examples/arena/latency.blood). The callback takes prior state, destination tick and an optional command. It runs on empty ticks too. Specify the tick to sample, or use `head()` to include all pending commands. The last argument to `prediction` bounds both pending count and ticks of speculative work. Size it for server lead plus delivery time. Handle a full window before sending another input.

Call `client.poll()?` with a bounded budget each frame. It returns an optional reply and retains partial lines. `send` and the convenience `receive` can wait for I/O. Keep them off a latency-sensitive render thread.

| Event | Action |
| --- | --- |
| accepted | Call `p.accept(msg.seq,msg.tick)?`. Server scheduling replaces the estimate. Keep predicting that command until a snapshot includes it. |
| snapshot | Call `p.reconcile(msg.tick,msg.applied,own)?` with a fresh projection. Sample again to replay the remaining inputs. The accepted counter `seq` may include future work. |
| error | For a refused input call `p.reject(seq)?`. This drops the refused input and dependent suffix. The game decides what to retry. Version 1 errors carry no input ID. Track requests in stream order and drain their replies before reusing sequences. |
| reconnect | For a fresh predictor wait until the resumed seat's snapshot covers the welcome's accepted sequence. Start from that snapshot. Rebuild on a new seat or a history mismatch. |

Stale snapshots are ignored. Inconsistent acknowledgements fail without changing prediction. When a still unconfirmed target has passed, replay starts at the next tick, at most one command per tick. A game can choose a fixed future wire tick or ask for the server's next tick with zero. The room protocol and [hosting commands](hosting.md) are unchanged.

### Missing inputs on other transports

On a transport that can lose packets, define `applied` as the end of a contiguous prefix the authority has resolved. A snapshot can advance by several pending sequences, at most one per elapsed tick. The [cumulative acknowledgement test](../blood/net/prediction_tests.blood) skips a move and replaces the predicted result with the server's state. If the server is still waiting for a missing command, leave the prefix before that gap. Retransmission, expiry and the meaning of missing actions belong to the game or transport.

For games with an input per fixed simulation step and full state corrections by tick, use [History.rebase](simulation.md#correct-state-from-a-server). Reading the corrected present does no replay work.

## Display other players

Push ordered snapshots into a bounded `net.Timeline<T>` with `push(tick,value,cut)`. Set `cut` at a teleport or change of occupant. For presentation only, sample behind the simulation clock.

```blood
let pair = remote.bracket(display_tick,fraction)?
let x = net.linear(pair)
```

Use a fraction in [0,1). The bracket spans missing ticks, holds at either edge and never blends across cuts. `net.linear` handles scalars. For other types use `pair.a.value`, `pair.b.value` and `pair.weight` with a game-specific blend. Arena anchors to the first shared snapshot and buffers 200 ms at 20 Hz. A long session needs clock drift handling and a buffer tuned to its traffic.

After `make multiplayer-build`, run `build/multiplayer/arena trace >build/multiplayer/latency.json` to save a fresh run. The first client's rows contain elapsed `ms`, latest snapshot `tick`, predicted `local` and `confirmed` positions, latest `remote` and `interpolated` positions, pending count and whether the refusal has arrived. No resume values are recorded.

## Replay a recorded run

`make multiplayer-capture` runs the same delayed clients, saves the first client's trace and uses [Atelier](../blood/atelier) and FFmpeg to write `build/multiplayer/latency.mp4`. The server has no rendering dependency.

In the quarter-speed replay, the cyan drone follows local input and the purple drone follows the remote playback buffer. The gold marks show each drone's position in the latest received snapshot. Watch the first move return to zero, the next two overlap before confirmation, and the remote drone travel between stations. The renderer uses only recorded readings and holds the latest sample between updates.

For repeatable comparisons, keep the JSON. Run `build/multiplayer/scope build/multiplayer/latency.json` to stream the same 960×540 RGB24 frames again at 24 frames per second. The viewer rejects out-of-order rows and accepts up to one minute of data.
