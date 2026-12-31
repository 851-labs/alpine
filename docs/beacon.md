# Build, animate and inspect a character headlessly

Beacon is a little lamplighter. Watch it take a lantern off its belt, raise it and put it back. The sample, its motion and every piece of geometry live in [nine editable parts](../examples/beacon/parts). Alpine's [Atelier package](../blood/atelier) runs the asset pipeline entirely in Blood. The only inputs are data files. The example needs no display, graphics driver, editor, external asset library or C++ host.

![Beacon raising its lantern](beacon.png)

## Run the proof

Use Blood 0.0.25, GNU Make and Bash. Tested on Linux. Choose a distinct `OUT` per independent build. All temporary compiler databases, test edits and disposable previews go under `TMPDIR` and are cleaned on exit.

```sh
make beacon
make beacon-capture    # optional FFmpeg with libx264 for PNG and MP4
```

The [proof](../examples/beacon/proof/main.blood) drives fresh processes through the public CLI. It compares the assembled and baked audits, pose reports and tick-60 pixels, checks the socket on both sides of each transfer, and tries eight broken edits. Those include a second owner, a rotated grip, a 30 mm grip offset, a joint cycle, missing paint, a disconnected handle, a bad weight and a raised sole. Failed previews must leave the previous render intact.

The final JSON line includes ten `edit_us` samples and their median. The clock starts **before** writing the changed lamp part and stops after the preview process exits. This includes startup, reading all nine files, validation, posing, skinning, rasterization and writing a 720×640 RGB frame. It excludes compilation, PNG conversion and the comparison itself. The test alternates the glass material, requires two distinct repeatable frames and checks file bytes and stat metadata for all eight unrelated inputs, the baked asset and a saved reference frame. Times depend on the local filesystem and host load. Each preview still computes the entire frame.

## Use the CLI in a pinned checkout

When editing a motion file, [check the key order for each joint](tracks.md). Errors include the part, track, key index and conflicting ticks.

Build once with `make atelier`. Use different output paths per task. Source directories remain read-only. Pass the resulting binary an asset directory or a single assembled JSON file.

```sh
tool=build/atelier/atelier
parts=examples/beacon/parts
"$tool" inspect "$parts" 18
"$tool" preview "$parts" build/atelier/look.ppm 60 18
"$tool" bake "$parts" build/atelier/loadout.json
"$tool" audit build/atelier/loadout.json 131
```

- `inspect SOURCE TICK` emits one JSON object with counts, world joint positions, mounted gear, active sockets and the largest origin error at any transfer.
- `preview SOURCE FILE TICK YAW` also writes a binary P6 image with 8-bit RGB channels. Yaw is in degrees. The studio camera supports yaw and distance. Lighting is fixed.
- `bake SOURCE FILE.json` assembles a portable data file including the curves and tests. It checks structure, references, hierarchy and transfers. Run `audit` separately to enforce the fit ranges.
- `audit SOURCE COUNT` samples ticks zero through COUNT minus one. It checks all fit ranges and reports counts, maximum errors and worst ticks. Every declared range must fit inside the requested clip.
- `film SOURCE COUNT` streams raw 720×640 RGB24 frames on stdout with a moving camera. [The capture target](../examples/beacon/scene.mk) uses 24 fps.
- Success exits zero. Authoring errors exit nonzero with an `error` JSON object on stderr. System I/O failures can also produce Blood runtime diagnostics. Keep output outside the parts directory.

## Split work across contributors

The loader sorts immediate `*.part.json` filenames. Each file may supply any subset of the arrays below. Version 1 is the default. Names are case sensitive. There is no shared registration list. Duplicate claims identify both source files. References resolve after assembly, so declaration order does not constrain parentage.

