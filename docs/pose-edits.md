# Correct individual motion ticks

Call `Track.correct_poses(edits, max_new_keys)` with complete local poses.
Each `Key` replaces both the turn in degrees and the offset at its tick.
Omitted vectors default to zero. To change just one component, start from
the sampled pose.

```blood
let plant=ankle.sample(4)
plant.offset.y=0.0
let lift=ankle.sample(6)
lift.offset.y=5.0
let corrected=ankle.correct_poses([plant,lift],4)?
```

For an ankle keyed at 2, 7, 11 and 15, both edits share the gap from 2 to
7. The result adds keys at 3 through 6. Ticks 3 and 5 retain their original
poses. Reversing the edits gives the same track. Applying them separately
also works with a budget of four new keys on the first call and zero on
the second.

As with [sampled insertion](key-edit.md), splitting a smoothstep interval
can change neighboring samples. The operation fills each affected interval
once using its original endpoints. Correcting an existing key at 7 alone
therefore adds four keys before it and three after it. The interval from
11 to 15 stays sparse. The guarantee covers integer ticks, including the
holds before and after the keyed range.

The input stays unchanged. An empty batch returns an equivalent validated
track. Malformed key order, an empty track, duplicate targets, ticks at or
outside the first and last keys, and growth beyond the total budget raise
`Issue.Invalid`. The budget counts new keys across the entire call and is
checked before sampling. A one-key track has no eligible target.

The [ankle tests](../blood/atelier/pose_edits_tests.blood) compare every
turn and offset component at ticks 0 through 18 and check that rejected
batches preserve the source. Run `make atelier-test` to repeat them.
