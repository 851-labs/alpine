# Alpine

Alpine is building one fully headless game engine and 3D creation platform in Blood. The goal is to let independent contributors model, rig, animate, simulate, render, playtest and ship a game from reproducible commands. Every feature should be inspectable through data and, where visible, a real rendered frame.

## Build a scene together

Run `make lantern` to [bake a building and play through it](docs/lantern.md) in Blood. Use `make lantern-play` to steer from a truecolor terminal, or `make lantern-proof` to verify that edits reach the camera and the player together.

Run `make -j3 eaves-draft` to [change a roof pitch, fit diagonal braces or shape the snow edge](docs/eaves.md). `make eaves-proof` checks which parts rebuild and catches open or intersecting joints on the slopes.

Run `make -j3 workshop-draft` to [assemble a timber building from three independent Blood recipes](docs/workshop.md). Edit the shell, window or finishes and check for clashes before rendering. `make workshop-proof` verifies locality and injects two bad joints. `make workshop-capture` records a close pass over the sill.

## Inspect stylized materials

Run `make dial` to [compare reflected sky and local lamp highlights](docs/dial.md) on oak, stone and brass. `make dial-capture` records the walk through the doorway.

Run `make pane` to [compare a frozen painted room with a thin window](docs/pane.md) under matching light. `make pane-capture` records the oblique view.

