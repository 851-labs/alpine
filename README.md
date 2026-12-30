# Alpine

A small C++17 game engine with Blood gameplay rules. Run the same fixed-step simulation in a window, a prediction loop or a headless test.

## Build a game with several contributors

Run `make demo` to see three Blood packages come together, add a fourth without editing shared files, and catch a scoring regression at the exact tick it occurs. The demo uses CMake, Ninja, Python 3.8+, Bash, C++17 and Blood 0.0.25.

[Orbit Relay](docs/features.md) is the playable version. Run `make relay-play` on Linux with X11 and press **R** to watch the regression recording or **Space** to play. Use `make plan` to inspect ownership without a build and `make relay` for the headless suite.

## Play Orbit

Catch twenty incoming arcs with the gold satellite. Mint builds a combo. Red costs ten points. Press **Space** to launch or replay, **A/D** or the **arrow keys** to turn, and **Esc** to quit.

![Orbit launch screen](docs/orbit.png)

On Linux use GNU Make 4.3+, Bash, a C++17 compiler and Blood 0.0.25 on PATH. The window also needs X11 development files and a 24-bit display.

```sh
make core      # engine tests with just C++ and Make
make rules     # just the Blood tests
make test      # includes a complete headless run through the compiled ABI
make play
```

Run `make screenshot-test` with Python 3 and FFmpeg to check that both documentation PNGs use RGB24 and decode to fully opaque, nonblank frames. The optional `make display-test` also exercises a fresh Orbit capture using Xvfb, xauth, xdotool, xwd and timeout. Run `make screenshots` to regenerate both images from Orbit and the Relay replay. This builds the Relay window with CMake and Ninja.

## Embed a simulation

See [Pin Alpine in a native host](docs/embedding.md) for CMake, installed SDKs, Blood targets and concurrent builds.

Add `include/` to the host's include path. The simulation is header-only.

```cpp
#include <alpine/world.hpp>

struct Command { int speed; };
struct Distance {
    int meters = 0;
    template<class View>
    Distance next(const View&, Command command) const {
        return {meters + command.speed};
    }
};
using Simulation = alpine::World<Command, Distance>;
```

- Start with `Simulation sim;`. Call `sim.step({2})` exactly once per command tick. Read `sim.get<Distance>().meters` and `sim.tick()` after commit. Tick zero is the initial state.
- Each system owns one value and returns its replacement. All systems see the same pre-step world through const references. Duplicate types fail compilation. Keep values self-contained and moves nonthrowing. A throwing rule leaves the previous tick intact. Keep I/O and external mutations outside the step.
- Copy the world for an in-memory checkpoint. Reassign it and replay recorded commands to resimulate. Use explicit field codecs for storage or network exchange. Tuple memory layout is private.
- For local presentation, `alpine::Clock<60,8>::advance` accepts elapsed nanoseconds and returns at most eight steps, dropping excess whole ticks. Use the host's exact tick sequence for authoritative play. The optional X11 surface lives in its own header.
- Build a Blood package with `bash tools/blood.sh PACKAGE OUTPUT UNIQUE_PREFIX`. Include the generated `UNIQUE_PREFIX.h` and link the matching `UNIQUE_PREFIX.a`. Choose a distinct lowercase prefix and unique export names per package. Rebuild both together when signatures change. See [Orbit's adapters](examples/orbit/game.hpp) for trap handling and cross-system reads.

## Work in parallel

Own a rule and its tests together in one Blood file. Orbit separates [steering](examples/orbit/rules/pilot.blood), [pulse timing and contacts](examples/orbit/rules/pulse.blood) and [scoring](examples/orbit/rules/score.blood). New files in the package are discovered automatically. Agree on exported signatures before splitting work. Keep host wiring in the composition unit and presentation in the window client. Run `make rules` during edits and `make test` before merging.

This is an early source interface. Pin a revision in downstream builds. No public license has been selected.

## Late commands

Include `<alpine/history.hpp>` for bounded rollback. The host owns command ordering, network transport and rules version checks. A command labeled `t` advances snapshot `t` to `t + 1`.

```cpp
alpine::History<Simulation> predicted(120);
predicted.step({2});
predicted.step({3});
bool applied = predicted.correct(0, {4});
int meters = predicted.current().get<Distance>().meters; // 7
```

Corrections outside `[oldest(), current().tick())` return false. Request a fresh authoritative snapshot for expired commands. Corrections copy the retained window and replay the affected suffix. Keep snapshots small and keep presentation effects out of replay. If a rule throws, existing history stays intact.

The [integration test](tests/orbit.cpp) links two independent Blood packages in one executable. The [input package](blood/input/axis.blood) converts a signed axis to a turn command. Orbit consumes the commands and replays a late correction across the first scoring boundary. Both packages have separate generated headers and runtime trap accessors. The sample runs on one thread.
