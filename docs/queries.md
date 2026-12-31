# Shared collision queries in Blood

Build one set of static boxes, then cast projectiles, sweep characters and check
spawn clearance against the same data from many threads. The host owns storage,
units, layers and movement response. A query reads the world in place and uses
local scalar math. It does a linear scan of precomputed world bounds, then
checks the rounded faces, edges and corners of each candidate in box space.

Run from the repository root with Blood 0.0.25 and the [native build tools](embedding.md).

```sh
make queries-test   # Blood tests
make queries        # link a C++17 host and run it without a display
make queries-build  # just build/queries/alpine_collision.{a,h}
```

The [host test](../tests/collision_host.cpp) checks analytic contacts, bad
inputs, 4,002 comparisons with the native axis-aligned API, and four readers
sharing 300 boxes. It compares all 19,200 queries with serial results and
verifies that the world bytes did not change. The rate it prints is specific
to a sparse grid with half hits and half misses. There is no timing threshold.

## First cast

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
and link the resulting target. Rebuild the archive and header together. From
Blood use `collision.words`, `collision.build` and `collision.sweep` with the same
slices and a mutable output.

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