Run `make nook` to [check repeating materials at building scale](docs/nook.md) on a timber corner under two lighting angles. `make nook-wood` exports one material and a six-metre panel. `make nook-transfer` [verifies the exported files and measures their linear paint reference](docs/nook.md#check-the-files-going-into-a-renderer). `make nook-capture` records the window and interior as the camera moves.

Run `make glint` to [review four editable surfaces under moving light](docs/glint.md). Recheck one material, compare distant highlights or [export unlit maps](docs/map-bake.md) without rebuilding. `make glint-capture` records a five-second camera sweep.

## Run multiplayer locally

```sh
make multiplayer
```

With GNU Make 4.3+, Bash and Blood 0.0.25, this starts a headless authoritative server and two real client processes on an ephemeral loopback TCP port. One client sends invalid commands, disconnects and resumes. The demo checks that both see the same game board and different private battery values, then exits. [Use the Blood multiplayer package in your own game](docs/multiplayer.md). Run `make multiplayer-latency` to [test prediction and interpolation with delayed traffic](docs/prediction.md). Use `make multiplayer-capture` to record the client replay.

[Host a private playtest](docs/hosting.md) locally or on a Linux server. To try turn-based rules on the same server library, [play a sealed-bid auction](examples/auction/README.md).

Run `make replication-live` to [launch a UDP server and twelve separate clients](docs/live.md) on loopback. It measures payload bytes and recovery after a two-second interruption.

Run `make replication` to [measure 12-player snapshot traffic](docs/replication.md) on a simulated lossy link. The standalone Blood package accepts a separate visible state for each player and returns bytes for your game’s transport.

Run `make replication-playout` to [sample visible remote players at 60 Hz](docs/playout.md) between delayed 20 Hz snapshots.

Run `make replication-inputs` to [recover missed button releases](docs/commands.md) from later packets and check how the game handles longer gaps. Run `make replication-radio` to [send commands and acknowledgements over loopback UDP](docs/radio.md) with a scripted missing release and a late packet. Use `make replication-tail` to [retry a lost final release when the player goes idle](docs/radio.md#when-the-release-is-the-last-input).

For a native game with its own transport, run `make native-client` to [test persistent per-client prediction handles](docs/native-client.md). The Blood library retains commands and stages corrections while the host supplies the game rule.

## Check a skinned character in motion

[Check a four-weight mesh and camera for Metal](docs/metal.md) with `make pennant-test pennant`. Pennant passed both offscreen poses on an Apple M4 Max with Metal API validation enabled.

[Check a packed animated character](docs/runner.md) with `make runner-cycle`. Blood renders a full CPU cycle. An independent decoder checks vertices, silhouette and depth. The offscreen Metal check passed four poses and a modified input on an Apple M4 Max. Tick 18 had three outline differences within tolerance.

Use `make runner-stream` to [change visibility between frames](docs/runner.md#stream-indexed-sections) without rebuilding the mesh. The three-slot host has a separate Metal check pending hardware validation.

Run `make runner-light` to [check the moving ground shadow](docs/runner.md#check-a-moving-shadow-on-cpu) against independent depth and lighting probes over 240 CPU frames. Use [`make runner-ground`](docs/runner.md#stream-two-passes) to check the same lighting through three reusable frame slots. The two-pass Metal version awaits hardware validation.

Run `make atelier-test` to [check facial landmarks](docs/face.md) on a four-weight mask. The test follows a turning head and an authored jaw opening, then locates a lip pulled sideways during idle. Use [facecheck](docs/facecheck.md) to check evaluated points, compare two skinning passes or measure blink symmetry from a file or stdin. Use [facecheck iris](docs/iris.md) to catch sliding paint on a moving eyelid.

Run `make footing` for [foot placement checks on two different rigs](docs/footing.md). Use `build/footing/footing check FILE.json` with the posed foot markers from your own game. Use `build/footing/footing profile FILE.json` to [isolate a bad stance](docs/footing.md#find-a-single-bad-stance) and compare it with typical plant motion.

Run `make stride-capture` for a [side-by-side run and jump](docs/stride.md). The headless workflow builds two editable takes and checks the moving scarf against the tail before rendering.

Run `make -j2 piper` to build a fox scout, reproduce two real intersections in an earlier rig, and test the revised model across 97 poses. The [deformation contract](docs/piper.md) covers four weights per vertex, rotated bind frames, triangle separation, seam continuity, stretch and motion. `make piper-capture` renders the clip. `make piper-section` shows the closest approach inside the band.

![Piper wearing a luminous band around a flexible tail](docs/piper.png)

## Mix gameplay effects

Run `make taps-test taps` for a [Blood stereo mixer](docs/audio.md) with delayed one-shots, overlapping voices and deterministic output. The example writes one second of raw PCM without opening a device.

## Fly Crosswind

Run `make crosswind` to build and test a four-file headless game bundle. Edit a steering tape, fly through three hoops and land on the dock. The [Blood player](docs/crosswind.md) reports each crossing, the first miss and the landing result. `make crosswind-capture` renders a movie of the same run. `make crosswind-recovery` compares missing and late input side by side.

![Beacon banking through the second hoop above the water](docs/crosswind.png)

## Animate Beacon

Run `make beacon` to assemble a character from independently owned parts, test a belt-to-hand gear transfer and measure edit-to-preview latency. Run `make beacon-capture` for the movie. [The asset contract](docs/beacon.md) covers the CLI, schema and limits.

Run `make beacon-kits` to compose two optional equipment packages in parallel and verify that an edit to the rotor leaves the folding wings untouched. `make flight-capture` shows the backpack in motion.

![Beacon lifting a lantern](docs/beacon.png)

### Implementation status

Crosswind’s simulation and runtime, the asset loader, mesh generation, materials, rig, animation, skinning, CPU rasterizer and verification harness run in Blood. JSON holds editable data. Bash and Make bootstrap builds. FFmpeg packages optional images and movies.

The native world, collision, history, rendering and window interfaces still use C++17 with Blood gameplay. The clock and history now have Blood implementations with native parity tests. The existing feature planner and screenshot checks still use Python. Keep those paths usable through migration. Move behavior into Blood behind repeatable fixtures, compare state and images at known ticks, and preserve the pinned native interfaces for consumers. The first Blood game bundle targets the build host. Broader gameplay systems and cross-platform packaging still need migration and verification.

## Ride Skyferry

Guide a courier up a ramp, ride the lift and jump across to the delivery dock. Run `make skyferry` for the headless tests or `make skyferry-play` on Linux with X11. Read [the movement contract](docs/character.md) to integrate slopes, platforms and prediction into a host.

![Skyferry character on the moving lift](docs/skyferry.png)

## Play Tideway in 3D

Roll through four gates on a coastal causeway. [Tideway](docs/tideway.md) connects Blood-authored controls and level geometry to reusable sphere collision, a chase camera and a CPU renderer. Run `make tideway` for the headless regression or `make tideway-play` for the X11 window. Use **WASD** to steer, **Space** to jump and **R** to watch the test run.

![Tideway crossing the first gap](docs/tideway.png)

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

Run `make screenshot-test` with Python 3 and FFmpeg to check that the documentation PNGs use RGB24 and decode to fully opaque, nonblank frames. The optional `make display-test` also exercises a fresh Orbit capture using Xvfb, xauth, xdotool, xwd and timeout. Run `make screenshots` to regenerate the images from Orbit, Relay, Tideway, Skyferry, Beacon, Crosswind and Piper. This builds the Relay window with CMake and Ninja.

## Run a simulation in Blood

Use [the Blood clock and history package](docs/simulation.md) to drive fixed steps and correct retained inputs. `make parity` compares a Blood Orbit host with the native host, including the first scoring correction and every tick of the full game.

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

Run `make crew-demo` to compare four edits to one film using two worker
slots and one compiled input. [Crew](docs/crew.md) lets local agents
reserve resources, see why a job is waiting and edit a private copy of
just the file they need. Try `make crew-mixed` to compare classic retries
with [fair claims](docs/crew.md#claim-a-turn-with-competing-processes)
for one- and two-slot workers on Linux.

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

## 3D collision and cameras

Drive a [Blood camera and directional shadows](docs/camera.md) from the same sampled pose. Run `make atelier-test` for the screen coordinates, depth and a side-lit wall.

Run `make lookout-test lookout` for [separate camera and shadow draw lists](docs/camera.md#choosing-sections-for-each-pass). Check the same indexed scene against moving camera and light projections, including offscreen casters.

Use [shared Blood collision queries](docs/queries.md) for projectiles, upright capsules and clearance checks across many readers. Run `make queries-test` for a [separate Blood game](tests/queries) and `make queries` for a native host with 300 boxes.

Include `<alpine/collision.hpp>` from `Alpine::Core`. Use a consistent length unit, seconds, +Y up and camera-local +Z forward. The box list and moving state belong to the host.

```cpp
std::vector<alpine::Box> solids{{{-10,-1,-10},{10,0,10},1}};
alpine::Sphere ball{{0,0.5,0},{2,-1,0},0.5};
auto contacts = alpine::move_and_slide(solids, ball, 1.0/60);
auto camera = alpine::chase_camera(solids, ball.position, {0,3,-6}, ball.position);
```

- `sweep_sphere` takes a displacement and returns the earliest entering fraction in [0,1], outward unit normal, overlap depth and collider ID. Tangent motion is free. Order boxes consistently to break ties. Use positive radii, finite values, ordered box bounds and a bit mask to select collision layers.
- `move_and_slide` updates position and velocity against static boxes. Apply acceleration first. Each contact fraction refers to the remaining step. `grounded()` checks normals encountered during that step. For resting support, apply gravity or cast down. Check `exhausted` for the six-contact limit. Resolve invalid spawns separately.
- `chase_camera` sweeps from a clear pivot to the requested offset and faces the target. Choose clearance large enough for the near plane. `Camera::project` returns pixel x/y and forward depth. Discard points nearer than `near_plane`.
- `make core` exercises the geometry against 4,000 seeded distance searches without a window, GPU or Blood compiler.

### Upright character collision

Use `Capsule` with the same boxes, masks and `move_and_slide` call as a sphere. Position is the shape center. The last two arguments are radius and half the length of the straight section. Full height includes both round caps.

```cpp
alpine::Capsule actor{{0,.9,0},{1,-1,3},.32,.58}; // 1.8 m tall
auto motion = alpine::move_and_slide(solids, actor, 1.0/60);
bool crouched = alpine::try_height(solids, actor, 1.1);
bool stood = alpine::try_height(solids, actor, 1.8);
```

From a valid pose, `try_height` keeps the feet fixed and checks the upper cap's entire path. A ceiling blocks expansion without changing the pose. A requested height below the diameter is invalid. Read `actor.feet()` for the animation origin. For pure queries, use `sweep_capsule(solids, actor.position, actor.radius, actor.half_segment, displacement, mask)`. The axis is fixed to world Y. The host owns stairs, stance policy, input and gravity.

### Slopes and moving platforms

[Character movement](docs/character.md) combines upright capsules, finite sloped ground and translating boxes. Feed the same platform start pose and displacement to all actors at a given simulation tick. Run `make core` to exercise a full ramp, ferry, jump and rollback sequence.

## Where Alpine is going

The [engine roadmap](docs/roadmap.md) tracks native games, local browser
play and animated filmmaking in Blood. See what has run on each platform
and how the two Seedlight examples share a character, prop and animation.

[Play Seedlight offline](docs/seedlight.md) with keyboard controls, a 3D
scene and contact sound. Switch to film preview to scrub the same actors
and change the camera cut. Run `make seedlight-wasm` for the local module.
