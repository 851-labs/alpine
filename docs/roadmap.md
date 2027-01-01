# One engine for games and animated films

Alpine has two equal goals. Run complete games natively on desktops and
locally in a real browser. Let agents make original animated 3D shorts
entirely through Alpine code, from an empty scene to the finished film.
Use Blood for the engine, tools, simulation and creative work. Keep host
bindings small and identify every remaining adapter.

## Who owns the first two examples

[Seedlight](../examples/seedlight) shares a gardener, a seed lantern and one
performance. The gardener hesitates, reaches, blinks at the pop and watches
the leaves unfold. The game lets a player approach from different directions.
The film follows the encounter across two shots.

| Owner | Deliverable | First acceptance test |
| --- | --- | --- |
| Reed | Play, native distribution and browser portability | Restore a save during a reach, collide with the planter, fire one sound and match recorded input on every target |
| Echo | Film, acting, editorial and sound | Seek either side of the contact and cut. Move the cut and show exactly which images change |
| Alpine lead | Shared Blood assets, animation, rendering, integration and downstream compatibility | Submit the same model and pose through both views. Check topology, IDs, contact, timing and unchanged simulation |
| Quinn | Independent replay, visual equivalence and performance review | Check unfamiliar input, camera paths, visible work and losses before comparing speed |

One owner changes a shared interface at a time. Coordinate metres, Y up,
60 Hz steps and a 48 kHz sample clock. Keep stable part IDs independent of
array order. [Play](../examples/seedlight/play.blood) and
[film](../examples/seedlight/film.blood) both call
[stage](../examples/seedlight/stage.blood). The [model](../examples/seedlight/model.blood)
instances an [indexed hull](../blood/atelier/shell.blood). The
[clock](../blood/atelier/frame_time.blood) maps absolute frame numbers to
tick, fractional phase and first audio sample without accumulating deltas.

## Parallel production

Treat agent concurrency as a shared runtime problem. A model change, a
different cut and a gameplay test should be able to run together without
copying the project or silently changing another agent's inputs.

