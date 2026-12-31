# Driving a camera from gameplay

Use `atelier.perspective` with the eye and three unit axes from the same simulation
sample as the scene. The example below looks along world X with world Z up.
Run `make atelier-test` to check projection, raster depth and shadows.

```blood
let frame=atelier.Pose{
    p:atelier.v(12.0,-2.0,7.0),
    x:atelier.v(0.0,1.0,0.0),
    y:atelier.v(0.0,0.0,1.0),
    z:atelier.v(1.0,0.0,0.0)
}
let cam=atelier.perspective(frame,160,90,90.0,1.0)?
let pixels=atelier.canvas(cam)
let p=cam.project(atelier.v(16.0,0.0,8.0))
```

The columns are **right**, **up** and **forward**. Either handedness works.
Width and height are in pixels. Field of view is horizontal in degrees.
Use one unit for the eye, mesh coordinates and positive near distance. Invalid
frames, dimensions and projections fail with `atelier.Issue`. Supply a new
frame as the player moves. `lens(yaw)` and `orbit` are for turntable previews.

Here `p` is (120, 25, 0.25). Screen Y runs downward. Pixel centers have a
half-pixel offset. A positive Z is reciprocal forward distance, including for
points outside the viewport. Zero means the point failed the near test.
`pixels.draw(cam,triangle)` clips triangles that cross the near plane.
For pixel (x,y) with depth d > 0, recover the world sample with the
same projection. Build the ray grid once per perspective camera.

```blood
let grid=cam.rays()?
let ray=grid.ray(x.to_f64()+0.5,y.to_f64()+0.5)
let point=grid.eye.add(ray.scale(1.0/d))
```

The grid stores the eye and three world vectors. The top left **edge**
uses `corner`. Each pixel adds `dx` to the right or `dy` down. Send these
vectors to a fullscreen shader or sample fractional coordinates directly.
Rays have unit forward depth. Normalize only when you need a direction
or a distance along the ray. Turntable previews have no perspective grid.

## Use the same perspective on a GPU

Keep the lens that generated the rays. Pass the far plane in the same
units as the near plane. This also preserves roll and the handedness
of the original frame.

```blood
let matrix=Vec.filled<f32>(16,0.0)
if !cam.clip(420.0,mut matrix) { return false }
```

Upload the 16 floats in column-major order. Multiply by a world position
with W = 1. After dividing XYZ by clip W, X and Y span [−1, 1] with Y
pointing up. The near plane has depth zero and the far plane has depth
one. Use a top-left viewport to match `cam.project`. Its reciprocal
forward depth corresponds to **1 / clip W**. The GPU depth channel stores
clip Z divided by clip W.

If you have a vertical field of view and a look-at target, the existing
`atelier.camera_clip` entry point still accepts those directly. Check
the boolean before submitting either matrix. A failed call leaves the
destination unchanged, so you can explicitly keep the last good frame.
Turntable cameras, short buffers and a far plane at or before the near
plane fail. Both APIs reject coefficients outside ±1e30.

## A horizon that follows the world

Use the world's up direction and a few color stops. This example puts
a warm horizon between a blue sky and a dark sea in a Z-up world.

```blood
let stops=[
    atelier.SkyStop{altitude:-0.4,rgb:atelier.v(28.0,53.0,89.0)},
    atelier.SkyStop{altitude:0.0,rgb:atelier.v(255.0,202.0,163.0)},
    atelier.SkyStop{altitude:0.6,rgb:atelier.v(88.0,154.0,227.0)}
]
pixels.paint_sky(cam,atelier.V{z:1.0},stops,0.12)?
```

Altitude is the sine of elevation, from −1 straight down to +1 overhead.
Supply at least one stop in strictly increasing order. The renderer blends
RGB values in the 0–255 display range and holds the outer colors beyond
the stops. Translation leaves the horizon in place. Pitch and roll move it.
The last argument controls edge darkening. Set it to zero for uniform
brightness. For falloff in [0,1] and radius r measured from the optical
axis in focal lengths, the multiplier is `max(0, 1 - falloff * r²)`.

Only empty depth samples receive a background. Draw it before the HUD.
The gradient leaves depth untouched and rejects invalid input before
writing any pixels. The ordinary `canvas` background stays available.
Run `make atelier-test` for the projection and sky checks.

## Choosing sections for each pass

Run `make lookout-test lookout` from the repository root. The
[Blood example](../examples/lookout/visibility_tests.blood) places a
shadow caster outside the camera frustum and keeps its original index
range in the light pass. The [native test](../tests/lookout.cpp)
compares the draw lists against an independent eight-corner check on
80 boxes across 64 camera views and 64 light views.

Build a clip volume from the exact 16 floats uploaded for each pass.
Use a separate output for each list. A camera can lose sight of a
caster while its shadow still crosses a visible path.

```blood
let matrix=Vec.filled<f32>(16,0.0)
if !cam.clip(420.0,mut matrix) { return false }
let eye=atelier.frustum(matrix)?
if !sun_view.clip(-25.0,25.0,mut matrix) { return false }
let light=atelier.frustum(matrix)?
let main_count=eye.draws(elements,sections,boxes,1,mut main_pairs)
let shadow_count=light.draws(elements,sections,boxes,2,mut shadow_pairs)
if main_count<0 || shadow_count<0 { return false }
```

