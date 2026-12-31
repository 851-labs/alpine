# Run, take off and land

```sh
make stride
make stride-capture
```

The [Stride example](../examples/stride) rebuilds two editable
[Atelier](../blood/atelier) assets from [Piper](piper.md). It keeps the
same meshes, takeoff and landing times, fixed camera and moving track.
The left take uses straight knees and a rigid scarf. The right uses a
two-link leg solve, a compression and recovery pass on the body, elbow
and ear motion, and a weighted scarf. The baseline is an authored
comparison for this example.

The first command checks 97 ticks and saves `before.json` and
`after.json` in `build/stride`. The second streams both takes through
the CPU renderer into FFmpeg and writes `build/stride/stride.mp4`.
Use GNU Make 4.3+, Bash, Blood 0.0.25 and FFmpeg with libx264. For
concurrent jobs choose a separate `OUT` per job. Run `make stride-test`
for the Blood tests.

## Edit one part

- [Motion](../examples/stride/motion.blood) owns timing and joint turns.
  The stance target travels back by 0.09 units per tick at 24 Hz. Load
  the jump at tick 33, take off at 36, reach the apex at 48, land at 60
  and compress at 63. A parabola controls the root during flight.
- [Scarf](../examples/stride/scarf.blood) samples the moving collar and
  adds a wave with increasing lag along nine joints. It owns its fabric,
  stripe and edging. The motion is kinematic. There is no cloth solver
  or runtime collision response.
- [Stage](../examples/stride/stage.blood) renders both models with the
  same lens. It reads ordinary baked assets, so a pose edit needs no
  changes to the camera or encoding pipeline.

After compiling, rerun only the asset and checks during a pose edit.

```sh
build/stride/stride check build/piper/piper.json build/stride
build/atelier/atelier measure build/stride/after.json 97
build/atelier/atelier preview build/stride/after.json build/stride/landing.ppm 63 52 9
```

## Find foot sliding in the baked poses

For other rigs, use [the contact take checker](footing.md). It accepts evaluated
markers and contact targets without importing a mesh or changing the rig.

`plants` compares 57 scheduled foot contacts across both feet. At each
one it transforms a point on the sole from ankle space into world space,
then compares it to a moving target on the track. A stationary foot can
still slide relative to this surface. The check skips flight and recovery
steps. It records the worst tick, side and Euclidean distance in model
units. The improved take must stay within 0.000001 units, and the
straight-legged comparison must reproduce more than 0.1 units of error.

To reuse [the contact check](../examples/stride/contacts.blood), give
`Plants.check` a side name, tick, posed joint, local contact point and
world target. Replace the example's stance schedule and dimensions with
your own. One point per stance sample catches sliding at that location.
It does not measure toe or heel intersections elsewhere on the boot.

## Use the helpers with another rig

`atelier.solve_leg(link, down, forward, pitch)` returns local thigh,
knee and ankle X rotations in degrees. Each link has the same length
and points down at bind. The ankle target is relative to the hip in the
parent's YZ plane, positive Z forward. Unreachable targets clamp to full
extension. The returned rotations preserve the requested sole pitch.
The host controls contact timing, speed and the root trajectory.

`atelier.ribbon` takes named cross sections in a joint's bind coordinates.
A section supplies a center, a half-width vector, an optional convex bow
and a bone. Neighboring sections blend across the intervening rows.
Use the same section list and subdivision count with adjoining width
intervals to change material without opening a seam. The output is an
ordinary version 2 triangle mesh with explicit weights.

The JSON comparison reports ankle heights, peak knee flexion in degrees,
root height at the apex and RMS movement of skinned scarf vertices in
chest space per tick. Removing chest movement isolates the fabric.
Nine clearance probes test all three fabric panels against the tail,
tip and metal band. The main panel also has area and edge strain limits.
Failures identify the worst tick. Other collision pairs are outside
this check.
