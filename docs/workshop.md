# Workshop · three authors, one opening

Run `make -j3 workshop-draft` with Blood 0.0.25, Bash and GNU Make 4.3+.
Open `build/workshop/draft.ppm` (480 × 270). The first build compiles one
headless tool. Change a part and repeat the command to see the combined
result. Run `make workshop-check` for JSON without spending time on pixels.

| Owner | Blood recipe | Try this in [parts](../examples/workshop/parts) |
| --- | --- | --- |
| Shell | [shell.blood](../examples/workshop/shell.blood) | Change `snow_mm` to 385 in `shell.part.json` |
| Glazing and casing | [window.blood](../examples/workshop/window.blood) | Change `sill_projection_mm` to 465 in `window.part.json` |
| Finishes | [finishes.blood](../examples/workshop/finishes.blood) | Change the trim's `base_srgb` to `{"x":175,"y":57,"z":40}` in `finishes.part.json` |

Each recipe writes a separate JSON `.kit` under the output directory. The build
compares the recipe input with its last baked copy, so two saves in the same
second work even on coarse filesystems. A data edit runs just that recipe and
the combined preview. A Blood code change still recompiles the tool. Build shared dependencies once before starting concurrent
jobs. In separate checkouts use separate `OUT` directories. In one checkout,
give each process its own input copy and preview directory. After the initial
`make workshop-draft`, run these commands from the repository root.

```sh
mkdir -p build/trim
cp examples/workshop/parts/*.part.json build/trim/
make workshop-draft workshop_dir=build/trim workshop_inputs=build/trim workshop=build/workshop/workshop
```

To integrate a proposed trim with an existing shell and window, pass the three
outputs directly to the tool. Every part can come from a different author.
Use the same tool revision for all parts.

```sh
tool=build/workshop/workshop
"$tool" preview build/trim/joint.ppm 48 960 build/trim/finishes.kit build/workshop/window.kit build/workshop/shell.kit
```

## Reuse the assembly checks

The [kit package](../blood/kit) has no dependency on the example. Use
`kit.Part{owner:"floor.part.json"}` for each source and add solids with
`kit.block(id,finish,x0,y0,z0,x1,y1,z1)`. Coordinates are integer millimetres
from minimum to maximum, Y up, within ±10 km. Supply named [finish.Design](nook.md)
values in a material part. Names must be unique within each category.
`kit.assemble(parts)?` resolves names in owner order. It rejects missing
finishes, duplicate claims, invalid bounds and every positive-volume overlap.

Require a flush joint by pushing `kit.touch("wall.below","window.base","y")`
into the window part's contacts. The upper Y face of the first block must
touch the lower Y face of the second over positive area. Edge-only contact
fails. Deliberate clearance elsewhere is allowed. Only declared contacts
get gap checks. See [WindowStyle](../blood/kit/window.blood) for instancing
the same recessed frame on front and side walls with separate prefixes.

Try changing `sill_mm` from 800 to 799 in the shell while leaving the window
alone. The draft command exits unsuccessfully, names both parts and reports
a 1 mm gap on Y. At 801 it reports the dimensions of the intersection.
Validation happens before writing the preview. Restore 800 when finished.

## Review the light and fit

Run `make workshop` for the corner and sill at 1152 × 648, or
`make workshop-capture` for a four-second camera and light sweep in
`build/workshop/workshop.mp4` (FFmpeg with libx264).
The [preview](../examples/workshop/preview.blood) traces the validated boxes
in metres via `kit.scene`. Moving the sill moves its cast shadow. Ambient
contact shading estimates proximity to protruding geometry. Rounded edge
normals only affect shading. Workshop uses axis-aligned boxes. For pitched or shaped surfaces see
[the prism and strip examples](eaves.md).
The room behind the panes reuses [Nook](nook.md)'s layered interior. The
glass, sky reflections and lamp spill are approximations.

Run `make workshop-test` for Blood regressions. With the supplied fixtures,
run `make -j3 workshop-proof` for a disposable edit under `TMPDIR`. It compares
pixels in reversed assembly order and deliberately matches each edited file's
timestamp to the cached part. Each edit must change the image and leave the
other two parts' contents, file identities and write times unchanged. It then
injects both faults and compares the last good preview byte for byte.

On one Linux AMD EPYC 7543 host the example assembled 201 solids and checked
76 contacts. With a CPU capture running concurrently, median warm edit to
480 × 270 draft was 516 ms for roof snow, 507 ms for sill projection and
476 ms for trim color. These are seven alternating saves per input on a
network volume, timed from writing the JSON through Make, validation and PPM
output. The initial release build in a single-CPU Linux guest took about
a minute including startup. The proof has no timing threshold.
