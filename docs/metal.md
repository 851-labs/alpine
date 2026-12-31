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

The Metal probe is experimental. The first verified run covers the Linux CPU path. Apple hardware validation is pending.

On a Mac with Blood, GNU Make and the Apple developer tools already available,
run `make pennant-metal` with GNU Make. Alternatively, prepare an Apple silicon
library in a **separate output directory** on a Blood cross-build host.

```sh
ALPINE_BLOOD_TARGET=aarch64-apple-darwin make OUT=build/apple pennant-build
```

Use the same source revision on both hosts. Bring the matching `pennant.a`
and `pennant.h` to `build/apple/pennant/` on the Mac. From that checkout run

```sh
bash tools/metal-check.sh build/apple/pennant build/metal
```

The shell script uses the existing Apple compiler, Foundation and Metal.
It needs no game, display, signing, network access or application install.
The test submits a real indexed draw to a 640 × 480 RGBA8 texture in each
pose. It also dispatches an inspection kernel that calls the same vertex
math and reads back six world and clip vectors per pose. Both stages request conservative
[Metal math](https://developer.apple.com/documentation/metal/mtlcompileoptions/mathmode)
with fast math disabled. The kernel and the draw are separate. The silhouette test checks the rasterized result.

Success requires all of the following.

- The CPU and GPU each match the independent double-precision reference
  within 0.00001 per component before perspective division.
- The readback has no missing or extra coverage outside a one-pixel band
  around the visible outline. Internal edges have no exemption. Both tints
  must appear with at least 100 pixels apiece.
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

The reusable [Metal probe](../platform/metal/probe.hpp) accepts those layouts
with other mesh sizes. The [native bridge](../platform/metal/probe.mm) creates
the device, compiles [MSL](../platform/metal/skin.metal), creates resources,
encodes commands, waits and reads back pixels. The harness recreates pipelines
per pose. This is a correctness check. A real renderer should cache them and
schedule uploads and draws without waiting per object.

Blood owns the data, animation, bind conversion and camera. The platform
bridge remains Objective-C++, shaders remain hand-written MSL and the
independent verifier is C++17. This first probe does not cover presentation,
material translation, normal skinning, depth testing, lighting, scene
submission or performance. Keep existing render paths until their outputs
are independently checked.
