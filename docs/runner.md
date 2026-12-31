# Runner

Use `make runner-test runner` to exercise a packed character without a window
or GPU. Blood builds and poses a mannequin, evaluates each vertex, then draws
four views into `build/runner/runner-{0,6,12,18}.ppm`. For every frame of the
cycle run `make runner-cycle`. Inspect the frames in numeric order, 0 through 23.
Both runs also check that tick 24 returns to the first pose.

```sh
make runner-cycle
ffmpeg -framerate 30 -i build/runner/runner-%d.ppm -frames:v 24 \
  -pix_fmt yuv420p build/runner/cycle.mp4
```

## Use a packed skin

In Blood, call `atelier.evaluate_skin(vertices, shapes, controls, palette, camera, mut samples)`.
Allocate 12 floats per vertex. Discard the entire output on false. Each result
contains three consecutive float4s, the world position with w=1, unit world
normal with w=0 and clip position before division by w.

The test reads each 64-byte `atelier.SkinVertex` as little-endian data.

| Byte | Type | Field |
| ---: | --- | --- |
| 0 | f32 × 3 | Bind position |
| 12 | u8 × 4 | Joint indices, all in range even at zero weight |
| 16 | f32 × 3 | Bind normal |
| 28 | u32 | First shape record |
| 32 | f32 × 3 | Linear color |
| 44 | u32 | Number of shape records |
| 48 | f32 × 2 | UV |
| 56 | u16 × 4 | Weights summing to 65535 |

Each shape record is a float4. Multiply XYZ by the scalar control indexed by
W (an exact nonnegative integer) and add to the bind position before skinning.
Normals receive joint rotations only. Supply 1–256 rigid transforms, each a
column-major world matrix times its inverse bind, and one column-major view
projection. The evaluator checks the affine bottom row. The caller must
exclude scale and shear. Runner uses metres, Y up, a 32° vertical field of
view, near and far planes of 0.032 and 420, and depth in [0, 1].

For a native harness, include the generated `runner.h` and link `runner.a`.
See [the caller](../tests/runner.cpp) for the buffer lengths. `runner_sizes`
returns counts of vertices, indices, shape records, matrices and controls.
Call `runner_mesh` once and `runner_frame` at each phase in [0, 1].
`runner_evaluate` exposes the Blood evaluator. The sample's `runner_preview`
requires a fully visible mesh. It returns 640×480 top-down RGBA and depth.
Alpha marks the body only. The backdrop and contact ellipse are decorative.

## What a pass means

An independent C++ decoder computes the same transforms in double precision
from raw bytes. It compares all 12 components to within 0.00001 per vertex,
then rasterizes a reference mask and depth buffer. Coverage allows a one-pixel
band along the silhouette. Depth checks skip that band and sharp discontinuities.
Failures report the tick and first different vertex or pixel. At tick 6 the
test swaps two joint indices and redirects a head weight, then checks that
restoring the original vertex restores agreement.

The fixture exercises 97 palette entries, 31 controls and four nonzero
influences per vertex. It does not validate locomotion or foot contact.

The harness first tests the readback checker itself. A 16×16 image contains
two overlapping rectangles with different windings. One has varying clip W.
Both draw orders must match hand-computed screen-space depth. A lost pixel
on an internal edge, the hidden surface showing through, incorrect depth
interpolation and nonfinite depths must fail. A one-pixel outline shift
and a small depth change on the slope must still pass.

## Offscreen Metal check

**Verified on Apple M4 Max.** The isolated arm64 probe at `35dd9e6` passed
four poses and the modified-input challenge on macOS 27.2.1 with SDK 27.2
and Metal API Validation enabled. The kit used the Blood sources from
`1090b6d`. Its SHA-256 was
`f3f9d94c3a442d499b85e6d819f5b49c38fb80f954a1b8b5e0089fd741bd5e2e`.

| Draw | RGB samples | Depth samples | Outline differences | Maximum checked depth error |
| --- | ---: | ---: | ---: | ---: |
| 0 | 24,109 | 26,150 | 0 | 3.4186915e-7 |
| 6 | 23,349 | 25,173 | 0 | 2.3824757e-7 |
| 12 | 22,998 | 24,867 | 0 | 2.0453787e-7 |
| 18 | 26,026 | 28,061 | 3 | 1.5523352e-6 |
| 6 with edits | 23,352 | 25,176 | 0 | 2.3824757e-7 |

