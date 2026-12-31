# Crosswind

Fly Beacon through three hoops and land on the dock. Each hoop turns mint on a hit and red on a miss. The flight uses the [same composed asset](beacon.md) as the equipment preview. The game hides the turntable and places the animated character, lantern, folding wings and spinning fan in a new scene. The game, simulation, pose sampling, skinning, scene drawing, camera, score display and replay checks are Blood code.

![Crosswind in flight](crosswind.png)

## Build and playtest

On Linux with Blood 0.0.25, Bash and GNU Make, run the following from a pinned checkout.

```sh
make -j2 crosswind
make crosswind-capture    # optional FFmpeg with libx264
cd build/atelier/crosswind
./pilot run
printf '{}\n' > coast.json
./pilot run coast.json
./pilot frame 63 coast.json > miss.ppm
```

The **bundle** consists of the native `pilot` executable and three adjacent files, `flight.json`, `route.json` and `inputs.json`. Run from the directory containing the files. `make crosswind` copies just those four files into an empty temporary directory and executes the check with only that directory on PATH. The compiler, source checkout, FFmpeg, graphics drivers and window system are unnecessary at runtime. This is a host build. The tested Linux executable dynamically uses the system C library. No prebuilt binaries are committed.

The game accepts a steering tape on the command line. State advances for 130 steps. The only player input is left, neutral or right. Forward motion, altitude and clip timing are automatic. Use [the supplied tape](../examples/beacon/inputs.json) as a starting point.

```json
{"inputs":[{"tick":0,"steer":-1},{"tick":22,"steer":0}]}
```

Commands have unique, increasing ticks from 0 to 129. `steer` is an integer from −1 through 1, held until the next command. The value changes lateral position by 90 millimeters per step at full deflection. A command at tick t affects the interval starting at t. The [course](../examples/beacon/route.json) checks the current lateral position against each target before advancing that step. This is a timing and steering challenge. Gate scoring uses a lateral tolerance of 350 mm in the sample. It does not perform mesh collision or aerodynamic simulation.

| Command | Result |
| --- | --- |
| `./pilot run [tape.json]` | JSON with actual and target X at each gate, pass flags, count, first miss, final X and dock status. Fast simulation only. |
| `./pilot frame TICK [tape.json]` | A single P6 RGB frame on stdout at a tick from 0 to 130. |
| `./pilot film [tape.json]` | 131 raw 800×450 RGB24 frames on stdout, intended for 24 fps. |
| `./pilot check` | Checks both equipment options, eleven fit assertions, the winning tape, an idle run, every replay state and the rendered tick 64. |

A valid losing tape exits zero. Check `complete` to score a run. `first_miss` is −1 on success or the first failed tick, including tick 130 for a failed landing. The reference input clears ticks 36, 72 and 98 and lands at X=0. An empty tape misses at tick 36. The check compares two runs of the same build. Pixel identity across different CPUs and compiler versions is unverified.

## Integrate the scene path

The [player](../examples/beacon/pilot/main.blood) imports `atelier` as a Blood library. Parse and validate the baked asset once, calculate the bind pose with `model.pose(0,true)`, check transfers with `model.contacts()` and audit the required tick ranges before shipping. Keep simulation state independent of presentation. The [scene](../examples/beacon/pilot/scene.blood) creates a camera with `atelier.lens`, chooses a resolution, center, distance and focal length in pixels, and allocates an `atelier.canvas`. Draw static triangles with `draw_model` and call `actor` for each model, bind pose, clip tick and world instance. All draws share a CPU depth buffer. An instance supplies a translation, Euler rotation and positive uniform scale. The renderer skips triangles crossing the eye plane and has no general clipping or acceleration structure.

The example keeps course data, steering, gameplay, scene drawing, procedural equipment and authored parts separate. The reusable Blood code lives under [blood/atelier](../blood/atelier). No native host ABI change is required. Existing C++ hosts can invoke the commands for asset verification. In-process animated drawing currently requires a Blood consumer.

## Playtest missing and delayed input

Run `make crosswind` to verify the bundle and all single-command delays in a fresh directory. Run `make crosswind-recovery` for `build/atelier/recovery.mp4`. This is a local deterministic delivery test with no random seed, network service or wall clock in the simulation.

- `./pilot recovery [tape.json]` delays each steering change individually until every later tick through tick 130. It compares restored samples and outcomes against the on-time tape. The report gives the input filename, number of commands, delay cases, compared snapshots and the results for a dropped and corrected first command. On divergence, inspect stderr for the command, receipt and failing tick.
- `./pilot compare [tape.json]` writes 131 raw 1120×500 RGB24 frames. Both views lose the initial command. At tick 54 the right view receives it and replays the retained suffix. Earlier displayed frames stay as they were. The left view never receives it. Both demonstration commands expect an input at tick zero.

[Blood history](simulation.md) stores movement and the sparse changes to held steering. Crossings and presentation are derived from snapshots. Each case compares all 131 samples including X, steering, bank and gate count. The reference tape has six commands, 424 delivery cases and 55,544 sample comparisons. Without the first input the pilot misses all three gates and finishes 1,980 mm to the right. Restoring it recovers all three gates and the dock. The demonstration corrects presentation immediately without smoothing.
