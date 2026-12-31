# Piper and the moving band

A fox scout wears a rigid luminous band around a flexible tail. The opening is part of the mesh. A whole-object bounding box overlaps the fur even when the two surfaces clear each other.

![Piper with the band fitted](piper.png)

## Reproduce the proof

Use Blood 0.0.25, Bash and GNU Make. No display is required. See [checking skin weights](validation.md) for per-file diagnostics before rendering.

```sh
make -j2 piper
build/atelier/atelier measure build/piper/piper.json 97
build/atelier/atelier preview build/piper/piper.json build/piper/check.ppm 32 20 8.25
make piper-capture   # optional PNG and MP4 via FFmpeg
```

[The tail](../examples/piper/tail/main.blood) and [band](../examples/piper/band/main.blood) are separate Blood packages. Each writes a distinct part. Contributors edit the [rig, costume, palette, gear attachment, motion and checks](../examples/piper/parts) independently. Composition resolves names across all three directories. Use a different `OUT` for concurrent Make invocations and separate paths for each agent's generated files.

The [proof](../examples/piper/proof/main.blood) reconstructs an earlier failed animation in memory. It requires a band intersection at tick 29 and a skull intersection at tick 49. The fix changes the weight distribution near the band and the curl in the motion track. The new model must meet the same clearance limits. The test also tries an open seam, a jump in position and five invalid weight sets.

The last JSON line includes five full scan times and seven edit times in microseconds. Each scan rebinds the probed meshes and evaluates 97 poses in an already running process. Each edit starts before writing the band joint file and includes two new CLI processes, full composition and rendering a 720×640 PPM. Compilation, image encoding and assertions are outside those times. The proof alternates between two visible fits, checks stable pixels and verifies metadata for the baked reference and generated fur. It uses private scratch under `TMPDIR`. Both timings depend on hardware and storage.

## Bind and animate

Version 1 parts keep the [existing contract](beacon.md). Declare `"version":2` in parts using rotated bind frames, explicit weights or probes. Composition takes the highest version. Older readers reject the resulting version 2 file.

A joint's optional `rest` is its local bind rotation in degrees. Compose local translation and rest rotation before the sampled local rotation. No scale or shear is allowed in the bind skeleton. Place a uniformly scaled actor in a scene after pose sampling.

In a `triangles` mesh, vertex coordinates plus the mesh offset are relative to `joint` in the bind pose. Provide one to four distinct positive named weights per vertex. Every vertex in an explicitly weighted mesh must have weights. Omit `second` and keep `blend` zero. Sums must be within 0.000001 of one and are normalized at binding.

```json
{"p":{"x":0.8,"y":0.1,"z":0.05},"weights":[
  {"bone":"tail.0","amount":0.05},{"bone":"tail.1","amount":0.2},
  {"bone":"tail.2","amount":0.65},{"bone":"tail.3","amount":0.1}
]}
```

For repeated sampling, validate the asset, compute `bind = asset.pose(0,true)`, then call `asset.bind_mesh(mesh,bind)`. The resulting `Binding` holds the rest point in each influencing joint's local space and the resolved joint indices. Call `binding.points(frame)` with poses from the same skeleton in the same order. Rebind after changing geometry, weights or the rest skeleton. The higher-level `Asset.triangles` and `Buffer.actor` also support the new format. The low-level two-joint `Mesh.emit` is for legacy geometry.

## Measure a clip

Declare a named `probes` array in an independently owned part. See [all eight checks](../examples/piper/parts/checks.part.json). Ranges are inclusive. Lengths are in scene units, meters for Piper.

| Kind | Limit | Reported elements |
| --- | --- | --- |
| `clearance` | Minimum distance between the two mesh surfaces | Triangle pair |
| `contact` | Maximum allowed nearest surface gap | Triangle pair |
| `seam` | Maximum separation of corresponding vertices in two ranges given by `start`, `other_start` and `length` | Vertex pair |
| `step` | Maximum distance traveled by one vertex between consecutive ticks, including root movement | Same vertex in both frames |
| `stretch` | Maximum absolute change in edge length divided by its rest length | Edge endpoints |
| `area` | Minimum triangle area divided by its rest area | Triangle index |

`measure SOURCE COUNT` reports every check as JSON, including sample count, pass flag, worst tick, zero-based elements and world points. Violations exit nonzero after emitting the report. `audit` enforces probes in addition to the original bounds tests. For a probe-only part use `measure` to inspect the numerical results. Run checks explicitly after composition and before distributing data. A preview can render a failing pose.

The [distance code](../blood/atelier/distance.blood) tests edge crossings, vertex-to-face and edge-to-edge distances. Triangle bounds only prune candidates. A zero separation can mean touch or crossing. The metric is unsigned, so a closed object fully contained inside another can have a positive gap. Tests sample integer ticks, cannot rule out between-tick collisions and do not detect arbitrary self-intersections. Area is unsigned. A reflected face with unchanged area needs a separate orientation test. Surface probes accept primitives or indexed meshes. Motion and seam probes require indexed meshes with stable vertex order.

## Inspect the worst gap

```sh
make piper-section
build/atelier/atelier section build/piper/piper.json 97 inner.wall z build/piper/section.ppm
```

The Make target captures both the original intersection and the corrected fit as `before.png` and `after.png` in the Piper build folder. The CLI writes the selected finding to stdout and renders the worst pose, a cross section through the two closest points, and an enlargement. The orange trace is the first mesh. Mint is the second. The calibrated scale bars and gap readout assume one unit is a meter. Only triangles in the named pair contribute to the section. The white material at the tip, for example, belongs to another mesh.

![The smallest gap between the tail and the inner wall of the band](section.png)

Use `section SOURCE COUNT PROBE AXIS FILE.ppm` with a clearance or contact probe. The preferred view direction is world `x`, `y`, `z` or the local X axis of a named joint. The plane rotates as needed to contain the measurement. Coplanar triangles show their edges. The pose view uses the sample camera, while both section views fit their contents independently. Rendering a failed probe succeeds so that a reviewer can see the issue. Use `measure` as the pass/fail gate.

The distance search groups contiguous triangle ranges into a balanced tree and prunes using box and plane separation bounds. It visits equal bounds and breaks ties by the earliest source triangle pair. Tests compare the hierarchy against exhaustive enumeration. Grouping spatially related faces together improves pruning. Arbitrary triangle order is legal.
