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

## Check the migration

```sh
make sim-test
make -j2 parity
```

The [Blood Orbit host](../examples/orbit/parity) imports the same input and Orbit rules used behind the existing C exports. It runs the [instrumented native test](../tests/orbit.cpp) with `--trace` and compares angle, pulse wave and age, points, combo, result and hits after every step. The ordinary native test output stays unchanged. The trace contains 100 predicted rows, one correction of input 98, nine clock advances and 1,420 gameplay rows. A mismatched row fails with both versions. An injected change verifies the failure path.

[Crosswind](crosswind.md) also uses the package to replay delayed steering and derive gate results from restored snapshots. The Blood host constructs a typed state explicitly. The native variadic World and the Python feature assembler remain separate. The parity target requires the native compiler for its reference process. Blood's static-library exports remain thin adapters so a native consumer can keep its existing headers and names.
