# Tideway

Guide the striped ball through four gates across three gaps. Aim toward the red chevrons, build speed and jump near the end of each platform. A missed gate or fall returns you to the last checkpoint. The clock keeps running.

![Tideway jumping across open water toward the second gate](tideway.png)

## Run it

Use GNU Make, CMake 3.20+, Ninja, C++17, Bash and Blood 0.0.25. Set `TMPDIR` to local storage that supports private directories. Use a separate `OUT` per concurrent build.

```sh
make core                      # C++ only, including sweeps and raster tests
make tideway                   # headless Blood rules and movement regression
make tideway-play              # Linux, X11 headers and a 24-bit display
make tideway-capture           # RGB24 screenshot and 30 fps H.264 replay
make tideway-display-test      # X11 keyboard and finish-frame comparison
```

Steer with **WASD** or the arrows relative to the camera. Use **Q/E** to orbit and **Space** to jump. **Backspace** returns to the last checkpoint. **Enter** restarts, **R** plays the recording and **Esc** exits.

The capture command uses Python 3 and FFmpeg with libx264 and writes to `build/tideway/` by default. The display test also needs Xvfb, xauth, xdotool, xwd and timeout. It exercises manual input, plays the recording through the window and compares its final RGB pixels against a headless draw from the same build.

## Reuse the engine

Follow [the pinned dependency guide](embedding.md) to link `Alpine::Core`. No scene assets or window code are required for collision. To build the example against an installed SDK, pass `-DTIDEWAY_USE_SDK=ON -DCMAKE_PREFIX_PATH=/path/to/prefix` when configuring `examples/tideway`.

| Boundary | Interface |
|---|---|
| Queries | [collision.hpp](../include/alpine/collision.hpp) supplies layer-filtered sphere sweeps with fraction, surface normal, overlap depth and host collider ID. |
| Motion | Apply input, forces and gravity, then call `move_and_slide` once per fixed tick. Its contact array has bounded capacity. Check `exhausted` and `grounded()`. |
| Camera | `chase_camera` shortens a line from the subject to the desired eye using a swept clearance sphere. [space.hpp](../include/alpine/space.hpp) supplies camera transforms and projection. |
| Presentation | [raster.hpp](../include/alpine/raster.hpp) is an optional CPU triangle renderer with near-plane clipping and reciprocal-depth testing. Call `begin(camera)`, submit world-space triangles, then draw overlays. Pixel words are 0x00RRGGBB. Export only the three color bytes. |
| Testing | [History](../include/alpine/history.hpp) records commands and snapshots. The [motion test](../examples/tideway/test.cpp) corrects a dropped jump after a fall and compares every subsequent position and velocity to the uninterrupted simulation. |

The host owns time, input and collision data. Use consistent units, +Y up and +Z camera forward. Tideway uses metres and a 60 Hz command stream. Its decks and curbs are solid axis-aligned boxes. Gates are crossing tests. Scenery is decorative. A sphere against ordered static boxes is the supported moving shape here. Mesh contacts, character capsules and dynamic rigid bodies are outside this sample.

## Change the game

- [control.blood](../examples/tideway/rules/control.blood) sets acceleration, braking, air control, gravity and jump speed. Velocity crosses the ABI in millimetres per second.
- [course.blood](../examples/tideway/rules/course.blood) provides platform placement and gate acceptance. A generated C record drives both collision and rendering.
- [game.hpp](../examples/tideway/game.hpp) adapts controller commands to the Blood functions and engine. [scene.hpp](../examples/tideway/scene.hpp) builds the islands, course and rolling ball procedurally.
- [recording.hpp](../examples/tideway/recording.hpp) supplies fixed inputs. The reference run reaches gates at ticks 64, 157, 270 and 392 with three jumps and zero resets. The test fingerprints integer millimetre positions, velocities, gate count and ground contact each tick. This detects changed trajectories. Floating-point operations can vary across toolchains, so validate each target before relying on replay compatibility.

For a visual investigation, run `build/tideway/tideway --frame 115` with stdout redirected to a file or encoder. It emits one packed RGB24 frame at 960×540. `--frames` emits the full 30 fps recording with a one-second finish hold. See [the capture script](../tools/tideway-capture.sh) for encoder options.
