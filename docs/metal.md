# Pennant on Metal

Pennant is a small offscreen validation scene. Two connected panels bend
around a fixed point. Each vertex can use four joints. The mesh uses a
different joint order on alternate vertices. That makes a shader that ignores
indices fail even when the weights sum to one.

## Verify the Blood frame on a CPU

Run from the root with Blood 0.0.25, GNU Make 4.3+, Bash and a C++17 compiler.

```sh
make pennant-test pennant
```

`pennant-test` checks the bind pivot, near and far planes, invalid cameras and
the Atelier package. `pennant` builds and calls the generated static library,
reads back its packed floats on the CPU and prints maximum absolute errors
for world and clip coordinates. It deliberately drops a weight, exchanges
camera elements and breaks a joint index. The mask checker must reject a
blank frame, a pixel outside the shape and a hole along an internal edge.

## Validate on an isolated Mac

### Verified hardware result

Pennant [1bece09](https://github.com/851-labs/alpine/commit/1bece09)
with Blood frame source `4748f94` passed on an Apple M4 Max running
macOS 27.2.1 with SDK 27.2 and Metal API validation enabled. The isolated
process exited 0. Both original 640 × 480 RGB captures matched their
recorded SHA-256 digests.

| Pose | Maximum Metal world error | Maximum clip error | Expected / observed body pixels | Differences within edge band | Outside tolerance |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0 | 1.31130218e-8 | 2.92048112e-7 | 23,674 / 23,674 | 0 | 0 |
| 1 | 1.15599281e-7 | 3.82667781e-7 | 19,305 / 19,304 | 1 | 0 |

The single differing pixel in pose 1 was
inside the allowed one-pixel silhouette band. These results cover this
revision's two offscreen poses only. They establish no frame-time or
game integration result.

[Runner](runner.md) uses a separate packed vertex layout and shader.
Its Metal run is pending. The shared host on main has since gained support
for both layouts. Use the linked Pennant revision for the original run.

### Reproduce the probe

This probe targets Apple silicon, macOS 15 or newer and a macOS 15 SDK.
It requests [Metal 3.1](https://developer.apple.com/documentation/metal/mtllanguageversion/version3_1)
and uses a top-left framebuffer origin.

On a Mac with Blood, GNU Make and the Apple developer tools already available,
run `make pennant-metal` with GNU Make. Alternatively, prepare an Apple silicon
library in a **separate output directory** on a Blood cross-build host.

```sh
BLOOD_CPU=generic ALPINE_BLOOD_TARGET=aarch64-apple-darwin make OUT=build/apple pennant-build
```

Pennant runs alone. It uses a single unprefixed Blood runtime so the Linux
host does not need to perform a Darwin relocatable link. Keep this archive
out of multi-library games. Existing Alpine library targets keep their
runtime prefixes. The Linux verification used Clang 18 and an isolated
toolchain with LLVM's Darwin archive tool available at the Apple libtool
path required by Blood 0.0.25. A standard Linux installation may lack it.
Keep host system tools unchanged.

Use the same source revision on both hosts. Bring the matching `pennant.a`
and `pennant.h` to `build/apple/pennant/` on the Mac. From that checkout run

```sh
MTL_DEBUG_LAYER=1 bash tools/metal-check.sh build/apple/pennant build/metal
```

The shell script uses the existing Apple compiler, Foundation and Metal.
It needs no game, display, signing, network access or application install.
The test submits a real indexed draw to 640 × 480 RGBA8 and Depth32Float
targets in each pose. It clears depth to one and uses less-or-equal with writes enabled. It also dispatches an inspection kernel that calls the same vertex
math and reads back six world and clip vectors per pose. Both stages request conservative
[Metal math](https://developer.apple.com/documentation/metal/mtlcompileoptions/mathmode)
with fast math disabled. The kernel and the draw are separate. The silhouette test checks the rasterized result.

Success requires all of the following.

- The CPU and GPU each match the independent double-precision reference
  within 0.00001 per component before perspective division.
- The readback has no missing or extra coverage outside a one-pixel band
  around the visible outline. Internal edges have no exemption. Both tints
  must appear with at least 100 pixels apiece.
- A sample near each triangle centroid matches projected depth within
  0.00001 and perspective-correct tint within two byte values per channel.
  This checks raster depth and tint placement independently of the kernel.
- The process exits zero and prints `PASS Metal readback and two raster frames`.
  Only then use the new `pennant-0.ppm` and `pennant-1.ppm`. The RGB files
  preserve the clear color. Alpha is used as a coverage mask during testing.

Keep the device name, source revision, maximum errors, coverage counts and
both frames together. A CPU pass or a cross-compiled archive alone says
nothing about execution on Apple hardware.

## Reuse the interface

[Atelier](../blood/atelier/gpu.blood) writes column-major float matrices acting
on column vectors. `posed.palette(bind, mut dst, slot)` writes the sampled
mesh-space transform times the inverse of the rigid bind transform into a
16-float slot. `atelier.camera_clip` takes eye, target, up, vertical field of
view in degrees, aspect, positive near and far distances and a 16-float
output. It uses a right-handed view and maps visible depth to [0,1] after
division. Check the boolean return before consuming either output.

The [sample](../examples/pennant/main.blood) exports `pennant_frame` with a
phase from 0 to 1. Each call fills five disjoint arrays owned by the caller.
The generated header gives element counts as separate arguments.

| Array | Layout for this fixture |
| --- | --- |
| Vertex | Six records of position XYZW, weights and tint RGBA, all float4 |
| Joints | Six records of four unsigned 16-bit indices |
| Index | Twelve unsigned 16-bit indices, four triangles |
| Palette | Four column-major float4x4 matrices |
| Clip | One column-major float4x4 matrix |

### Upload an existing Atelier rig

For a validated indexed mesh, resolve the binding once in the same joint
order used by the animation sampler. These are the two calls that fill the
static buffers and the per-pose buffer, respectively.

```blood
let rest=asset.pose(0,true)?
let binding=asset.bind_mesh(mesh,rest)?
let vertices=Vec.filled<f32>(12*mesh.vertices.len(),0.0)
let joints=Vec.filled<u16>(4*mesh.vertices.len(),0)
let matrices=Vec.filled<f32>(16*rest.len(),0.0)
assert binding.pack_skin(rest,tint,mut vertices,mut joints)
let frame=asset.pose(tick,false)?
assert atelier.skin_palette(rest,frame,mut matrices)
```

Keep the vertex and joint arrays between ticks. Upload triangle indices
separately in their authored order after checking they fit in 16 bits. Tint
is linear RGB in [0,1]. Repack when the mesh, weights, bind pose or joint
order changes. Recompute only the palette for an animation edit. The
[packing code](../blood/atelier/skin_buffers.blood) handles one to four
influences, zeroes unused slots and rejects inconsistent rest points.
Discard the output on failure. The
[regression](../blood/atelier/skin_buffers_tests.blood) decodes the packed
values and compares them with `Binding.points` across five sampled poses.

### Remaining platform code

The reusable [Metal probe](../platform/metal/probe.hpp) accepts those layouts
with other mesh sizes. The [native bridge](../platform/metal/probe.mm) creates
the device, compiles [MSL](../platform/metal/skin.metal), creates resources,
encodes commands, waits and reads back pixels. The harness recreates pipelines
per pose. This is a correctness check. A real renderer should cache them and
schedule uploads and draws without waiting per object.

Blood owns the data, animation, bind conversion and camera. The platform
bridge remains Objective-C++, shaders remain hand-written MSL and the
independent verifier is C++17. This first probe does not cover presentation,
material translation, normal skinning, lighting, scene
submission or performance. Keep existing render paths until their outputs
are independently checked.
