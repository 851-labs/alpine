# Shared collision queries in Blood

Build one set of static boxes, then cast projectiles, sweep characters and check
spawn clearance against the same data from many threads. The host owns storage,
units, layers and movement response. A query reads the world in place and uses
local scalar math. It does a linear scan of precomputed world bounds, then
checks the rounded faces, edges and corners of each candidate in box space.

Run from the repository root with Blood 0.0.25 and the [native build tools](embedding.md).

```sh
make queries-test   # Blood package tests and a separate game caller
make queries        # link a C++17 host and run it without a display
make queries-build  # just build/queries/alpine_collision.{a,h}
```

The [host test](../tests/collision_host.cpp) checks analytic contacts, bad
inputs, 4,002 comparisons with the native axis-aligned API, and four readers
sharing 300 boxes. It compares all 19,200 queries with serial results and
verifies that the world bytes did not change. Four readers with different
masks also check 16,320 casts, overlaps and support queries against 170
rotated boxes. Another 5,400 queries vary yaw and position for sliding,
separating, entering and overlapping starts and for grazing cylinders.
The rate printed for the original 300-box trial is specific
to a sparse grid with half hits and half misses. There is no timing threshold.

## Call from another Blood package

Add `blood/collision` to your Blood workspace and `Dep { name: "collision" }`
to the game's dependencies. A simulation step can call the functions directly.
The [test game](../tests/queries/main.blood) uses all nine from ordinary
functions, including an edge that becomes reachable when a platform moves.
Run `make queries-test` after changing a signature or export. A test inside
the engine package alone cannot catch a native-only function exposed to a game.

```blood
priv fn on_platform(world:[f64],x:f64) -> bool {
    let out=Vec.filled<f64>(2,0.0)
    let hit=collision.footing(world,[2],2,[x,0.5,0.0,0.25,0.5,0.0],mut out)
    assert hit>=0
    hit==1 && out[0]==17.0
}
```

This example uses one box with ID 17 on layer 2. The sole is at height
0.5 and the footprint includes exact contact. Use `collision.words` and
`collision.build` to prepare the world. Other calls are `sweep`, `grown_box`,
`floor_fraction`, `cylinder`, `standing` and `support` in the same namespace.
The native wrappers in [native.blood](../blood/collision/native.blood)
keep the `alpine_collision_*` symbols. Slice lengths are implicit in Blood.

## First cast from C

Save this example as `cast.c`. It sweeps a sphere eight units through a unit
half-extent box. With a radius of 0.5 the center travels 2.5 units to contact.

```c
#include "alpine_collision.h"
#include <stdlib.h>

int main(void) {
    const double box[16] = {7, 0,0,0, 1,1,1, 1,0,0, 0,1,0, 0,0,1};
    size_t n = alpine_collision_words(1);
    double *world = calloc(n, sizeof *world);
    if (!n || !world) return 1;
    const double q[8] = {-4,0,0, 8,0,0, 0.5,0};
    double out[6];
    int ok = alpine_collision_build(box, 16, world, n) == 1
          && alpine_collision_sweep(world, n, q, 8, out, 6) == 1
          && out[0] == 7 && out[1] == 0.3125 && out[2] == -1;
    free(world);
    return !ok;
}
```

```sh
cc -Ibuild/queries cast.c build/queries/alpine_collision.a -o build/queries/cast
build/queries/cast
```

For a vendored checkout call `alpine_add_blood(alpine_collision vendor/alpine/blood/collision)`
and link the resulting target. Rebuild the archive and header together.

## Data and lifetime

All lengths count doubles. Use disjoint input and output buffers. Keep each
world opaque and local to the process and library version that built it.

1. Call `words` with the box count, up to one million. Zero denotes an invalid
   size. Allocate exactly that many doubles.
2. Pass `build` a flat input of 16 doubles per box, then the new world. Each row
   holds an integer ID from 0 to 4,294,967,295, center XYZ, positive half extents
   XYZ and the three orthonormal local axes X, Y, Z expressed in world space.
   Each axis is a triple. Publish the world only on return value 1. Discard
   the input rows after the build if desired.
3. Call `sweep` with the world, an eight-double query and a private six-double
   result. Each worker may reuse its own scratch. For a map edit, build a new
   world and retain the old one until all readers finish.
4. Supply center XYZ, **displacement** XYZ, positive radius and nonnegative
   half segment. A zero half segment gives a sphere. An upright capsule has
   full height twice the sum of radius and half segment. Use +Y up, consistent
   units and finite values. Vector lengths, radius and half segment are limited
   to 10¹². Use a local origin so contact details fit in double precision.

| Sweep return | Meaning |
| --- | --- |
| 1 | Hit. Read ID, fraction in [0,1], outward normal XYZ and penetration depth. |
| 0 | Clear if `alpine_collision_last_trap_code()` is zero. Check on the same thread immediately. A trapped call also returns zero. |
| −1 | Invalid size, world header or query. |
| −2 | Capsule requested in a world with a tilted box. |

Only consume the output for a hit. Exact ties keep input order. Starting
inside returns fraction zero even if moving out. Starting flush blocks inward
travel. Tangents are free and entering contact at the endpoint counts. For
clearance set displacement to zero. A touching capsule fits, an overlapping
one fails.

