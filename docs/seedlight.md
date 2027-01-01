# Play Seedlight offline

Walk the brass gardener up to the lantern and touch its bud. The game
and the two-shot film use the same [model](../examples/seedlight/model.blood),
[pose](../examples/seedlight/stage.blood) and
[seed pop](../examples/seedlight/sound.blood).

## Local quick start

Use Blood 0.0.25, a Clang with a wasm32 backend, wasm-ld, Bash, GNU Make
and Node. If automatic discovery fails, set `BLOOD_CC` and `BLOOD_WASM_LD`
to your compiler and linker executables. Run from the repository root.

```sh
make seedlight-wasm
```

Open [play.html](../examples/seedlight/play.html) directly from your
checkout in a browser with WebGL 2 and Web Audio. Choose your trusted
`build/seedlight/seedlight.wasm` and press **Start with sound**. If you
passed a different `OUT` to Make, choose the file under that directory.
No game server, network connection or external art is needed.

Use **WASD** or the **arrow keys** to approach the bud. Hold **Space**
when the prompt changes. The gardener reaches, the seed pops once and
the leaves unfold. **R** resets the scene. Pause and resume with the
button. Click the scene to return keyboard focus to it. Expand **Live
readout** for tick, position in centimetres, contact tick, pops and glow.

## Scrub the same scene

Once the local module loads, check **Film preview**. Try frame 72 for
hand contact, then frame 100. Change **Cut** from 96 to 108 to see the
other camera at the same instant. Scrub anywhere from 0 to 239. The two
shots use the same mesh and instance buffer as the game.

Choose **Play film** to watch from the selected frame with sound. The
ten-second film starts with a wide view. The bud pops on contact at frame
72. **Pause film** keeps your place within the current audio sample block.
Press **Play film** again to continue, or change the frame or cut to stop
and seek silently. At the end **Replay film** returns to frame zero.
Hiding the tab pauses the film. Uncheck **Film preview** to return to
the game with its original running or paused state and cue count.

Use a module with both shot and film audio exports for playback. Earlier
shot-only modules keep silent scrubbing. Game-only modules hide the timeline.

## Test the result

The Make target builds a development module and runs
[Node checks](../tests/seedlight-wasm.mjs) against the actual Wasm calls.
[probe.html](../examples/seedlight/probe.html) exercises the same module
in a browser without drawing. It checks replay before and after seeking
backward through 240 frames in each of two edits.

For the [interactive regression](../tests/seedlight-browser.cjs), use an
existing local Playwright installation with Chromium available to Node.

```sh
node tests/seedlight-browser.cjs build/seedlight/seedlight.wasm
```

The offline test sends keyboard events, holds movement against the pot,
reaches, pauses, resumes and resets. It checks actual WebGL sample
visibility and listens for nonzero Web Audio samples with an analyser.
On Linux with Chromium Headless Shell 161.0.8219.4 and SwiftShader,
the instance buffer changed with movement and pose. Visible fragments
passed the depth test. One pop played in the audio graph. The position
stayed at (−38, 24) cm against the planter. The page requested no network
resources. These checks leave hardware GPU performance, speaker playback
and the visual quality of the animation unverified.

### Check the actual rendered edit

On a Linux Vulkan host with a hardware GPU and an existing Playwright
installation, set `CHROMIUM` to the Chromium executable and `TMPDIR` to
a private disposable directory. The hardware check creates an isolated
profile there. It blocks network requests, rejects software renderers
and compares in-memory RGB from WebGL 2. No frame files are required.

```sh
node tests/seedlight-hardware.cjs build/seedlight/seedlight.wasm --all-frames
```

Omit `--all-frames` for frames 72, 96 and 108 alone. The full check seeks
backward through 240 frames with cuts at 96 and 108. In one headless Linux
Chromium 161 run using ANGLE Vulkan on a GeForce RTX 5090, all 228 pairs
outside the changed interval matched in RGB. Each frame from 96 through
107 differed by at least eight levels in one or more RGB channels at
163747 or more pixels. The restored view matched its starting RGB, then
keyboard movement and one contact lit the lantern. These comparisons do
not measure presentation, frame rate, speaker output or cross-device parity.

### Verify contact timing

Run `node tests/seedlight-pcm.mjs build/seedlight/seedlight.wasm`. Each
frame contains 2000 samples at 48 kHz. The test reads both cuts backward
and compares every sample bit to the playable pop or silence. Contact on
frame 72 starts at sample 144000. Both cuts contain the same 1920-sample
sound and an 80-sample silent tail on that frame. This checks PCM in
memory.

Use `node tests/seedlight-playback.cjs build/seedlight/seedlight.wasm`
with the local Playwright setup above to check the actual browser player.
It compares the scheduled Web Audio buffer to the live cue, pauses during
the pop, checks the resumed sample, edits a cut, replays after frame 239
and returns to both a running and a paused game.

Blood supplies the audio, poses and cameras. The browser assembles the
selected cut into one 48 kHz mono buffer and samples the film using the
Web Audio clock. If rendering falls behind, the player skips ahead to the
current frame. Use the slider to inspect a specific frame. This is a
real-time preview. Device latency and physical speaker output are untested.

## Host contract

The browser maps events, schedules 60 Hz steps and submits WebGL and Web
Audio work. Blood owns [control validation](../examples/seedlight/controls.blood),
[gameplay](../examples/seedlight/play.blood), contact timing, PCM, shape,
camera and [draw data](../examples/seedlight/web.blood). The JavaScript
adapter and GLSL shaders live in the HTML file. This first host supports
one keyboard player. Persistent saves, controller input, display-rate
interpolation and other browser engines remain open.

An instance has no imports. Run its exported constructor once when present.
For a slice, pass the byte pointer and element count. Allocate disjoint
buffers with `blood_alloc(bytes, 16)`. Refresh typed views after calls
that can grow Wasm memory. Discard invalid results. The page keeps a fixed
set of buffers for the lifetime of one module.

| Export | Input and output |
| --- | --- |
| `seedlight_step` | Four signed 32-bit state words hold tick, X and Z in cm and contact tick. Button bits 1, 2, 4, 8, 16 and 32 mean left, right, up, down, reach and reset. Reset before first use. Returns 1 on contact, 0 otherwise and −1 on invalid input. |
| `seedlight_pop` | Fill 1920 mono float samples at 48 kHz once and play them on the contact event. |
| `seedlight_mesh` | Fill 267 XYZ floats and 360 unsigned 16-bit indices for the shared hull. |
| `seedlight_view` | Read state and write 312 floats. The 24-float header contains the clip matrix, root and glow, lamp and availability. Each of 18 instances has three scaled axes and a centre with paint and emission in the spare lanes. Depth maps from [0,1] to WebGL's [−1,1]. Drawing never advances the simulation. |
| `seedlight_film_audio` | Frame and cut as unsigned 32-bit integers, then a 2000-element float destination. Returns the absolute first sample index or −1 without writing for invalid requests. |
| `seedlight_shot` | Frame and cut as unsigned 32-bit integers followed by the same 312-float destination slice as `seedlight_view`. Returns 18 or −1. Uses the film camera and lamp with no reach prompt. |
| `seedlight_replay`, `seedlight_frame` | The original replay and film probes remain callable from the same module. |

Live input and JSON reload share the same state checks. A reach freezes
movement until 60 ticks after contact. The start position and the current
position must permit a common point within 60 cm of the lamp at the reach
tick, allowing 2 cm per axis per movement tick. These are necessary travel
bounds. They do not reconstruct a collision-free input history.
