# Check evaluated face vertices from JSON

Export a short take from an existing host. The offline checker calls
[FaceTake.check](face.md) on supplied positions. It needs no renderer,
rig files or Blood code in the host. Record each evaluation stage separately.

```sh
make facecheck-test
make facecheck
tool=build/facecheck/facecheck
"$tool" check examples/facecheck/turn.json
"$tool" check - < examples/facecheck/drift.json
```

Use Blood 0.0.25. `make facecheck-build` builds only the tool. `make facecheck`
checks exit codes for all six fixtures and malformed stdin. The final
standalone command above intentionally exits 1.

## Check a version 1 take against explicit targets

Start with [turn.json](../examples/facecheck/turn.json). All coordinate
buffers are flat XYZ triples. Use one length unit throughout and remove
instance scale before exporting.

- Set `version` to 1 and `limit` to the maximum allowed distance.
- Give each tracked vertex a unique stable string in `names`. Supply
  independent head-local rest positions in `neutral`. Keep this vertex
  order in every buffer.
- For each entry in `samples`, supply a strictly increasing unsigned `tick`.
  The 12 numbers in `head` are the origin, then the X, Y and Z basis
  columns of the rigid head-to-scene transform. Use a right-handed
  orthonormal basis. Export evaluated `points` in the same frame as the origin.
- Omit `target` or use an empty array for neutral. For a blink, jaw pose
  or expression, give all absolute head-local target positions for that
  tick, including neutral positions for unaffected vertices. A target
  never carries forward. Unknown fields are errors, including `targets`.

## Read the result

Exit 0 passes. Exit 1 means a residual exceeded the limit. Both write one
JSON object to stdout with `pass`, point-sample counts `checked` and `failed`,
`first_tick` (null on success), and the largest residual's `point`, `tick`
and distance `worst`. Exit 2 indicates invalid input, usage or I/O and
writes a diagnostic to stderr. Stdin is limited to 64 MiB.

The fixture uses millimetres and a 1 mm limit. At tick 7 the head turns
90 degrees and translates. The lip lowers 6 mm as intended. All eight
point samples pass. In [drift.json](../examples/facecheck/drift.json) the
lip remains 2 mm low at tick 11 and 5 mm low at tick 14. Expect two failures,
`first_tick` 11 and `worst` 5 at `lip`, tick 14.

A clean capture covers only the supplied points and stage. If a visible
artifact persists, compare the same ticks at the next available stage.

## Compare two evaluations from a renderer

Use a pair when expressions vary and the landmarks should follow the head.
For each tick run the same deformation stage with identical face controls
and disable secondary motion and body correctives. Export the usual positions
in `points`. Repeat with every palette entry replaced by the head skin matrix
and export those positions in `locked`. Both arrays are in scene space.
Supply the same rigid `head` transform as for `check`.

```sh
build/facecheck/facecheck pair examples/facecheck/pair.json
```

[The fixture](../examples/facecheck/pair.json) contains a deliberate
weight leak and exits 1. Its `head_joint` names the expected joint.
Write one list of positive `bone` and `amount` weights per entry of `names`.
Include at most four influences per point, with a total of one.
The output puts the usual point report in `drift`. Look for the chin at
tick 20, about 15.628 mm from the reference. The largest non-head influence
at that point is `neighbor` collar with `amount` 0.5. Retest a corrected
binding using new evaluated points. Editing the weights in a recorded file
only changes attribution.

## Compare two eyelids

```sh
build/facecheck/facecheck blink - < examples/facecheck/blink.json
```

Supply `open` and `closed` as pairs of head-local heights in left, right
order. Each sample supplies both heights at one tick. An explicit
`"wink": true` exempts that sample from symmetry checks. The limit is
a fraction of each lid's own travel. The [fixture](../examples/facecheck/blink.json)
checks three ticks and passes. Delaying the right lid by keeping its
height at 17 on tick 2 produces `worst_gap` 0.5 and exit 1. The output
includes counts, first failure and the tick of the largest gap.

All three commands accept a path or `-` and use the same exit codes.
Only export points and weights you need for a particular comparison.
[How the checks work](face.md) describes their limits.

## Follow a painted landmark

Use [facecheck iris](iris.md) to compare the head-space location of a paint
coordinate against its intended position. Provide evaluated points and
effective UVs for each tick. A fixed landmark can drift even when both lids
move together.
