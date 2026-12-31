# Fixed steps and late input in Blood

[sim](../blood/sim) is an independent Blood library with no host capabilities. Put it and your package in a Blood workspace and declare `Dep { name: "sim" }`. No C++ code, compiler plugin, display or service is required at runtime.

## Integrate a rule

```blood
@derive(Copy)
pub struct Player { x:i64 }

pub fn move_player(before:Player,turn:i64,tick:u64) -> Result<Player,str> {
    if turn< -1 || turn>1 { return .Err("turn outside the input range") }
    .Ok(Player{x:before.x+turn})
}

pub fn replay() -> Player fails { sim.Rejected } {
    let history=sim.history<Player,i64>(Player{x:0},0,120)
    history.step(0,move_player)?
    history.step(1,move_player)?
    assert history.correct(0,1,move_player)?
    history.current
}
```

The initial state, initial tick and retention capacity are independent. The rule receives the completed state at t, the command labeled t and the tick number. Return the whole next state. Compute all outputs from the same previous state. Keep presentation and effects outside the rule because corrections may call it again. Use small `Copy` states and commands. Hold asset buffers and the renderer outside history.

- `step` stages the rule result before updating the ring. A rejected command leaves the state, retained inputs and tick unchanged.
- `at(t)` reads a retained pre-step snapshot or the current state. An expired or future request returns `.None`. Use `oldest()` to find the retained boundary.
- `command(t)` returns the command retained for a completed interval. The current tick has no command yet.
- `correct(t,input,rule)` returns false outside the retained interval, including the current tick. A valid correction replaces one command and replays through the present. Only the affected suffix is staged. A rejection returns `sim.Rejected` with the failing tick and message and commits none of the suffix. On expired input, obtain a new authoritative snapshot.
- Capacity zero keeps only the present and still accepts steps. Positive capacity uses a circular buffer. Treat its storage, head, capacity and tick as read-only.
- `sim.Clock{}` defaults to 60 Hz and eight catch-up steps. Call `advance(elapsed_ns)` once per presentation frame, step that many times and read `fraction()` for interpolation. Negative or zero elapsed time advances nothing. Positive rates and caps are required. It discards excess whole steps while retaining the fractional remainder. Keep elapsed time out of the simulation rule.

## Correct state from a server

A completed snapshot at tick 42 already includes all inputs through 41. Replacing that state and replaying later inputs is a single operation.

```blood
let applied = history.rebase(42,authoritative,move_player)?
if applied {
    let present = history.current
    // Present is ready for the next tick or for rendering.
}
```

- A successful rebase replaces the snapshot at 42, retires all earlier inputs and replays commands from 42 up to the previous present. The present tick and retention capacity stay unchanged. Read `current` repeatedly without running the simulation again.
- The first retained tick and the present are both valid. A present-tick correction clears history and needs no replay, even with capacity zero. An expired or future tick returns false. A rejecting rule leaves every state and input intact and reports the first failing tick.
- The history clock may count resolved commands independently of server frames. With one-based command IDs and an initial tick of zero, the state after command N belongs at N and input slot N holds command N+1. An authority may resolve several commands or none in a single server frame.
- Track the last server tick and its revision in your game. Ignore duplicates and older snapshots. A second correction at the same retained tick is allowed. If a gap exceeds the retained history, request a fresh baseline and explicitly rebuild the prediction window.
- If a correction changes a query such as ground contact, use [incremental replay](replay.md). Read the original command and the staged position, refresh the query and supply the revised input before advancing.
- Store every simulation interval, including a neutral or held input on steps without new events. Keep presentation effects separate from simulation. The [emitter tests](../blood/sim/rebase_tests.blood) replay a charge and release after a bad forecast, compare each retained state to a clean run and exercise wraparound and rejected replay.
- Use `correct` to replace one input. Use `rebase` for fixed-step state correction. Use [net.Prediction](prediction.md) for sparse commands with server scheduling and cumulative sequence numbers. These data structures have no transport dependency.

## Place actors on a tick

Use [deterministic spawn selection](spawn.md) for planar sites. The game supplies stable IDs, eligible sites and priorities. The selector checks occupied space and breaks ties by site ID.

## Check the migration

```sh
make sim-test
make -j2 parity
```

The [Blood Orbit host](../examples/orbit/parity) imports the same input and Orbit rules used behind the existing C exports. It runs the [instrumented native test](../tests/orbit.cpp) with `--trace` and compares angle, pulse wave and age, points, combo, result and hits after every step. The ordinary native test output stays unchanged. The trace contains 100 predicted rows, one correction of input 98, nine clock advances and 1,420 gameplay rows. A mismatched row fails with both versions. An injected change verifies the failure path.

[Crosswind](crosswind.md) also uses the package to replay delayed steering and derive gate results from restored snapshots. The Blood host constructs a typed state explicitly. The native variadic World and the Python feature assembler remain separate. The parity target requires the native compiler for its reference process. Blood's static-library exports remain thin adapters so a native consumer can keep its existing headers and names.
