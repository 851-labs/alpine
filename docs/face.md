# Checking facial landmarks

Use `FaceTake.check()` for an offline spot check of selected points. The check
runs only when called. It reads the samples once and does no skinning, rendering
or simulation. Work scales with the number of landmarks times sampled ticks.

## Collect a take

1. Choose a few stable vertex identities, such as both eye corners and a lip.
   Give each `FaceLandmark` a unique name and an independently authored
   `neutral` position in head space. A faulty idle frame used as the reference
   can conceal the very drift being measured.
2. Pick a nonnegative `limit` in the same length units. Use strictly increasing
   ticks. For each `FaceSample`, supply the rigid `head` pose and evaluated
   `points` in the same model or world frame, in landmark order. Remove any
   instance scale from both first. For an indexed skin, validate the asset,
   bind once with `Asset.bind_mesh` at rest and gather the selected vertices
   from `Binding.points(frame)`. Reuse evaluated points when available.
3. Leave `target` empty for neutral frames. For an expression, supply a complete
   list of absolute head-local positions for that tick. Copy neutral positions
   for unaffected points. A smile still checks the forehead.
4. Put the landmarks, samples and limit in a `FaceTake`. Call `take.check()?`.
   For every point the check subtracts the head origin, applies the transpose
   of its rotation and measures Euclidean distance to the selected target.

`FaceReport.checked` and `failed` count point samples. A distance equal to the
limit passes. On failure, `first_tick` identifies the earliest breach.
`point`, `tick` and `worst` identify the largest residual, even on a passing
take. Ties keep the earliest tick and then the first landmark in input order.
A residual localizes drift. Inspect the weights and target to find its cause.

Empty takes, blank or duplicate names, mismatched counts, unordered ticks,
invalid numeric values, overflow and nonrigid or mirrored head frames raise
`Issue.Invalid`. Axes must have unit squared lengths and pairwise zero dot
products within 0.000001. The caller owns point order and target accuracy.

## Reproduce the regression

Run `make atelier-test`. The original three-vertex mask in
`blood/atelier/face_tests.blood` samples ticks 0, 5, 10, 15 and 20 in metres
with a 0.001 m limit and no random inputs. The head turns and translates.
The lip has four weights. Half of a 20 mm jaw opening gives the intended
10 mm lip motion at tick 5. Removing its target exposes that full residual.

With the target restored, an unwanted 10% influence from the trim pulls the
idle lip by 2 mm at tick 15 and 4 mm at tick 20. Expect 2 failures in 15
point samples, first at 15, worst at `lip` on tick 20. The corrected points
pass. Separate assertions cover expression errors, ties and malformed input.

## Isolate parent influence

The same mask also turns 0°, 10° and 20° about the head’s local Y axis at
ticks 0, 10 and 20. The neck stays still and the face stays neutral. With
all three points bound to the head, all nine samples should pass. Change
only the lip to 50% head and 50% neck. Both bindings coincide at rest.
The 1 mm limit is first exceeded at tick 10. At tick 20 the lip misses by
half the chord of its 90 mm turning radius, or 90 × sin(10°) ≈ 15.628 mm.

## Check paired controls

Call `face_sync(samples, limit)?` independently for each pair expected to
move together. Each `FaceControlPair` holds a shared `tick` and two finite
scalar values, `left` and `right`, in matching units. Sample both sides at
the same instant. The check compares their absolute difference directly.
Use only intervals where symmetry is intended.

`FaceSyncReport` counts `checked` and `failed` pairs. If `pass` is false,
`first_tick` marks the first gap strictly above the limit. `worst_gap` and
`tick` give the maximum gap and its earliest occurrence. Empty input,
repeated or decreasing ticks, negative or nonfinite limits and nonfinite
gaps raise `Issue.Invalid`.

The blink test uses 0, 0.25, 1, 0.25, 0 on ticks 8–12. Matching sides pass
at zero tolerance. Delaying the right side one tick gives four failures
at a limit of 0.125, first at tick 9. The worst gap of 0.75 occurs at
ticks 10 and 11, so the report keeps tick 10.

## Isolate joint leakage during an expression

Use `face_pair("head", marks, frames, limit)?` when the expression changes
every frame. Choose landmarks intended to move only with the head and
expression controls. Avoid points that should follow a separate jaw joint.
For each `FacePoint`, record a unique name and its one to four positive
joint weights, normalized to sum to one.

Evaluate each tick twice with identical input geometry and facial controls.
Disable secondary motion and body correctives in both passes. Put the
ordinary world positions in `FacePair.posed`. For `locked`, replace every
palette entry with the same head skin matrix and evaluate again. Include
the rigid world pose of the head in `head` and supply both point lists in
landmark order. Use the same renderer for both passes to check that path.

The returned `drift` compares the two sets of positions in head space.
Inspect `neighbor` and `amount` for the strongest non-head influence on the
worst point. Several influences may contribute. A fault shared by both
passes can cancel, so keep independent expression targets for those checks.

## Compare eyelids with different travel

Measure open and closed upper lid heights in head space for each eye.
Pass two `LidTravel` values and a sequence of `LidHeights` to
`blink_sync(left, right, frames, 0.05)?`. This allows five percentage
points of difference in closure. Each side uses its own signed travel.
Overshoot remains visible. Set `wink` only for intentionally asymmetric
frames. A take must contain at least one ordinary frame.

Run `make facecheck-test` to reproduce the [paired regressions](../blood/atelier/face_pair_tests.blood).
The public fixture turns a head with a moving chin. Restoring the chin's
weights to the head removes 15.628 mm of drift. The eyelid fixture corrects
a half-travel delay while keeping an authored wink. Use [facecheck pair and blink](facecheck.md) to replay the same checks
from JSON without linking a renderer.
