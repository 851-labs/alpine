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

This is a CPU conformance scene. It exercises 97 palette entries, 31 controls
and four nonzero influences per vertex. It does not validate foot contact,
material shading or an Apple device. [Pennant](metal.md) is the separate
offscreen Metal test.

The harness first tests the readback checker itself. A 16×16 image contains
two overlapping rectangles with different windings. One has varying clip W.
Both draw orders must match hand-computed screen-space depth. A lost pixel
on an internal edge, the hidden surface showing through, incorrect depth
interpolation and nonfinite depths must fail. A one-pixel outline shift
and a small depth change on the slope must still pass.
