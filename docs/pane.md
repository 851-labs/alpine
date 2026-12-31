# Pane · compare paint and thin glass

Run `make pane` for a JSON check and three side-by-side images under
`build/pane`. Run `make pane-capture` for a four-second clip at 24 fps.
`make pane-test` checks the two shading paths and the object behind the window.
Use Blood 0.0.25, Bash and GNU Make 4.3+. The clip also needs FFmpeg with libx264.

The left window is opaque. Its painted room is frozen at normal incidence,
with reflectance 0.03 at normal incidence. The right window samples the room
along the camera ray through the pane. A red paper star hangs 440 mm behind
the glass. Watch it move against the shelves, especially between the front
and oblique views. Both windows use the same shadowed Blinn–Phong sun and
two-tone sky, with no specular light from the interior lamp.

## Match another renderer

Use linear RGB and metre coordinates. Center a 2.36 × 1.92 m pane at the
origin facing +Z. Aim a square camera from `4 * (sin(yaw),0,cos(yaw))`
at the origin, Y up, focal length 818 px for each 576 px square.
The [fixture](../examples/pane/window.blood) uses
`yaw = 0.55 * (1 - cos(2π * tick / 96))` radians.
The sun points toward normalized (−0.62, 0.13, 1).
Use ticks 24 and 72 for the same view in sun and shade. Tick 48 is the
most oblique view, about 63°. Render individual frames with

```sh
build/pane/pane render examples/nook/parts/glass.part.json 48 build/pane/look.ppm
```

The [Blood helper](../blood/glazing/response.blood) takes unit directions
pointing away from the surface. Supply the unlit paint or sampled background,
shadowed sun and reflected sky in linear RGB. The host owns how it obtains
a second layer. The [glass design](../examples/nook/parts/glass.part.json)
uses 0.12 roughness, 0.94 transmission and IOR 1.49. Decode its tint from
sRGB. The reference uses Schlick reflectance and a straight ray. It models
neither slab thickness nor refraction through curved glass.

## Compare responses

`build/pane/pane check examples/nook/parts/glass.part.json` exits 1 if
the controls fail. The probe projects the star center (−0.4, 0.1, −0.44)
onto the plane from 0° and 60°. At the second view, remove the star and
compare the same ray. With the default design the projection shifts
0.657 m. The opaque response stays fixed and the thin response changes.
The two sun fields measure the change when enabling direct light along
the mirror direction at center. These deltas are Euclidean distances in
linear RGB. The grazing check measures extra reflected red at 75° relative
to normal incidence over black with a white sky. A renderer limited to
opaque materials can run the left reference independently. Compare the changes
in each view before comparing absolute pixel values across renderers.
