# Make a motion tick editable

Use `Track.insert_sampled_key(tick, max_new_keys)` in Blood to prepare a
one-frame correction. It returns a new track with the original motion at
every integer tick. The input stays available for comparison or undo.

For several complete pose changes at once, [correct a batch of ticks](pose-edits.md).

For a wrist keyed at 2, 6, 11 and 15, two editors can request ticks 4 and 9.
Apply both requests to the joint owner's track in either order.

```blood
let early=wrist.insert_sampled_key(4,3)?
let ready=early.insert_sampled_key(9,4)?
```

The first request adds ticks 3 through 5. The second adds 7 through 10.
The gap from 11 to 15 stays sparse. Locate each key by tick after combining
edits because indices can shift. Changing the new pose at 4 now affects
only tick 4. For two requests in the same gap, bake once and edit both
keys in that result.

## Why fill the gap?

Atelier eases each interval with `t*t*(3-2*t)`. A turn from 0 to 32 degrees
over ticks 2 through 6 reaches 5 degrees at tick 3. Adding only the sampled
midpoint at tick 4 would restart the easing and give 8 degrees at tick 3.
The operation calls `Track.sample` on the original bounding pair for every
interior tick. This preserves integer playback even for uneven intervals.
It makes no guarantee about subframe curves in other tools.

The cost is one new key per interior tick, including the requested tick.
Set the limit per call to bound expansion. The operation checks the whole
[track](tracks.md) first. Empty, repeated or descending keys, occupied
ticks, requests outside the keyed range and over-budget edits fail with
`Issue.Invalid`. A single-key hold has no interior tick.

The [wrist fixtures](../blood/atelier/sample_keys_tests.blood) compare
turn and offset at ticks 0 through 17, compare both edit orders and check
rejected edits against the saved input. Run them with
`make OUT=build/motion atelier-test`.
