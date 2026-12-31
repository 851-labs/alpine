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
For pixel (x,y) with depth d > 0, recover the world sample with

```blood
let u=(x.to_f64()+0.5-cam.width.to_f64()*0.5)/cam.focal
let v=(cam.height.to_f64()*0.5-y.to_f64()-0.5)/cam.focal
let point=frame.point(atelier.v(u/d,v/d,1.0/d))
```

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
Rebuild it for moving casters or changes in light direction. It assumes
opaque geometry and leaves material response and tone mapping to the caller.

For sloping faces use `sun.visibility_on(point,geometric_normal,bias)`.
Each tap tests the depth of the receiving plane at its own location.
This keeps a slope from incorrectly shadowing itself even with a nearby
blocker. Use the geometric face normal before applying any normal map.
At grazing incidence the plane estimate becomes less reliable. A normal
with a component below 0.000001 in magnitude along the light direction
falls back to a constant test depth.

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
