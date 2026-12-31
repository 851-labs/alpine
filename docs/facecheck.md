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
checks the exit codes for both fixtures and malformed stdin. The final
standalone command above intentionally exits 1.

## One version 1 object per file or stdin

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
