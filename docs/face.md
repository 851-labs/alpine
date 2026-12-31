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
