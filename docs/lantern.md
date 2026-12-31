# Lantern · play inside the building you edited

Run `make -j2 lantern` with Blood 0.0.25, GNU Make 4.3+ and Bash. The
headless player reads one file, walks around a window into a bookshop
and lights the lamp. Standard output ends with a JSON report. Run
`make lantern-play` in a truecolor terminal for keyboard control. Use
lowercase WASD to move, Q/E to turn, I/K to look up or down and F when
the lamp is within reach. R resets and X quits. The view uses 64, 96
or 128 columns depending on terminal size. The shell only sets terminal
mode and restores it on exit.

For a larger view, `make lantern-draft` writes a 480 × 270 PPM. Run
`make lantern-capture` with FFmpeg and libx264 to record a 6.5-second,
768 × 432 replay of the same player in Blood. The movie renders offline.
Keyboard play advances one fixed step per key, with repeat set by the
terminal. There is no window or GPU requirement.

## Work on one part

Edit the [six inputs](../examples/lantern/parts) and rerun `make lantern`.
For an isolated trial using the existing tool, run

```sh
mkdir -p build/visit
cp examples/lantern/parts/*.json build/visit/
make -j2 lantern lantern-draft lantern=build/lantern/lantern \
  lantern_inputs=build/visit lantern_dir=build/visit
```

| File | Example edit | Check |
| --- | --- | --- |
| window | `sill_projection_mm` 330 → 480 | Player center stops 720 mm from the wall instead of 570 mm |
| entry | `opening_mm` 1160 → 420 | The 480 mm wide body stops at the jamb. The light stays off |
| roof | `rise_mm` 216 → 264 | Roof and dependent snow change. The height probe goes from 4200 to 4435 mm |
| finishes | Change trim RGB to 184, 56, 49 | Different pixels, identical replay and contacts |
| snow | Raise `depth_mm` from 236 to 340 | The cover rises without rewriting the roof |
| shell | Move `offset_mm` from 0 to 1 | The open brace joint rejects the bake |

`make lantern-proof` compares assembly order, edited frames, the identity,
timestamps and contents of unrelated compiled layers and the last usable
building after a failed edit. `make lantern-test` covers continuous movement,
initial overlap, corners, thin glass and illumination. The defaults have
265 building solids, four outdoor snow patches and 301 declared joints.

## Load without the source directory

`make lantern-bake` publishes `build/lantern/house.json` by atomic rename.
Copy that file and the native executable built for your target. Neither
the JSON recipes nor the intermediate .kit files are needed at runtime.

```sh
cd build/lantern
./lantern check house.json
./lantern frame house.json 44 960 glass.ppm
./lantern walk house.json wwwwwwwwwwwwwwwwddq 960 custom.ppm
./lantern play house.json 64
```

Each recorded character is a 1/24-second command. A dot waits and C
(lowercase) turns left while strafing right. `walk` starts from spawn,
rejects unknown input at its tick and returns the final state. `frame`
samples the built-in tape at tick 0–156. `check` compares camera rays to
swept collision at the roof and sill and verifies whether the recorded
approach fits through the doorway. A deliberately blocked route is a valid
measurement. Require `player.lit` to pass the game.

## Use in another game

Call [kit.bake](../blood/kit/asset.blood) with independently owned
`kit.Part` values. The version 1 JSON object has a `model` with ordered
`blocks`, `contacts` and `finishes`. Each block carries its name, material
slot, `lo` and `hi` corners, optional extrusion axis and convex profile,
grain, tint and emission. The same solid is visible and collidable, glass
included. See [profiles and joints](eaves.md) for the cuts. Local model
coordinates are integer millimetres, +Y up and +Z toward the street.
This example's walkable floor is at Y = 150 mm. Apply the same placement
to both queries when placing the model in a larger world.

```blood
let model=kit.unpack(text,"shop")?
let scene=kit.scene(model)?
let index=model.index("pane.sill")?
let contact=scene.sweep(center,half_extent,displacement)
let result=scene.slide(center,half_extent,displacement)
```

Queries use metres. A hit index addresses both `scene.solids` and
`model.blocks`. `sweep` accepts nonnegative axis-aligned half extents and
returns the entering normal and fraction of the displacement. Starting
strictly inside a solid reports `inside` with no normal. Resolve that
spawn before walking. `slide` clips against up to four successive contacts.
The example walks a level surface. Gravity, stairs, rotated bodies and
automatic penetration recovery are outside this controller.

[room.radiance](../blood/room/radiance.blood) takes the scene, light, eye,
unit direction, focal length in pixels and a sky callback. It traces a
single [thin pane](pane.md) to the actual next surface. The game supplies
the light's block index and power. The response uses a shadowed sun and
approximate diffuse lamp light. Multi-layer refraction and general indirect
lighting are outside this model. Other renderers can consume the geometry
and material slots independently. The asset contains no native renderer
bindings or baked texture files.