| Owner | Array | Contract |
| --- | --- | --- |
| Skeleton | `joints` | Unique name, optional parent, local translation `at`. A socket is a joint. Roots use world coordinates. |
| Materials | `paints` | Named RGB in `x,y,z` from 0 to 255. `glow` blends face lighting toward unlit paint from 0 to 1. |
| Costume and props | `meshes` | Unique name, anchor `joint`, `material`, optional local `offset`. Box and oval sizes are half extents. A loft connects elliptical rings with local height `y` and radii `x,z` in bottom-to-top order. |
| Skinning | mesh fields | A loft can specify a `second` joint and each ring's weight `blend` from 0 to 1. The remainder belongs to the primary joint. Both transforms act on the same rest vertex. |
| Motion | `tracks` | One track per joint. Increasing integer ticks, local translation `offset` and Euler `turn` in degrees, X then Y then Z. Cubic smoothstep between keys, hold at the ends. Missing components default to zero. |
| Equipment | `mounts` | A virtual anchor in the joint namespace. Ordered `grips` choose sockets starting at tick zero. At each switch both world origins must agree within 0.001 units and the summed X/Y basis differences within 0.001. |
| QA | `fits` | Name, mesh names `a,b`, inclusive `first,last`, optional `tolerance` (default 0.001). `overlap` measures the gap between posed world bounding boxes. `on` also matches the bottom of A to the top of B. |

Use +Y up and consistent units. Beacon uses meters. A change to a socket or grip should come with a check at the transfer tick. Bounds tests catch gross gaps and foot drift. They cannot prove triangle contact or exclude interpenetration. Beacon uses version 1 with translated bind poses and up to two influences per ring or indexed vertex. [Piper](piper.md) demonstrates version 2 with rotated bind poses, four influences per indexed vertex and mesh-level checks. The CPU preview assumes a small subject near the origin, skips triangles crossing the eye plane and has no textures, IK or scene culling. The bake is a versioned data package for this Blood runtime. Native gameplay still needs an explicit integration step.

## Combine independently authored gear

Run `make beacon-kits` for the executable parallel test and `make flight-capture` for the rear-view movie of the assembled backpack. Both use the original character and motion unchanged.

- [Wing](../examples/beacon/wing/main.blood) is a Blood program. It imports Alpine's `atelier` package and generates two mirrored sails with an animated hinge, a second flex joint, editable cross sections and per-vertex weights. The output is an ordinary part under the build directory.
- [Rotor](../examples/beacon/rotor/rotor.part.json) is a hand-authored indexed fan with a drive shaft, animated joint and its own fit checks. Both options depend only on the base pack, panel and paints.
- [The proof](../examples/beacon/proof/kits.blood) runs two concurrent Blood tasks in a private directory. Each assembles, audits and renders one option. It then combines them and verifies that reversing the directory arguments preserves the exact package, pose and frame. Changing the rotor material must change the rendered pixels while preserving the generated sail part, the wing-only package and its preview. A bad triangle index and a duplicate part must fail before replacing the combined package.

```sh
make beacon-kits
d=build/atelier
"$d/atelier" compose "$d/flight.json" examples/beacon/parts "$d/sail" examples/beacon/rotor
"$d/atelier" audit "$d/flight.json" 131
"$d/atelier" preview "$d/flight.json" "$d/rear.ppm" 64 178 9.8
```

`compose OUT.json DIR...` takes one or more part directories. It sorts all parts by basename, rejects duplicate filenames and applies the usual ownership checks across directories. The output contains no source paths. The optional last argument to `preview` sets camera distance, default 8. `film SOURCE COUNT [YAW [DISTANCE]]` accepts the same settings for the center of the orbit.

A mesh with `kind: "triangles"` has a `vertices` array of objects containing local `p` and optional `blend`, plus a flat `indices` list of zero-based triples. Winding controls face lighting. As with lofts, a nonzero weight requires a `second` joint. Assembly rejects incomplete lists, invalid weights, out-of-range indices and degenerate rest triangles.

For a Blood authoring tool, pin this checkout and put `blood/atelier` and your own package in a Blood workspace. Declare `deps: [Dep { name: "atelier" }]` and emit `std.json.encode(atelier.Asset{...})` to a distinct part path. The Make example stages both flat packages under `TMPDIR` using `tools/blood.sh` and does not add other projects to the compiler workspace. Rebuilding the generator needs the Blood compiler. Editing data and re-rendering with an existing binary does not. The example schedules only the requested loadouts. There is no persistent incremental mesh cache.