All three outline differences at tick 18 fell inside the allowed band.
The verifier reported zero bad RGB or depth samples, missing or extra
pixels outside tolerance, or invalid pixels. The original four captures
passed independent SHA-256 checks after transfer. The result is specific
to these five offscreen draws. [Pennant](metal.md) has its own hardware check.

### Repeat the check

Use Apple silicon, macOS 15 or newer and an existing macOS 15 or newer
SDK. With Blood and GNU Make on that host, run `make runner-metal`.

To prepare a standalone library elsewhere, follow the
[cross-build requirements](metal.md) and run

```sh
BLOOD_CPU=generic ALPINE_BLOOD_TARGET=aarch64-apple-darwin make OUT=build/apple runner-build
```

Bring the resulting `runner.a` and `runner.h` to `build/apple/runner/` in
the matching checkout. This single-runtime test library must stay out of
multi-library game binaries. From the checkout root on the Mac run

```sh
MTL_DEBUG_LAYER=1 bash tools/metal-check.sh build/apple/runner build/metal runner
```

This path only needs the supplied Blood library, C++ test sources, native
bridge, Metal shader and existing Apple developer tools. The script builds
the harness in a private temporary directory. No display, signing or
installation is required.

The [bridge](../platform/metal/probe.mm) submits an indexed UInt32 draw at
640 × 480 with RGBA8Unorm color, Depth32Float, less-or-equal depth testing
and no culling. A separate compute dispatch and the vertex shader call
the same [skinning function](../platform/metal/packed.metal). They consume
shape records, interleaved vertices, palette, camera and control values
in buffer slots 0 through 4. The compute pass writes three float4s per
vertex to slot 5. Use `alpine::metal::probe_packed` with caller-owned
buffers as in [the harness](../tests/runner.cpp).

The four normal draws are ticks 0, 6, 12 and 18. A fifth draw repeats tick
6 with six edits on the head. It exchanges joint indices, redirects an
influence to the root, swaps weights, moves the first shape record and
tests one and zero shape records. Each edit must independently change a
reference component by more than 0.0001.

- Each draw compares all 1,152 world positions, normals and clip vectors
  against the independent byte decoder within 0.00001 per component.
- The silhouette uses the one-pixel rule above. At least half the expected
  body pixels must have checked depth. Tolerance is 0.00002 plus the local
  depth range divided by 256. No checked depth failures are allowed.
- For lighting, the reference is the Blood preview. Sample smooth body
  regions away from the outline and depth discontinuities. At least 1,000
  pixels must qualify and at least 99% must agree within three byte values
  in every RGB channel. The checker must reject black and red/blue swapped
  images. The GPU uses a plain clear color outside the body.
- Require exit 0, no Metal validation errors and
  `PASS Metal Runner 4 poses plus challenge draw`. Only then collect the four
  new GPU RGB captures. The fifth draw is diagnostic only. Record the
  revision, device, OS, SDK, measured errors and pixel counts together.

Blood generates the mesh, deformation controls, joint and camera transforms,
CPU skinning and preview. Objective-C++ still creates the device and pipelines,
uploads buffers, encodes commands, waits and reads back each draw. Shader code
is hand-written MSL and verification is C++17. The probe recreates resources
per draw. It does not test frame scheduling, shadows, texture sampling,
presentation, performance or integration into a game.

## Stream indexed sections

Run `make runner-test runner-stream` for a headless test of a multi-frame
host. The CPU consumer deliberately delays deformation until readback.
It uses a snapshot of each submission, so overwriting the caller's buffers
or reading another slot first must leave the image unchanged.

### Build a draw list in Blood

Use [`atelier.indexed_draws`](../blood/atelier/draws.blood) with a triangle
index buffer split into ordered, non-overlapping sections. Mark each section
with a bit mask. Bits can stand for visibility sets or render passes. A section
is drawn once when any requested bit is present.

```blood
let sections=[atelier.DrawSection{first:0,count:6,mask:3},
              atelier.DrawSection{first:6,count:3,mask:1},
              atelier.DrawSection{first:9,count:3,mask:2}]
let pairs=Vec.filled<u32>(6,0)
let n=atelier.indexed_draws(12,sections,2,mut pairs)
```

This produces two commands, (0, 6) and (9, 3). Both numbers count indices.
Only the first `2*n` words belong to the current pass. Zero is a valid
clear-only pass. Negative means the input or output capacity failed
validation. The entire destination stays untouched on refusal. Check
`blood_last_trap_code()` immediately after native calls, since a trap can
also return zero. Never submit the previous contents after a failed call.