Spheres accept any box orientation. Capsules require every box to have zero
Y components in its local X and Z axes. The check applies to the whole world,
even distant boxes, so an unsupported obstacle cannot silently disappear.
Height fields and moving solids need separate handling. The test compares
readers within one build. It does not establish bitwise agreement across CPUs.

## Match a square collision margin

Some movement systems cast a point against a box expanded on each local
axis. This keeps corners square. It also blocks some paths that a rolling
ball clears. Choose the shape explicitly. On a cube spanning [−1,1] on each
axis, the path from (−2,1.1,1.1) to (2,1.1,1.1) with margin 0.125 enters the
grown box at fraction 0.21875. A sphere of the same radius misses.

Keep one immutable array of 32-bit layer words alongside the world, one
per box in the same order. Pass the array and its element count after the
world, then a 32-bit mask. A box participates if any selected bit is set.
Choose a mask per call. Distinct projectile, visibility and movement tests
can share all geometry.

```c
const uint32_t layers[] = {4};
const double path[] = {-2,1.1,1.1, 4,0,0, 0.125};
double hit[6];
int status = alpine_collision_grown_box(world, n, layers, 1, 4, path, 7, hit, 6);
```

The seven query values are center, displacement and nonnegative margin.
The output follows the same six-value layout as `sweep`. A zero margin casts
a point. Starting inside blocks at zero. Touching a face and moving parallel
or away is free. An isolated tangent has no interval inside the solid.

The cast accounts for double-precision rounding when it projects a flush
start and a parallel path into box space. For example, with a box centered
at X = 10, half width 1 and margin 0.11, starting at X = 11.11 and moving
along Z must allow sliding. Direct subtraction can put the start just inside.
The same allowance applies to cylinder and support footprint distances.
It scales with the coordinates along the tested axis. Keep contact details
well above the precision of the scene coordinates. The native regression
still catches an overlap of 1e-10 at offsets through 100. Supply any larger
gameplay clearance in the query itself.

For a horizontal floor pass scalar heights and vertical displacement to
`alpine_collision_floor(height, delta, radius, level, skin)`. Use the
earlier of the two valid hits. The result is a fraction in [0,1], −1 for
clear or −2 for invalid input. A start below the surface by more than
`skin` returns zero even while rising. A shallow overlap moving out is free.
The caller decides whether to include the floor and which up axis to use.

## Check standing room and support

Use `alpine_collision_cylinder` and `alpine_collision_support` with the same
world, layer words and mask as `grown_box`. Pass a five-double query
`[x, lowY, z, radius, highY]` followed by a two-double result. For each
slice, pass its element count immediately after the pointer. Both return
1 on a hit and write the solid ID and top height. Status 0, −1 and −2 have
the same meaning as for a capsule sweep. Only upright boxes are supported.

- Cylinder overlap requires the open height intervals and the circular
  footprint to overlap. Touching is clear. Pass the desired bottom and top
  after applying your own clearance margins. A flat cylinder end can catch
  a step that a rounded capsule misses.
- Support picks the highest top in the inclusive interval under the same
  circular footprint. Set the interval from the lowest acceptable footing
  to the highest reachable step. Equal heights keep input order. This
  query never moves the character.

For an engine with +Z up, map world points and each box basis vector
`(x,y,z)` to `(x,z,−y)` before building. Keep local half extents paired with
their axes. The local vertical axis must occupy the Y slot, so for an input
with local Z up, reorder the transformed basis to X, Z, −Y and half
extents to X, Z, Y. Pass the same rotation for positions and displacements
and transform normals back with `(x,−z,y)`.

## Use one skin for standing and stepping

Some controllers count contact at a reduced footprint radius. For those,
use the optional six-double calls below. They return the same status and
`[id, topY]` as the five-double calls above. Keep radius, bounds and skin in
the same units. Pass the unadjusted bounds. Use positive radius, nonnegative
skin and one layer word per box.

| Function | Query | A hit means |
| --- | --- | --- |
| `alpine_collision_standing` | `[x, feet, z, radius, feet + height, skin]` | The first blocking solid has bottom below `feet + height - skin` and top above `feet + skin`. Both comparisons are strict. Height must exceed twice the skin. |
| `alpine_collision_footing` | `[x, floor, z, radius, feet + reach, skin]` | The highest reachable top is in `[floor, feet + reach + skin]`, inclusive. Equal heights keep input order. The unadjusted upper bound must be at least the floor. |

Both compare the squared horizontal distance to the nearest point of the
oriented box footprint against `max(0, radius - skin)²`. Equality counts,
even with zero skin. If the radius shrinks to zero, only a center on or
inside the box footprint qualifies. The comparisons use doubles with no
additional contact allowance. Single-precision callers can disagree at a
rounding boundary. Test either side as well as exact representable edges.

A step can block the current stance **and** be reachable. After a footing
hit, check standing room again with the feet at the returned height.
The host chooses how to step and whether to fall back to a floor on a
miss. Footing alone does not test headroom or the path to a ledge.

See the [native cases](../tests/footprint_cases.hpp) for calls with masks,
a turned box, a low ceiling and adjacent single-precision inputs. Use
`collision.standing` and `collision.footing` from Blood with the same slices.
