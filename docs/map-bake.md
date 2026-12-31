# Glint material maps

Run `make glint-build` and use `build/glint/glint bake PART.json CHANNEL SIZE OUT.ppm` headlessly once per map.
Use the same material and size for all three to keep texels aligned.

```sh
build/glint/glint bake PART.json base   1024 base.ppm
build/glint/glint bake PART.json normal 1024 normal.ppm
build/glint/glint bake PART.json orm    1024 orm.ppm
```

Each file is a square binary PPM (P6, maximum value 255) with three
8-bit bytes per pixel. Choose the import color space by channel.

| Channel | Import as | RGB contents |
| --- | --- | --- |
| `base` | sRGB | Unlit albedo converted from linear RGB |
| `normal` | Linear data | Tangent-space XYZ, +Y green, flat surface (128, 128, 255) |
| `orm` | Linear data | Occlusion fixed at 255, roughness, metallic |

Keep normal and ORM bytes unchanged during format conversion. Decode normals
as `2 * RGB / 255 - 1` and normalize. For a consumer expecting −Y green,
invert just the green byte with `255 - G`.

The crop spans one meter on each axis from −0.5 to +0.5 in world XY at
Z = 0. +X points right, +Y up and +Z toward the viewer. Rows start at the
top left. Each texel samples its center with a footprint of `1 / SIZE` meters.
This planar crop has no mesh UV projection or guarantee of seamless tiling.
It contains no lighting, computed occlusion, transmission or IOR map.
The convention is independent of any renderer or game.

`surface.bake(m, channel, size)` accepts sizes from 1 through 8192 and returns
exactly `3 * size * size` RGB bytes in row order. The CLI adds the P6 header.
Invalid channels and out-of-range sizes raise `atelier.Issue` before allocation.