[Runner](../examples/runner/draws.blood) assigns one bit to each of its
sixteen shells. `runner_draws(mask, pairs, capacity_in_words)` accepts a
16-bit mask and returns the number of commands. Use 32 words for the
largest list. The test independently expands each selected shell into
triangles to verify the offsets, shading, coverage and depth.

[Lookout](camera.md#choosing-sections-for-each-pass) adds
world-space bounds and produces independent lists for two projections.
On a ground stream, assign the camera words to
`Submission.pairs` and the caster words to `Submission.casters`.

```cpp
// Check runtime traps, both draw counts and array capacities first.
submission.pairs = cameraWords.data();
submission.words = 2 * size_t(cameraCount);
submission.casters = alpine::metal::DrawList{
    shadowWords.data(), 2 * size_t(shadowCount)};
```

Omitting `casters` shares the camera list with the shadow pass for
compatibility. Assign `alpine::metal::DrawList{}` to clear the shadow
map without drawing any casters. Use `submission.casters.reset()` to
resume sharing the list. Both lists are validated before the stream
accepts the ticket. A stream without a shadow pass rejects an explicit
caster list. Rebuild the C++ host and adapter together. The generated
Blood C header is unchanged.

### Host contract

[Stream](../platform/metal/stream.hpp) uses one encoding thread, a fixed
target size and one immutable packed mesh. The native backend creates the
device, command queue, pipelines and three slots once. It stages vertices,
indices and shape records in private GPU buffers. Each slot has its own
palette, controls, camera, targets and readback buffers. Use the same rigid
transforms and finite inputs as the single-draw probe.

1. Open a stream with `open_stream`. The mesh must pass `PackedMesh::valid()`.
2. Choose a free slot from 0 to 2. Submit a strictly increasing positive
   ticket with the palette, camera, controls and draw list. Input lengths
   count floats or words. The host can reuse those arrays when submit returns.
3. Read a specific slot with its matching ticket into 12 floats per vertex,
   one float per depth pixel and four bytes per color pixel. The read waits
   for that slot's command. A rejected request leaves the slot unchanged.
   A failed GPU completion retires the slot and invalidates the output.
   Destroying the stream waits for outstanding work.

The application owns presentation, resize, minimization and window
occlusion. Stop submitting when a drawable is unavailable. To change
the size of these fixed targets, retire the outstanding tickets and
open a new stream with the new dimensions. Destruction can block.
There is no latency guarantee for window transitions in this probe.

The [schedule](../tests/runner_stream.hpp) fills all slots, retires them out
of order and reuses each one. The harness varies horizontal projection as
well as pose and visibility. It zeroes the submitted arrays immediately.
An empty pass must clear all 307,200 depth and alpha samples. The next
submission to that slot must restore the character. Captures 0, 1 and 2
come from tickets 1, 4 and 7.

### Separate Apple check

**Hardware validation pending for the stream.** Use `make runner-stream-metal`
on an isolated Apple silicon host with the requirements above. With a
matching prebuilt arm64 archive and header, use

```sh
MTL_DEBUG_LAYER=1 bash tools/metal-check.sh build/apple/runner build/metal-stream stream
```

Require exit 0, no Metal validation errors and `PASS Metal Runner stream`.
Compare the three RGB captures only after a successful run. The Metal test
reuses Runner's MSL and verification thresholds. It exercises offscreen
encoding and inspection. It does not measure throughput or cover presentation,
resizing, shadow passes, material textures or game integration.

## Check a moving shadow on CPU

Run `make runner-test runner-light`. Inspect `build/runner/light/runner-light-{0,60,120,180}.ppm`
for four quarter turns of the light. The harness repeats the 24-pose cycle
ten times under one orbit of the light, checking 240 sequential frames.
Use the same `OUT` for both targets if you override the build directory.

The [Blood example](../examples/runner/light.blood) takes the evaluated
character and the current preview. It builds a [light projection](camera.md#sharing-a-light-projection)
over a three-metre square and casts the indexed mesh into a 256 × 256
map. It projects camera rays onto a floor at Y = −0.08 m and tests the
receiver plane with a 2 mm bias. Only the floor receives this shadow.
The body retains its original shading. Alpha still marks the character
so view the RGB channels for the composited image.

The [independent check](../tests/runner_light.hpp) reconstructs the light
axes, projects all 1,152 vertices per frame and rasterizes the reference
depth. It compares coverage and depth using Runner's edge tolerances.
Every fourth pixel in both axes is a candidate for a floor probe. The
check requires both lit and shadowed samples in every frame, away from
ambiguous edges. It checks every alpha value and all character colors.
At tick 48 the same pose has a different light. Reusing tick 0 depth
must fail. A vertically flipped map must also fail. Invalid phase, short
depth output and an invalid final index must leave all outputs untouched.

This is a CPU reference for two passes. It runs independently of the
three-slot stream and does not exercise Metal shadow rendering.

## Stream two passes

Use `make runner-test runner-ground` to exercise the same 240 light frames
through the [stream](../platform/metal/stream.hpp). Each of 80 batches
submits three tickets before reading any of them. The test overwrites
dynamic inputs after submission. The CPU backend defers rendering until
readback. It uses Blood for the mesh and an independent C++ implementation
for the packed light, checked against the direct Blood image. Inspect
`build/runner/ground/ground-{0,60,120,180}.ppm`.

### Host inputs

Use `open_ground_stream` with the packed and receiver shader paths, a
validated mesh, width, height and a square shadow size. The fixture uses
640 × 480 with a 256 × 256 map. Rebuild the C++ host and adapter together.
The submission and readback structs gained optional fields. The ordinary
stream leaves these fields empty.

Supply 40 finite floats from [`runner_ground`](../examples/runner/receiver.blood)
in `Submission.ground`, set `groundFloats` to 40 and provide one float per
shadow texel in `Readback.shadow` with the corresponding `shadowFloats`.
The [shader](../platform/metal/ground.metal) accepts the following rows
of four floats.

| Float offsets | Values |
| --- | --- |
| 0–15 | Column-major light clip matrix |
| 16–19 | World-space camera eye XYZ and horizontal floor Y |
| 20–23 | Ray XYZ at the top left corner and bias in normalized depth |
| 24–27 | Ray step right one pixel and receiver depth step right one texel |
| 28–31 | Ray step down one pixel and receiver depth step down one texel |
| 32–35 | Shadow RGB in [0,1] and one reserved float |
| 36–39 | Lit RGB in [0,1] and one reserved float |

Use pixel centers to evaluate the ray. Recompute the depth for each
comparison tap on the receiving plane. Clamp the test depth to at most 1
before the less-or-equal comparison. At frame 0, pixel (266, 346) has an
empty tap past the back plane. Without the clamp the red channel drops
from 134 to 125. The regression requires full light there.

### Isolated hardware check

After the 240-frame test, the first three probes reuse one pose and light.
One draws both passes, one draws only the caster and one draws only the
character. Readback in reverse order must preserve the two depth maps,
clear the omitted pass and retain the caster’s footprint on the floor.
On the CPU, 4,112 visible floor pixels changed by more than 40 levels in
the red channel when the caster was removed. An old consumer that reused
the main list for both passes failed the camera-only depth check.

A fourth probe immediately reuses the retired slot while the two older
submissions are outstanding. The camera sees eight shells and the light
sees ten. Five appear in both. The reference projects the original shell
indices separately for each pass. This detects a backend that honors
empty lists but reuses the camera ranges when both lists are nonempty.

**Apple validation pending for these two passes.** Run `make runner-ground-metal`
or use a matching prebuilt arm64 archive and header.

```sh
MTL_DEBUG_LAYER=1 bash tools/metal-check.sh build/apple/runner build/metal-ground ground
```

Require exit 0, no Metal API validation errors, `PASS separate camera and caster lists`,
`PASS partial lists` and `PASS Metal Runner ground`.
The native host owns the device, pipelines, textures, encoding, waits
and readback. Each slot gets its own Depth32Float shadow map. The first
render pass casts the indexed posed mesh. The second uses a fullscreen
triangle to shade the floor from the stored depth and then draws the
character. A separate compute encoder inspects the vertices.

The same independent checks cover the character, light map and fully lit
and shaded probes. The filter check reconstructs the floor from actual
device depth to separate rasterization differences from shading errors.
It requires at least 100 partially shaded pixels per frame and allows at
most 1% of them to differ by more than three byte values in any channel.
Sky color is outside the comparison. The Metal path uses a flat clear.
Only the ground receives the moving shadow. The character uses its
existing material. This probe does not cover presentation, resizing,
HDR output, character self-shadowing or GPU performance.
