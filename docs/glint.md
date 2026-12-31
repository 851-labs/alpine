# Glint · check a material from the command line

Run `make glint` with GNU Make 4.3+, Blood 0.0.25 and Bash. Open
`build/glint/gallery.ppm`. Run `make glint-capture` with FFmpeg and libx264
for a five-second 1280×720 loop at 24 fps. The camera and key light move
together on each repeat. Every frame is rendered headlessly in Blood on
the CPU. Run `make glint-test` for the surface and Atelier tests.

## Change a single surface

Start with `make glint-wood` for a close view, a distance comparison and
three unlit 512×512 maps. Replace `wood` with `metal`, `glass` or `snow`
to work on another material. Outputs have separate prefixes in
`build/glint`. Run `make -j2 glint-wood glint-metal` to work in parallel.
Use `make glint-maps` for just the twelve [interchange maps](map-bake.md).

A part edit invalidates only that part's outputs. Changing the shared
shader rebuilds the tool and invalidates every requested output. Use a
distinct `OUT` for concurrent edits to the same material. For example,
`make OUT=build/look2 glint-wood` writes to `build/look2/glint`.

For manual control, build once with `make glint-build`. Each of the four files in
[parts](../examples/glint/parts) owns one material. Keep its name and
filename in sync. Change the wood grain spacing in `period_mm` and rerun
only the wood commands. Give each job its own output path.

```sh
tool=build/glint/glint
wood=examples/glint/parts/wood.part.json
"$tool" preview "$wood" build/glint/wood.ppm 20
"$tool" strip "$wood" build/glint/wood-scale.ppm
"$tool" render examples/glint/parts build/glint/group.ppm 20
```

`preview` and `strip` read only the named file. Pick a different tick
from 0 through 119 to rotate the view and move the key. Use the same
tick when comparing two edits. The strip shows a flat patch at 2 mm
per pixel and two views at 40 mm per pixel. The last two panels share
sample positions, lens directions and lighting. Only the right panel
filters details using the distant pixel footprint. Inspect for grain
that becomes broad stripes, crawling scratches and bright pinpoints.
Check transmission on the sphere, since the strip has a uniform backing.

## Gate regressions

Run `make glint-check` to check the example's four material files without
writing any images. The gallery target runs these checks before rendering.
Use the CLI for one surface at a time.

```sh
"$tool" check "$wood" 48 80 0.03
"$tool" check examples/glint/parts/metal.part.json 10 16 0.005
```

The arguments are minimum and maximum authored period in mm and maximum
filtered distant RMS. Choose limits per material. `scale_pass` compares
the declared spacing with the inclusive range. Wood bands curve around
knots, so their visible spacing varies with direction. The scale check
cannot validate a mesh's UV layout.

`near_rms`, `far_raw_rms` and `far_rms` measure the root mean square change
in compressed luminance across a quarter-pixel pan over a fixed 24×24
planar patch in a highlight. Near spacing is 2 mm per pixel and far
spacing is 40 mm. The raw probe disables footprint filtering for comparison.
`shimmer_pass` uses the filtered far value. Low values indicate stability
for this probe. Review the full moving scene too. The probe does not
measure silhouette aliasing, changing visibility or another renderer's
texture sampler.

For example, the 13 mm brushed pattern in the sample gave 0.4325 raw RMS
and zero filtered RMS at 40 mm per pixel. At this distance the scratches
are smaller than a pixel. Their average slope broadens the reflection.
On a copy, changing that period to 180 mm and checking with bounds
`175 185 0.001` passes the scale gate but fails the shimmer gate at 0.0721.
A 21 mm wood edit with the example's wood bounds fails only the scale gate.

Exit 0 indicates success, 1 a limit violation and 2 an
invalid material or argument. Reports go to stdout as JSON.

## Use the shader from Blood

Depend on [surface](../blood/surface) and [atelier](../blood/atelier).
Read a part with `surface.read(path)?`, then compile the validated
parameters with `part.material()?`. To start with an existing named
non-emissive `atelier.Paint`, use `surface.painted(paint,roughness)?`.
Legacy triangle shading and the asset schema are unchanged.

| Authoring field | Interpretation |
| --- | --- |
| `version`, `name` | Version 1 and the material identifier |
| `base_srgb` | Red, green, blue in x, y, z, each 0–255 in sRGB |
| `roughness` | Perceptual roughness 0.03–1, stored as linear data |
| `metallic`, `transmission` | Weights 0–1, sum at most one |
| `ior` | Index of refraction 1–2.5 |
| `pattern` | `solid`, `wood`, `brushed` or `frost` |
| `period_mm`, `detail` | Nominal detail period 0.1–2000 mm and strength 0–1 |

`surface.sample(material,position,normal,footprint)` takes object-space
metres, a unit normal and metres per pixel. Supply the projected footprint
including foreshortening. It returns linear base color, a perturbed
normal, roughness and metallic weight. Detail fades before half a cycle
per pixel. Unresolved slopes contribute to roughness.

`surface.shade(material,sample,lighting)` evaluates GGX with correlated
Smith visibility, Schlick Fresnel and a diffuse term. Use a common basis
for normals and unit surface-to-eye and surface-to-key vectors. Supply
linear key radiance, diffuse fill, filtered reflected light and transmitted
background. The result is linear HDR. The example handles camera rays,
environment lighting, tone mapping and sRGB output.

Glint uses analytic balls, approximate stand shadows and softbox
reflections. It traces the two glass interfaces against the backdrop
using Snell's law. It omits inter-object reflections, internal bounces,
absorption by thickness and caustics. Frost is a procedural finish with
no subsurface simulation. The gallery is a look-development reference.
For external renderers, [export unlit material maps](map-bake.md) and
compare the same surface under matching light, scale and exposure.
