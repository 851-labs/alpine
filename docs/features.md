# Build features in parallel

Orbit Relay is a playable example and an integration test. A contributor can own a whole game rule, its Blood tests, and its replay expectations in one folder. The host owns controller inputs and shared totals. CMake discovers the folders and builds a typed Alpine world.

![Orbit Relay replay with a full bank and 11 bonus points](relay.png)

## Try the integration test

Use CMake 3.20+, Ninja, Python 3.8+, Bash, a C++17 compiler and Blood 0.0.25. Use a local `TMPDIR` that supports private directories. No display is needed for the tests.

```sh
make plan         # inspect ownership, exports and reads without compiling
make demo         # exercise integration and deliberate failures in temporary directories
make relay        # run the actual checkout's Blood tests and replay
make relay-play   # optional Linux window with X11
```

The demo installs the SDK, runs three example contributors' local tests with two workers, and combines their folders in a disposable host. It scaffolds a fourth feature, checks that only one new Blood archive builds, and verifies its contribution. Then it injects two ownership conflicts, a missing dependency, swapped arguments and a scoring bug. Each expected failure is checked. The demo exits successfully only after restoring the original trace and checking the next build has no work.

In the window press **Space** to play or **R** to watch the same controller recording that runs in CI. Steer with **A/D**. Catch mint near the center for precision points. Each catch banks a cell unless you hold **W** to redeem the cells instead. A full bank pays an extra 25. A red hit empties the bank.

## Add one feature

Work in your own checkout or coordinate ownership of one new directory. Select a unique build directory per concurrent job. Run these commands from the Alpine root.

```sh
root=examples/relay/features
out=build/missions
python3 tools/features.py new bounty --target relay --root "$root" \
    --owner missions --event contact --sum bonus
python3 tools/features.py check --root "$root"
cmake -S examples/relay -B "$out" -G Ninja
cmake --build "$out" --target relay_trace --parallel 2
ctest --test-dir "$out" -R '^relay.rules.bounty$' --output-on-failure
python3 tools/features.py verify "$out/relay_trace" --ticks 1420 \
    --root "$root" --snapshot bounty
```

The scaffold counts positive input ticks. Change its rules and tests as needed. Inspect the candidate baseline printed by the last command. For this recording, bounty should increment exactly 18 times for the 18 catches. Save the reviewed JSON as `bounty/expected.json` inside the feature root. Run `ctest --test-dir "$out" --output-on-failure` and commit just that folder. Verification fails if a baseline is missing. Existing packages keep their own baselines.

## Host integration

Start with [a pinned Alpine dependency](embedding.md). The optional feature tools are available through the source checkout and installed SDK. The host enables tests and supplies a trace program.

```cmake
enable_testing()
alpine_add_features(relay features)
add_executable(relay_trace trace.cpp)
target_link_libraries(relay_trace PRIVATE relay)
alpine_test_features(relay relay_trace 1420)
```

The [contract](../examples/relay/features/contract.json) declares version 1 inputs and additive totals. Every visible subdirectory contains a Blood package and a `feature.json`. Use lowercase identifiers. The [vault](../examples/relay/features/vault) provides two outputs. The [surge](../examples/relay/features/surge) feature reads one of them.

```json
{
  "owner": "rewards",
  "outputs": {
    "jackpot": {
      "export": "relay_jackpot",
      "reads": ["jackpot", "bank", "contact", "cash"],
      "sum": "bonus"
    }
  }
}
```

- Each output has one writer, one unique exported function returning `i32`, and an optional `initial` value defaulting to zero. All parameters must be `i32` and match the ordered read names. Checks compare the actual generated C declarations before host compilation.
- A read sees either a current host input or a previous snapshot output, including the rule's own value. Feedback loops are well-defined. At tick 376 the vault clears its bank and the jackpot rule still sees three saved cells. Keep rules pure. Use exclusive per-package C export names across the entire application.
- Optional `sum` sends the committed value to a named 64-bit total. Multiple writers may contribute. Totals are for host consumption. To read a feature from another rule, reference the owned output explicitly.
- Link the generated interface target and include `<relay.hpp>`. The namespace `alpine::features::relay` provides `World`, `Input`, `values(world)`, `totals(world)` and `trace(stream, world, input)`. The [session adapter](../examples/relay/session.hpp) only maps host events. The same C++17 world supports [bounded rollback](../include/alpine/history.hpp).
- Each package has its own generated header, runtime prefix and archive. Adding or deleting a folder triggers CMake discovery on the next build. Keep generated files in the binary tree. Core-only builds have no dependency on Python or Blood.

## Diagnose a regression

The [trace program](../examples/relay/trace.cpp) emits snapshot zero, followed by one row per committed tick with the input that caused it. Reserve stdout for the trace. The verifier runs the executable twice, compares the traces, recomputes sums, and checks every output on every tick. Each baseline stores only change points as `[tick, value]` starting at zero. Compare the reported SHA-256 across builds of the same feature set and recording.

```sh
python3 tools/features.py check --root examples/relay/features --json
python3 tools/features.py verify build/relay/relay_trace --ticks 1420 \
    --root examples/relay/features --json
```

Expect exit 0 for a match, 1 for gameplay differences and 2 for invalid contracts, baselines, trace errors or nondeterminism. A mismatch gives the first divergent tick per output, its owner, and the arguments that produced it. The demo changes only the second jackpot payout. Its local test still passes, while the combined replay reports tick 940, expected 50, actual 51, previous jackpot 25 and bank 3.

Version 1 covers scalar integer rules, one regression recording per feature root and additive totals. The trace digest describes observed inputs, outputs and totals. It does not cover unobserved host state. Use separate tests for that state and pin compatible code on all peers.