- Use one world-space `atelier.Bounds{low,high}` per
  `atelier.DrawSection{first,count,mask}`. Track the full deformed mesh.
  For a rotated box, transform all eight local corners and extend the
  bounds around them. Taking just the minimum and maximum corners can
  lose a visible limb. Include all casters in the light depth range.
- The example assigns bit 1 to the camera and bit 2 to the light. A
  mask of 3 allows both. Offsets and lengths count indices. Keep
  nonoverlapping triangle ranges in index order. Gaps are allowed.
- Provide room for two unsigned 32-bit words per surviving section.
  The result counts pairs. Zero is an empty pass. A negative result
  leaves that list untouched, including for a malformed hidden range
  or inverted box. Validate both counts before submitting the frame.
- For custom submission use `eye.may_see(box)`. It rejects a box only
  when one clip plane excludes the entire box. It retains exact contact,
  a small rounding margin and malformed bounds. This conservative test
  can keep extra geometry. It does no occlusion testing.

The matrix uses column vectors and clip depth from zero to W. Supply
a valid projection. The constructor checks length, coefficient range
and a nonzero W row. For the [native example](../examples/lookout/main.blood),
flatten section triples to UInt32 and bounds to six floats per box in
minimum XYZ, maximum XYZ order. Slice lengths count scalars. Check
`blood_last_trap_code()` immediately after `lookout_draws` even for an
empty pass. The bridge converts flat tables on each call. A Blood
renderer can retain the typed tables and reuse its command buffers.

## Casting a directional shadow

Use a separate orthographic map to test whether the sun reaches each surface.
An object outside the camera can shadow a visible wall. Submit every caster
in the same pose used for the picture.

```blood
let sun=atelier.sun_map(center,toward_light,across,1024,512,0.02)?
for tri in geometry { sun.cast(tri) }
let visibility=sun.visibility(point,0.03)
```

The map projects along the direction **toward** the source. Give it an
independent vector for the horizontal axis. This example covers 20.48 by
10.24 world units around the center. Triangles cast from either side. Four
neighboring depth tests blend to a visibility in [0,1]. Samples outside
the map receive full light. Multiply the direct contribution by visibility
before adding ambient light. The example bias moves the test 0.03 world
units toward the sun. Too little can cause self-shadowing, too much can
detach a contact shadow.

This is a CPU depth map with a fixed footprint. Budget eight bytes per texel.
Rebuild it when the projection changes. It assumes
opaque geometry and leaves material response and tone mapping to the caller.

For sloping faces use `sun.visibility_on(point,geometric_normal,bias)`.
Each tap tests the depth of the receiving plane at its own location.
This keeps a slope from incorrectly shadowing itself even with a nearby
blocker. Use the geometric face normal before applying any normal map.
At grazing incidence the plane estimate becomes less reliable. A normal
with a component below 0.000001 in magnitude along the light direction
falls back to a constant test depth.

## Moving shadows under a fixed light

Use one CPU depth map for a level with a moving player and fixed scenery.
Cast the scenery before the first call to `begin_frame`. Keep the map
alive across frames, even when the player camera moves.

```blood
let map=view.canvas()
for tri in scenery { map.cast(tri) }
for frame in frames {
    let restored=map.begin_frame()
    for tri in frame.casters { map.cast(tri) }
    // Sample visibility or export depth here.
}
```

Call `begin_frame` even on a frame with no moving casters. It restores the
previously covered scenery and returns the number of distinct texels
restored, initially zero. A closer write saves the old depth only once per
texel. Later writes to that texel still use the usual nearest-depth test.
A moving object behind a fixed wall costs no saved depths there.

This uses one boolean per texel plus a saved index and depth per changed
texel, with space retained across frames. For a moving sun, a new map
extent or a change to the fixed geometry, start with a fresh canvas. If
most texels change every frame, rebuilding can be cheaper. Calling
`cast` without ever calling `begin_frame` keeps the original behavior.

Run `make runner-test` to compare the layered map with a complete redraw
across overlapping casters, movement and an empty frame.

## Sharing a light projection

Build a `SunView` once per light pose. A renderer can take its clip matrix
without allocating a depth texture on the CPU. For a reference image,
allocate a map from the same view and cast the same world-space triangles.

```blood
let view=atelier.sun_view(center,toward_light,across,1024,512,0.02)?
let matrix=Vec.filled<f32>(16,0.0)
let matrix_ok=view.clip(-2.0,2.0,mut matrix)
let map=view.canvas()
for tri in geometry { map.cast(tri) }
let depth=Vec.filled<f32>(1024*512,1.0)
let depth_ok=map.depth01(-2.0,2.0,mut depth)
```

Check both booleans before using the outputs. Multiply the column-major
matrix by `(world.x, world.y, world.z, 1)`. Clip X and Y span −1 to 1.
The top-left texel begins at (−1, 1). Read depth row by row from the top.
Both plane arguments are signed distances from `center` along the unit
light direction. Here the front plane at +2 maps to 0 and the back plane
at −2 maps to 1. Clear to 1 and keep the smaller depth. Leave space at the
back because it has the same depth as an empty texel.

Fit all casters inside the volume. The CPU rasterizer keeps the nearest
surface without clipping against these planes. `depth01` rejects an
out-of-range stored sample before writing any output. An occluded point
can still lie outside the interval. See the [moving caster test](runner.md#check-a-moving-shadow-on-cpu)
for a check of every vertex before the pass.
