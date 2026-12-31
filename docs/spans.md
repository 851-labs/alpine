# Suggest plant windows for Footing

Call `stance.suggest_plants` once per foot on a sampled clip. Review each
inclusive `PlantSpan` against the motion before authoring [Footing](footing.md)
markers. The helper only returns hints. It leaves poses, modes and targets
untouched.

For a 60 Hz clip, start with three consecutive samples and tune the limits
to the rig and surface. Double the sample count at 120 Hz for similar timing.

```blood
let limits=stance.SpanLimits{enter_m:0.006,hold_m:0.012,
    enter_mps:0.1,hold_mps:0.2,min_ticks:3}
let hints=stance.suggest_plants(samples,limits)?
```

Supply a `Vec<stance.SoleSample>` in strictly increasing tick order.

- Measure signed `heel_m` and `toe_m` along the support normal from the
  surface to the evaluated sole markers. Both lift and penetration count
  toward the absolute clearance limit.
- For `heel_speed_mps` and `toe_speed_mps`, track each marker separately
  in support space. Project its displacement onto the tangent plane and
  divide the length by elapsed seconds. Include root travel once. Omit
  ticks with unknown speed and restart sampling when changing supports.
- Use finite numbers, nonnegative speeds and limits, hold limits at least
  as large as entry limits, and `min_ticks` of at least two.

Either marker can start a run by meeting both entry limits. Either can
sustain it under the looser hold limits, allowing heel-to-toe transfer.
A missing tick or failure of both markers ends the run. Short runs drop
out. Confirmed windows retain the first qualifying tick through the last
held tick, including at clip end.

In the [motion regression](../blood/stance/span_tests.blood), the run
plants on ticks 2–5. The jump touches down at 9 but skids until the stable
window at 11–13. Inspect that skid separately. Keep deliberate slides
marked `slide` and retain authored plants through unintended drift so
Footing can report it. For a rolling plant, choose the marker and carry
the touchdown anchor as described in [Footing](footing.md#allow-the-sole-to-roll).
