# Eaves · fit a pitched roof, braces and sculpted snow

Run `make -j3 eaves-draft` to see the assembled chalet in
`build/eaves/draft.ppm`. Use Blood 0.0.25, Bash and GNU Make 4.3+.
Run `make eaves-check` for counts or the first fit error, `make eaves`
for two full-size views and `make eaves-capture` for a three-second
camera move in `build/eaves/eaves.mp4` (FFmpeg with libx264).

## Edit one layer

Give each contributor one of the [recipe inputs](../examples/eaves/parts).
Change the file, save and run `make -j3 eaves-draft` again.

| Edit | What to look for | Rebuilt parts |
| --- | --- | --- |
| In `roof.part.json`, change `rise_mm` from 216 to 264 | The ridge rises and snow stays seated | Roof and snow |
| In `snow.part.json`, change `depth_mm` from 236 to 340 | Thicker cover above the same roof | Snow |
| Change an `edge_mm` value between 0 and 130 | A local dip in the front edge | Snow |
| In `shell.part.json`, set `brace_drop_mm` to 825 | Both braces steepen with the same beam seats | Shell |
| In `shell.part.json`, set `offset_mm` to 1 | An open joint on the left brace. Restore 0 | Shell |
| In `snow.part.json`, set `lift_mm` to −1 | Snow cuts through the cap. Restore 0 | Snow |

Rise is per 400 mm of run. Multiples of four keep this roof's quarter
steps on the millimetre grid. The 27 edge drops span −2600 to +2600 mm
at 200 mm intervals. The skirt and blanket meet on a vertical face. Both
are made of real solids. The piecewise linear shape can be edited without
a mesh editor.

The [shell](../examples/eaves/shell.blood), [roof](../examples/eaves/roof.blood)
and [snow](../examples/eaves/snow.blood) produce separate JSON `.kit` files.
The default finishes come from [Workshop](workshop.md). Set `eaves_palette`
to a private copy when changing colors. Recipe code edits recompile the
tool. Data edits compare the actual input bytes even when timestamps tie.

For concurrent experiments share the built tool and give each worker an
input and output directory. From a checkout after the first draft, run

```sh
mkdir -p build/pitch
cp examples/eaves/parts/*.part.json build/pitch/
make -j3 eaves-draft eaves=build/eaves/eaves eaves_inputs=build/pitch eaves_dir=build/pitch
```

To try a proposed shell with someone else's roof, pass the files directly.
The owner names determine assembly order. Use one tool revision.

```sh
build/eaves/eaves preview build/pitch/assembled.ppm 0 480 \
  build/eaves/shell.kit build/pitch/roof.kit build/pitch/snow.kit build/eaves/finishes.kit
```

## Reuse the geometry

The [kit package](../blood/kit) accepts integer millimetres. A prism uses
a strictly convex counterclockwise profile and a positive extrusion length.
For example, cut a brace in XY and extrude it 140 mm along Z.

```blood
let brace=kit.prism("left","oak","z",0,140,[
    kit.uv(-1670,1950),kit.uv(-1160,2460),
    kit.uv(-1330,2460),kit.uv(-1670,2120)])
brace.grain="slope"
part.blocks.push(move brace)
part.contacts.push(kit.mate("post","left"))
part.contacts.push(kit.mate("left","beam"))
```

For repeated knee braces, `kit.brace("left","oak","z",0,140,kit.uv(-1670,2460),510,510,170)?`
produces the same piece. Pass the post and beam corner, signed horizontal
run, vertical drop and beam seat width. A negative run mirrors the cut.
The heel is rounded to the nearest millimetre and must still have area.

Use `z` for an XY profile, `x` for ZY or `y` for XZ. Grain set to
`slope` follows the first profile edge. Name each finish once. Run
`kit.assemble(parts)?` before creating a scene. Profiles allow 3–64
vertices with no collinear turns. Each edge component is limited to
200,000 mm within the existing ±10 km world so the integer projections fit
in signed 64 bits. A prism has straight sides along one of the three
extrusion axes. For a changing silhouette, [kit.strip](../blood/kit/strip.blood)
takes increasing U stations with a lower and upper V, creates a convex
span between each pair and requests a shared face at every splice.

### Check actual cuts

`kit.touch` keeps the directed box joint contract. Use `kit.mate` to
require positive shared face area at any slope. After the bounding-box
check, [kit](../blood/kit/profile.blood) projects the solids onto each face
normal and each nonzero cross product of edge directions. Sign tests use
integers. Overlapping boxes can contain disjoint braces. Touching at only
a corner or along a line fails a requested joint. A reported gap is the
distance on the first separating axis found. It may differ from the
shortest distance between two arbitrary solids. An unrequested clearance
is allowed. There is no automatic fit adjustment or load calculation.

Camera and shadow rays clip against the actual planes. Contact shading
approximates how far neighboring geometry protrudes. It does not change
the fit verdict. The glass and interior still use Workshop's stylized
preview. For a separate renderer comparison see [Pane](pane.md).

Run `make eaves-test` for geometry and lighting regressions. With the
supplied recipes, `make -j3 eaves-proof` checks identical pixels after
reversing input order, then checks changed pixels and the contents, file
identities and write times of unrelated parts. It forces timestamp ties,
tests positive and negative offsets at both the brace and snow contacts
and confirms rejected edits preserve the last good draft. Its scratch
directory lives under `TMPDIR` and is removed on exit.

## Local measurement

On Linux with an AMD EPYC 7543 and a network volume, seven alternating
edits per input gave median save-to-draft times of 553 ms for snow depth,
609 ms for the brace drop and 678 ms for pitch. Each includes the JSON
write, Make with two jobs, compiling changed parts with the warm tool,
146-solid assembly, 170 joint checks and a 480 × 270 PPM. A separate
build was running on one CPU. The initial release build in a single-CPU
Linux guest took about a minute including startup. No timing threshold
is part of the correctness check.
