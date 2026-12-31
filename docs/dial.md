# Dial · walking from dusk into lamplight

Run `make dial` for a JSON check and three comparison frames.
`make dial-capture` records a four-second, 24 fps walk into a clock shop.
`make dial-test` exercises the Blood library and doorway fixture. Use
Blood 0.0.25 and GNU Make 4.3 or newer. Only the clip needs FFmpeg with
libx264. The scene runs on the CPU without a display.

| Left | Right |
| --- | --- |
| The same evening sky reflected everywhere | The surface blends from sky to a warm room reflection |
| Lamps contribute diffuse light only | The same lamps also contribute local GGX highlights |

The two sides share rays, exposure, texture samples, lamp positions and
visibility. Look at the oak floor, pale stone counter, clock rim and brass
weights. The clock is already indoors when the viewer is outside. Walking
through the door should never switch its lighting all at once.

```sh
build/dial/dial check
build/dial/dial render 60 build/dial/threshold.ppm
```

Render any tick from 0 to 96. Both halves are 512 × 512 with four
subpixel samples per pixel, averaged in linear RGB before tone mapping.
The thin black center bar separates the views.

## Use it on a surface

The host supplies a unit direction toward the eye, a geometric normal,
a sampled shading normal and filtered radiance in linear RGB. Measure
depth **at the receiving point**. For a doorway plane, take the dot
product of the inward unit normal with the point minus the threshold.
Only use that depth in the room associated with the surface.

```blood
let light=outdoor
light.reflected=surface.room_reflection(outdoor.reflected,room_probe,depth_m,1.45)
let rgb=surface.shade(material,sample,light)
for source in lamps {
    let direct=surface.shadowed_lamp(material,sample,point,light.eye,normal,source,walls,0.00001)
    rgb=rgb.add(direct.diffuse).add(direct.specular)
}
```

If the renderer already lights diffuse surfaces, add only `direct.specular`.
Evaluate fill, the sun, transmission and environment reflection once. Do
not multiply the lamp highlight by the environment blend. For an existing
shadow map, use `surface.lamp(material,sample,point,eye,source,visibility)`
with visibility in [0,1]. Both local terms must share that visibility.

- [Reflection](../blood/surface/room.blood) preserves the original value
  outside. The interior contribution follows a cubic smoothstep with zero
  slope at each end. Supply a positive blend distance in metres. A
  nonpositive width requests a hard boundary. Dial shortens the reach of
  the sky beyond the sides of its opening.
- [Lamp](../blood/surface/room.blood) takes a center, linear RGB intensity,
  radius and cutoff range in metres. For distance d, range R and radius r,
  the multiplier inside the range is `(1 - (d/R)^4)^2 / (d² + r²)`.
  Radius also broadens the GGX lobe. This is an approximation to an area
  light. The cutoff and its slope go to zero at R.
- [Shadow rays](../blood/surface/shadow.blood) use the open segment from
  receiver to lamp center. The sample shares opaque axis-aligned boxes
  between camera and shadow queries. Bias the start along the geometric
  normal only enough to clear reconstruction error. Keep the bias below
  nearby wall thickness. The test includes a 0.1 mm blocker and a wall
  beyond the emitter. Use `surface.path(origin, delta)` to retain the
  original displacement for the slab calculation. A box that starts
  at a lamp exactly 1.9 m away leaves it visible. A lamp just inside
  that box is blocked. No distance tolerance is subtracted from the
  segment. Existing `Path` literals with only `origin` and `inverse`
  retain the older reciprocal arithmetic and its rounding limits.

## Read the measurements

`check` exits 1 for a failed comparison. Color distances are Euclidean
distances in linear RGB before tone mapping. The checks sample a 17 × 17
grid of rays per view across the walk.

- `exterior_max` must be zero across more than 1,000 sampled exterior hits.
  Both lamps have finite ranges that end inside the room. A deliberately
  different test lamp has enough reach to illuminate the outside.
- `fixed_sky_min` and `sheltered_sky_max` measure sensitivity to switching
  off only the sky reflection on wood, stone and brass at least 1.45 m
  inside. The left must respond and the right must stay unchanged across
  more than 1,000 `indoor_samples`.
- `wood_spec`, `stone_spec` and `metal_spec` measure the largest changes
  when enabling only lamp highlights in the corrected view. A visible
  lamp behind the doorway must give positive `doorway_light`. Placing the
  same setup behind masonry must give zero `wall_leak`.
- `max_blend_step` measures the largest fraction of the environment change
  over a 1 cm step along the centerline. `crossing_delta` compares a fixed
  floor point with the eye 1 mm either side of the doorway. The same
  point is tracked for all 97 ticks. `largest_step` measures its largest
  adjacent change, ending at `step_tick`.

This is a direct lighting test. The room and sky probes are analytic
approximations. The example uses hard shadow rays against the listed
boxes. Decorative curved surfaces do not cast exact mesh shadows.
There is no automatic room detection, indirect light transport or GPU
performance measurement.
