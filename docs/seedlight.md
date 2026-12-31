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
| `seedlight_replay`, `seedlight_frame` | The original replay and film probes remain callable from the same module. |
