# Follow a painted point through a blink

A painted feature can shift when its texture coordinates change, even while
the mesh moves correctly. Sample the same paint coordinate on each evaluated
frame. Keep another marker on a steady part of the surface as a control.

## Check a small patch from JSON

```sh
make facecheck-test facecheck
tool=build/facecheck/facecheck
"$tool" iris examples/facecheck/iris.json
"$tool" iris - < examples/facecheck/slide.json
```

The [steady](../examples/facecheck/iris.json) and
[sliding](../examples/facecheck/slide.json) examples have identical positions.
The top vertex moves from Y = 8 mm to 4 mm and back. In the steady version
its V coordinate changes from 1 to 0.5 at tick 1. Leaving it at 1 moves
the painted center down by 1 mm. The 0.5 mm limit catches the error. The
last command intentionally exits 1.

- Export version 1. Supply one small indexed patch with fixed topology.
  Use flat arrays of zero-based triangle `indices`, one UV pair in `at`,
  a head-local XYZ viewing direction in `front` and the expected
  head-local XYZ point in `neutral`. Set `limit` in the same length unit.
- For each increasing `tick` in `samples`, provide evaluated head-local
  XYZ `points` and the corresponding flat UV pairs in `uv`. Use the
  coordinates actually used for paint at that tick. Remove rigid head
  motion first. Supply an optional XYZ `target` for intentional gaze shifts.
- Export each visible paint layer separately when blending materials.
  The checker needs the evaluated coordinates. It cannot infer a procedural
  shader's mapping or texture opacity from a mesh alone.

Read the [standard point report](facecheck.md#read-the-result). Exit 0
means every covered sample was within the limit. Exit 1 reports drift.
Exit 2 marks invalid input, including missing coverage.

## Map one coordinate

Call `iris_point(paint, posed, indices, at, front)?` on a small patch.
Supply one `IrisUV{u,v}` and one posed `V` per vertex in matching order.
Use the active paint mapping for that tick. Duplicate vertices at seams.
The flat index list contains zero-based triples. Use the same coordinate
system for the query and paint vertices, without wrapping or clamping.

For each triangle containing the query, the helper uses its paint-space
barycentric weights to interpolate the posed point. Both windings and boundary
points count. With overlapping layers, the largest dot product of the point
with `front` wins. Supply a direction toward the viewer in the posed frame.
Exact ties keep the first triangle in index order. The returned `IrisHit`
contains `point`, zero-based `triangle` and projected `depth`. Normalize
the direction if depth needs to be in model units.

Zero-area paint triangles are skipped. No covering triangle raises
`Issue.Invalid`. The same error covers inconsistent array lengths, missing
or incomplete triples, invalid indices, zero front direction, nonfinite
values and arithmetic overflow. Each call scans the patch once with constant
extra storage. No rendering or per-frame benchmark integration is required.

## Paired motion regression

Run `make facecheck-test` for the [original fixture](../blood/atelier/iris_tests.blood).
Two overlapping sheets share a paint region on each side. The front sheet's
height follows 8, 4, 2, 4, 8 over ticks 0–4. The active mapping doubles
the top V coordinate on ticks 1 and 2. The lid query is (0.25, 0.5) and
the steady reference is (0.25, 0). The two lids start at different heights.

Subtract each lid's tick-zero Y from its sampled Y before passing the pairs
to [face_sync](face.md#check-paired-controls). Simultaneous switches give
zero gap. Delaying only the right switch until tick 2 gives left and right
travel of −3 and −2 at tick 1. With a limit of 0.125 the first and only
failure is tick 1, with a peak gap of 1. Both reference points stay fixed.
