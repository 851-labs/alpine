# Incremental authoritative replay

Use [History.rebase](simulation.md) when saved inputs can be reused unchanged.
Use `begin_rebase` when a correction can change a game query such as ground
contact. Keep the player's button press and recompute contact from each
staged state before stepping.

## Kart example

The [fixture](../blood/sim/replay_tests.blood) predicts a landing at step 47.
Authority puts the kart one step above the track at step 43. It lands at 44,
so both recorded presses at 44 and 46 now give a boost.

```blood
priv fn reconcile(mut live:sim.History<Kart,Pedal>,step:u64,snapshot:Kart)
    -> bool fails { sim.Rejected } {
    let pending=live.begin_rebase(step,snapshot)
    let replay=match move pending {
        .None => return false
        .Some(r) => move r
    }
    for t in step..live.tick {
        let saved=match replay.next_input() {
            .Some(input) => input
            .None => return false
        }
        let revised=Pedal{pressed:saved.pressed,grounded:replay.current().height==0}
        replay.step(revised,drive_kart)?
    }
    let rebuilt=sim.Replay.finish(move replay)?
    live=move rebuilt
    true
}
```

For an existing C or C++ host, see the [native handle contract](native-client.md) and run `make native-client`.

Use [event reconciliation](events.md) to keep unchanged effects playing and replace only the effects that differ after a correction.

## Running across updates

- Map the snapshot to a local simulation step in game code. Keep server
  sequence numbers, wall time and snapshot freshness outside the replay.
  Each accepted step advances exactly one interval, including neutral inputs.
- `begin_rebase(t,state)` accepts `oldest() <= t <= tick`. It copies commands
  from t through the interval before the original present, in order, and
  starts a separate history at t with the original capacity. Outside that
  range it returns `.None`. At the present, finish immediately.
- Keep the replay between updates to limit work per update. Read `tick()`
  and `current()` for the pre-step query. Repeated `next_input()` calls
  return the same saved command until `step` accepts a replacement.
  A rule rejection preserves the staged state and reports the failing step.
  Stepping past the end also raises `Rejected`.
- Drop the replay to cancel. Treat its storage as read-only.
  `Replay.finish(move replay)` consumes it and raises `Rejected` at the
  first unprocessed step if incomplete. Success returns a history starting
  at t with the revised commands. The original history remains independent.
  If live prediction advanced meanwhile, account for newer inputs before
  installing the result. The captured suffix ends at the original present.