| Owner | Verified first step | Next gate |
| --- | --- | --- |
| Echo and engine lead | [Crew](crew.md#inspect-admission-contention) measures lock, scan, policy and worker time. Opt-in wait reuse lowered median lock hold in the measured Linux trace. Native and Wasm decisions matched through 256 synthetic rows | Test durable cancellation across host restarts. Keep system scheduling independent |
| Echo, Quinn and Reed | [Opt-in Wasm reuse](crew.md#load-the-wasm-policy-once-per-launcher) loads one policy per fair launcher. Linux tests cover changed input, late and malformed replies, child loss and launcher death | Verify pipe lifetimes on other native hosts |
| Iris and engine lead | [Linux waiting costs](crew.md#budget-for-waiting-launchers-on-linux) cover one, two and four waiters. All 14 game replays and 14 film checks passed. Cancellation and expiry left no children | Check process memory accounting on other hosts before applying these budgets there |
| Reed | Concurrent publishers converge on one immutable snapshot. Private edits have independent inodes | Bind build keys to toolchain, flags and dependency digests. Verify interruption recovery and reader-safe retention across machines |
| Quinn and Reed | [Late results](../tests/test_crew_late.py) exercise changed charges, cancellation and real deadlines at selection, pickup and before launch. [Depth tests](crew.md#check-synthetic-queue-depth) reject 257 rows | Measure larger live queues and programs that close inherited descriptors on each native host |
| Iris | [18 Seedlight traces](crew.md#reproduce-the-measurements) matched all cuts through nested writer contention and changing retained bytes. [Four further pairs](crew.md#launcher-startup-measurements) matched all cuts with fresh decisions and five warm policy starts per batch | Compare other workloads and longer waits |
| Engine lead | Four concurrent Seedlight edit requests on two slots matched all serial packet hashes using one Wasm file | Move the Python POSIX adapter into Blood, verify native Windows and Apple locking and test a browser worker backend |

A [scratch stress test](../tests/test_crew_pressure.py) runs two workers
with separate 600-byte limits and 3000 bytes in the pool. At 809 bytes
one worker stops, its files stay charged and its neighbor continues.
[Guarded writes](crew.md#reject-short-bursts-before-writing) use Blood
to check concurrent producers before creation. Ordinary directory sampling
can miss short bursts. The engine lead owns quota adapters and native
measurement next. Use `make crew-test` and `make crew-demo` to reproduce
the local cooperative checks.

## Evidence and next gates

At `4813cfd`, Blood 0.0.25 passed all 13 Seedlight VM tests. The Linux
inspector found 18 parts, 2160 triangles and zero hand-to-target distance
at frame 72, with the cue at audio sample 144000. The first bare Wasm
build stopped because the manifest lacked the two exported symbol names.

| Target | Evidence to date | Required next evidence for Reed |
| --- | --- | --- |
| Linux native | Existing x86-64 Blood and C++ [embedding](embedding.md), simulation replay and [terminal play](lantern.md) | Build a standalone binary. Play in a real window, check device audio, persist a save across process restart and record GPU work |
| macOS native | Isolated arm64 [Runner](runner.md) Metal verification on M4 Max within tolerance at `35dd9e6`, including three allowed outline differences on tick 18 | Prove a native Blood build, then a signed app with window, Metal presentation, input, audio and replay on hardware |
| Windows native | No native result. Blood 0.0.25's local FFI guide lists Linux and Apple static library targets | Establish compiler, object format, runtime and linker support before testing a native executable, graphics, saves and installer on Windows |
| Browser local | Offline Chromium passed the replay probe and [interactive WebGL 2 test](seedlight.md) with keyboard input, collision, animation, hardware RGB readback and Web Audio graph checks | Check window presentation, audible output, persistent saves and a second browser engine |
| Other targets | No support inferred | Record CPU, ABI, graphics and input capabilities per port. Run the same installed-game checks on each device |

Record the source revision, host OS, browser or graphics driver, hardware,
build mode and evidence with each result. Track compiler output, execution,
interactive play and distribution separately. A cross-build, Node or CPU
draft cannot pass a hardware or browser gate.

### Check the actual WebAssembly exports

Run `make seedlight-wasm` with Blood 0.0.25, a Wasm-capable Clang,
wasm-ld and Node. Set `BLOOD_CC` and `BLOOD_WASM_LD` to the installed
executables if needed. The [driver](../tools/blood.sh) targets
`wasm32-unknown-unknown` with `--emit cdylib`. The
[regression](../tests/seedlight-wasm.mjs) instantiates the result without
imports and calls the linked gameplay and film exports. A source check
alone missed the missing manifest declarations.

Open [the local probe](../examples/seedlight/probe.html) in a browser
and select your own `build/seedlight/seedlight.wasm`. In the original
manifest-only trial on Linux, the development module was 451518 bytes.
Chromium Headless Shell 161.0.8219.4 ran it offline with no non-file
requests. It passed replay before and after 480 backward seeks across
cuts 96 and 108, plus invalid-frame and empty-shot checks. The probe
checks the shot, cue, audio sample and contact. It draws no frames and
plays no sound. A complete game and finished film remain open goals.

The two-symbol fix at `61e9bdd` reproduced the original module byte for
byte. The extended [local player](seedlight.md) adds a keyboard and a
fixed-step scheduler in JavaScript, WebGL 2 with GLSL and user-activated
Web Audio. The interactive check ran on SwiftShader with muted output.
Iris verified hardware WebGL 2 rendering in headless Linux Chromium using
ANGLE Vulkan on an RTX 5090. Two edits of the shared film produced
identical RGB in 228 frame pairs, with visible differences in all twelve
frames of the shifted cut. The restored playable view matched its original
RGB before input. This is same-session readback. WebGPU, presentation,
cross-device comparisons and persistent browser saves are open.
Native bridges still include C++ hosts, Objective-C++
and Metal shaders. Bash, Make, CMake, Python checks and external media
encoders remain outside Blood. Inventory each new adapter and replace it
when a Blood implementation passes the same inputs.

### Play acceptance

1. Run `make atelier-test` and `make seedlight-test`. The 156-step tape
   should stop at x = −44 cm, z = 0 before the reach. Restore at ticks 72
   and 96. Expect one contact at tick 85 and sample 68000. Reject corrupt
   saves. Compare each tick, event and pose against an uninterrupted run.
2. Extend the browser adapter with save bytes and check the same inputs,
   draw lists and PCM in a native host. Drive play at varying refresh rates. Verify perspective,
   animation, movement, collision from all sides and an audible reaction.
   Pause, lose focus, resize, save, quit and resume. Exercise high refresh
   without advancing the simulation from the render loop.
3. Exchange a recorded tape between every real host. Compare integer state
   and cue samples exactly, report the first divergent field and tick, and
   bound differences in projected landmarks and moving images separately.
   Block network requests during local browser play. No remote simulation,
   streamed frames or second implementation of the rules.

### Film acceptance

1. Start with code alone. The current draft defines 18 named parts,
   indexed wedges with UVs, flat paints, articulated transforms, a blink,
   ears, hand contact, opening petals, two moving cameras, simple lighting
   and a synthesized pop. It still needs reviewed silhouettes, proper
   joints and weight deformation, planted steps, expressive acting, set
   dressing, textured materials, shadows and final sound and image output.
2. Run `make seedlight-inspect`. Scrub any frame directly after building.
   Standard output is a JSON sample or one 512 × 288 PPM draft.

```sh
build/seedlight/scrub inspect 72 96
build/seedlight/scrub inspect 96 108
build/seedlight/scrub ppm 96 108 > draft.ppm
```

3. Check 240 frames at 24 fps. Frame 72 is contact at sample 144000.
   Shot 2 begins at 96. Have a second agent change the cut to 108 with
   the same source and compare all frames. Only frames 96–107 may change.
   Compare image hashes outside that interval, stable IDs, poses and PCM.
   Repeat in shuffled order. Report the first part, field and frame that
   changed. Measure median warm seek time over 20 seeks separately from
   compilation. Aim for under one second per draft.
4. Render the full ten seconds and 480000 audio sample frames in Alpine.
   The shared Wasm audio export now produces the original 480000 mono
   samples per cut, with a bit-exact contact pop when seeking backward.
   [Offline Chromium playback](seedlight.md#verify-contact-timing) follows
   the Web Audio clock. The browser test checks the scheduled samples,
   pause during the cue, seeking and return to live play. A ten-second
   preview ran on Linux with hardware WebGL. Speaker output, presentation
   timing on real displays and a final mix remain open.
   Check contact at the mesh, gaze, continuity, light and sync in motion.
   Deliver a lossless sequence, synchronized master and review encode.
   Reproduce from an empty output folder. All assets, animation and edits
   originate in source. No required DCC, imported rig, opaque art or
   prerecorded replacement frames.

### Shared motion diagnostics

The [subframe prototype](../blood/atelier/subframe.blood) samples local
track curves before applying the joint hierarchy. It preserves discrete
attachment changes at the authored tick. Try `asset.pose_at(time)` with
`time` from `atelier.frame_time` on validated assets. It allocates scratch
per seek and still needs execution and profiling. A 120 Hz display and
five samples per 24 fps frame must agree at equal times, including after
seeking. Test uneven presentation intervals and explicit camera resets too.

Next, the Alpine lead owns traceable stage outputs for the same named
points across detail levels. Report root, head, camera and screen motion
separately, sources of displacement, signed seam clearance between keys
and missing coverage. Require independent targets. Inject a misweighted
point, a one-tick camera delay and a between-key intersection. Each should
identify the first bad stage, part and time in text before rendering.

## Capability gaps beyond the examples

| Owner | Work still needed |
| --- | --- |
| Alpine lead | Hardware rendering with portable material and shader interfaces, GPU resource lifetime, shadows, post effects, device recovery and per-pass captures |
| Alpine lead | Physics beyond character queries, broad phase, bodies, constraints, sweeps and repeatable contacts. Migrate native paths behind [parity tests](simulation.md) |
| Reed | Distribution, signing, updates, save migration, controllers, remapping, scalable text and UI, keyboard navigation, captions, contrast and reduced motion |
| Reed | Optional [network play](multiplayer.md), browser-compatible transport, prediction and recovery under loss. Keep offline play independent |
| Echo | Editable modeling, topology and UV tools, procedural materials, curves, IK, constraints, facial controls, skinning, corrective shapes and deformation checks |
| Echo | Hair, cloth, particles and procedural effects, shot layers, linear color, render passes, compositing, antialiasing, motion blur and high-quality offline output |
| Alpine lead | Headless inspectors, agent-safe incremental builds, schema and extension versioning, deterministic imports, ownership diagnostics and testable plug-in interfaces |
| Quinn | Portability matrix, automated tests, profiling and independent reviews. Match cameras, resolution, effects and visible work before alternating standalone trials. Report distributions, hitches, CPU, GPU, memory, load and edit time |

## Seedlight inspector acceptance

The Alpine lead owns the trace contract. Echo owns the reach and independent
artistic targets, Reed the identical native and browser input, and Quinn
the first blind review. Use the existing inspector and `seedlight.reach`
with cut 96. Keep one take, rig, camera path and sample clock. Do not add
another demo or run a separate scene per schedule.

**Evidence so far.** An independent reviewer identified the three faults
and the control from the [synthetic text](../examples/seedlight/scrub/inspection.txt)
alone. The review led to explicit shared timestamps and independent root
and sleeve targets. These rows are authored test data. The inspector
currently emits whole film frames and part IDs. Live stage traces,
deformed surface checks and native/browser comparison remain open.
The [clock and shot tests](../examples/seedlight/inspection_tests.blood)
passed in the focused Seedlight VM suite. They check sample timing and
the authored camera window. Live landmark fault detection is still pending.

### What a reviewer gets

Give a fresh reviewer just the text with opaque case IDs. Withhold the
injection code, answer key, previous diagnoses and images. Require the
first observed error by stage and stable landmark ID, the last good and
first bad sample, seconds, expected and actual value, signed delta, units,
coverage gaps and the clean control. Separate measured symptoms from
possible causes. A still may confirm appearance after the diagnosis.

Capture clip, body adjustments, skin, correctives, final landmarks and
camera solve. Carry the input seed, initial state, take revision, cut and
reset events, LOD, source ticks and blend fraction. Resolve IDs by name
at each LOD. Missing points or stages mean incomplete coverage. Report
contributions from joints, expressions and correctives. Isolate a stage
with a local bypass at the offending instant. Keep earlier stages fixed.
Compare the jaw to rest plus intended expression independently of any
locked pass. Test signed sleeve distance along the outward body normal.

### Answer key for the first synthetic window

The window spans samples 48000–52800 inclusive at 48000 Hz. Use 0.1 mm
absolute tolerance. First means first sampled divergence. Continuous
onset can lie anywhere after the last passing sample.

| Case | Earliest bad stage and ID | Last good → first bad | Diagnosis |
| --- | --- | --- | --- |
| H4 | None in scope | All 14 instants pass | Intended 2 mm expression, +2 mm clearance, moving root and current camera |
| T6 | Skin · `gardener.jaw.corner.R` | 49200 → 49600 (1.033333 s) | 8 mm down instead of 2 mm. Neck weight 0.25 explains the extra 6 mm from the 24 mm separation |
| Q1 | Corrective · `gardener.sleeve.edge.R` | 49600 → 50000 (1.041667 s) | +2 mm after skin becomes −1 mm. Both pose keys clear. The midpoint penetrates by 1 mm |
| N8 | Camera · `camera.wide.eye` | 51200 → 51600 (1.075 s) | Held X −297.554 mm vs −296.667 mm, source 8.333 ms stale. `gardener.root` advances 2.748 mm. Lag reaches one tick at 52000 |

### One sample set, two readings

Key observations by take, case, sample, stage, landmark and LOD. Form
the sorted union of 24, 60, 120 Hz and the listed irregular refresh times.
Collect each distinct instant once per case and host. Retain which
schedules actually presented it. First report how each cadence alone
would see the fault. Then compare all 14 shared instants, including the
extra seeks. Never count a diagnostic seek as a presented frame.

| First visible sample | Jaw | Sleeve | Camera |
| --- | ---: | ---: | ---: |
| 24 Hz | 50000 | 50000 | 52000 |
| 60 Hz | 49600 | Missed | 52000 |
| 120 Hz | 49600 | 50000 | 51600 |
| Irregular | 49600 | 50000 | 51600 |
| Shared probes | 49600 | 50000 | 51600 |

Check actual elapsed time for velocity, repeated positions and jumps in
speed. Reset history at explicit cuts or teleports. Report unsampled
intervals, coordinates, regions, detail levels and absent screen-space
evidence. This fixture covers one axis at four landmarks on LOD 0 only.

When real hosts are available, compare their saved text by the same keys.
Require exact times, source indices, IDs and coverage, positions within
0.1 mm and identical first failures. Verify shuffled seeks against the
saved linear trace, restoring any stateful motion first. Identify the
first differing stage and time. A missing host remains unverified.
