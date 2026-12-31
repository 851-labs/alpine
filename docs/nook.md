# Nook · inspect a finish at building scale

Use Blood 0.0.25, GNU Make 4.3+ and Bash. From the checkout run
`make nook` to check four finishes and render a timber reading room
from the same camera with the light coming from either side. Open
`build/nook/left.ppm` and `right.ppm`. The long wall is 4.79 m wide.
The front opening has 2.52 m of flat glazing interrupted by mullions.
The shelves, lamp and vase sit behind it at different depths.

Run `make nook-capture` for a four-second CPU camera and light sweep
in `build/nook/nook.mp4` (FFmpeg with libx264). Ticks 0 and 48 share
the camera pose. Inspect the other angles to see the furnishings move
behind the window frame. The sample traces straight rays through thin
glass with a Fresnel reflection of the surroundings. Lighting, room
layers, shadows and snow buildup are stylized approximations. There is
no simulated pane thickness or interior light transport.

## Check the files going into a renderer

Run `make nook-transfer` to bake and verify the wood inputs. To check
already exported maps without modifying them, use `make transfer-build`
and point the tool at your files in base, normal, ORM order.

```sh
build/transfer/transfer examples/nook/parts/wood.part.json 512 \
    build/nook/wood-base.ppm build/nook/wood-normal.ppm build/nook/wood-orm.ppm
```

The [Blood tool](../blood/transfer/measure.blood) checks the exact Nook P6
format, rebakes each channel in memory and compares every byte. A mismatch
reports the file and first differing texel, row and channel, all zero-based
in file order. Run it before texture conversion, compression or mip generation.
A different bake revision or rounding path can fail a byte comparison.

The JSON measures level zero. For tinted paint, decode base RGB from sRGB
into linear light and divide by `mean_linear` per channel before multiplying
by the desired linear paint color. Use a factor of one for a channel whose
mean is zero. This preserves the mean paint color before lighting and
clipping. For the author's original color use the decoded base directly.

Keep normal and ORM samples linear. Decode the normal as twice RGB minus
one and normalize in the tangent frame. The slope fields give peak absolute
X/Z and Y/Z. Take the arctangent to obtain a tilt angle. Even a flat normal
has a small residual when encoded in unsigned bytes. Roughness spans the
reported range in ORM green. The 512-pixel wood repeat has 256 texels per
metre. Transmission and IOR come from the design. This check does not
measure shader response, sampling at distance or support for transparency.

## Edit one finish

```sh
make nook-wood
tool=build/nook/nook
part=examples/nook/parts/wood.part.json
"$tool" panel "$part" build/nook/trial.ppm
"$tool" check "$part" 0.0002 0.10 0.008
```

Open `wood-panel.ppm` for a continuous 6 × 2.5 m view at 5 mm/pixel.
Try changing `contrast` on a copy. The panel has no board joints or random
per-board color changes to obscure a problem. On the building, individual
timbers start at different offsets within the same pattern. The long
grain axis follows each board.

Each [part](../examples/nook/parts) owns its maps and panel. Use
`make -j2 nook-snow nook-metal` for independent work. Use a separate
`OUT` per build when editing the same part. Neither workflow changes
[Glint](glint.md). Use `make nook-build` for the CLI alone,
`make nook-test` for Blood tests and `make nook-check` for all four
sets of tolerances without rendering.

## Judge the repeats

Run `make nook-compare`. It produces the new panels and the one-metre
Glint crops tiled across the same area, using the original procedural
functions before 8-bit quantization. Compare `wood-crop.ppm` with
`wood-panel.ppm` and `snow-crop.ppm` with `snow-panel.ppm`. This command
expects both original crops to fail the repeat checks. Those crops were
designed as individual samples.

`check` prints one JSON report. Its last three arguments are inclusive
limits for the following tests.

- **Seam** compares 32 pairs just inside each pair of opposite edges.
  It takes the largest absolute linear base channel or roughness change,
  or the distance between the two unit normals. Sampling exactly at
  0 and 1 would hide a discontinuity behind the wrap.
- **Grain** measures the population standard deviation of linear base
  luminance divided by its mean at 256 staggered points. Black gives zero.
  The value describes contrast, independent of the key light.
- **Sparkle** tracks 64 sites under a fixed highlight across six frames.
  The patch moves a quarter pixel per frame at 64 pixels per metre.
  The score is the RMS frame-to-frame change in luminance compressed
  with `Y/(1+Y)`. This probe isolates detail under motion. Also inspect
  the actual camera sweep for reflections, silhouettes and shadow edges.

Exit 0 means all three limits passed, 1 a failed measurement and 2 a
bad design or argument. For the supplied wood, a repeated Glint crop scored 0.517 at the seam,
31.7% relative grain contrast and 0.01098 motion RMS. The new timber
scored 0.0000022 or less, 6.2% and 0.00083. Snow grain contrast fell
from 10.8% to 1.6%. These comparisons include changes in repeat size,
pattern, surface color, relief and roughness. The checks apply to the
procedural material before map export.

Two single-material edits reproduce separate failures on copies. Set
wood `contrast` to 0.68 with the example limits. Grain fails at 16.9%,
while seam and sparkle pass. Set snow `roughness` to 0.21 and `relief`
to 0.86. Run `check` with limits `0.0002 0.04 0.002`. Sparkle fails at
0.0225, while contrast and seams pass.

The tests are sampled, so review broad repeated
motifs and verify actual texture filtering in the target renderer.

## Use the Blood API

Add [finish](../blood/finish) with its [surface](../blood/surface) and
[atelier](../blood/atelier) dependencies. `finish.read(path)?` returns
a validated `Design`. Call `design.tile()?` once and sample with
`tile.sample(x,y,footprint)` in metres. The result is a `surface.Sample`
in the tangent frame with +Z facing outwards. Rotate the normal into
the lighting basis before calling `surface.shade`. Use
`finish.audit(tile,max_seam,max_grain,max_sparkle)?` for a report.
`finish.crop(material)` wraps a Glint crop for comparison.

`repeat_m` is the side of one square tile, 0.25–8 metres. `contrast`
controls tint and roughness variation and `relief` controls normal strength,
each 0–1. The `timber`, `satin` and `powder` patterns interpolate periodic
lattices and fade fine detail at a distance. `solid` has no grain.
Base color and lighting fields follow the [Glint conventions](glint.md).

## Transfer maps

Run `make nook-maps` for the twelve 512×512 P6 files under `build/nook`.
For a custom size use `"$tool" bake "$part" normal 1024 build/nook/hi.ppm`.
Use one UV span per `repeat_m`, wrap addressing on both axes and filtered
mipmaps. Texel centres sit half a texel inside the boundary. Duplicating
the last texel would change the period.

- Wood and snow repeat every 2 m. Metal and glass repeat every 1 m.
- `NAME-base.ppm` uses sRGB. The +Y tangent `NAME-normal.ppm` and
  `NAME-orm.ppm` are linear. ORM holds constant 255, roughness and metallic.
- Transmission and IOR are separate material settings. The glass uses
  0.94 transmission and 1.49 IOR. Map export alone cannot configure glass.
  Verify color space, wrap, normal orientation and units after import.
