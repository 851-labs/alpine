#pragma once

#include <alpine_collision.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

inline void check_footprint_cases() {
    constexpr std::uint32_t floor_layer = 1, step = 2, slab = 4, ceiling = 8,
                            tie = 16, rotated = 0x80000000u;
    const std::uint32_t layers[] = {floor_layer, step, slab, ceiling, tie, rotated};
    const double boxes[] = {
        // ID, center, half extents, local axes X/Y/Z
        10, 0,-.5,0,   4,.5,4,    1,0,0, 0,1,0, 0,0,1,
        20, 0,.25,0,   1,.25,1,   1,0,0, 0,1,0, 0,0,1,
        30, 0,1.5,0,   1,.5,1,    1,0,0, 0,1,0, 0,0,1,
        40, 0,3.25,0,  1,.25,1,   1,0,0, 0,1,0, 0,0,1,
        15, 0,.375,0,  1,.125,1,  1,0,0, 0,1,0, 0,0,1,
        60, 0,1.5,0,   2,.5,.25,  .8,0,-.6, 0,1,0, .6,0,.8
    };
    constexpr auto n = sizeof(layers) / sizeof(layers[0]);
    static_assert(sizeof(boxes) == n * 16 * sizeof(double));
    std::vector<double> world(alpine_collision_words(n));
    if (world.empty() || alpine_collision_build(boxes, 16*n, world.data(), world.size()) != 1) {
        std::fprintf(stderr, "footprint fixture build failed\n");
        std::abort();
    }

    using Query = std::array<double, 6>;
    unsigned count = 0;
    auto check = [&](const char* name, auto query, std::uint32_t mask, Query q,
                     int id = -1, double top = 0) {
        ++count;
        double out[2] = {-1,-1};
        const int status = query(world.data(), world.size(), layers, n, mask,
                                 q.data(), q.size(), out, 2);
        const auto trap = alpine_collision_last_trap_code();
        if (trap || status != (id >= 0 ? 1 : 0) ||
            (status == 1 && (out[0] != id || out[1] != top))) {
            std::fprintf(stderr,
                "footprint %s mask=%u q=[%.17g %.17g %.17g %.17g %.17g %.17g] "
                "expected_id=%d top=%g status=%d trap=%d\n",
                name, unsigned(mask), q[0], q[1], q[2], q[3], q[4], q[5],
                id, top, status, int(trap));
            if (status == 1) std::fprintf(stderr, "got id=%g top=%.17g\n", out[0], out[1]);
            std::abort();
        }
    };
    const auto standing = alpine_collision_standing;
    const auto footing = alpine_collision_footing;
    constexpr double skin = .125;
    const Query body = {0,0,0,.625,2,skin};
    const Query reach = {0,0,0,.625,.375,skin};
    check("floor clears body", standing, floor_layer, body);
    check("floor supports", footing, floor_layer, reach, 10,0);
    check("no floor", footing, floor_layer, {6,0,0,.625,.375,skin});
    check("empty mask", standing, 0, body);
    check("empty mask", footing, 0, reach);
    check("first blocker", standing, floor_layer | step | slab, body, 20,.5);
    check("highest reachable, first tie", footing, floor_layer | step | slab | tie, reach, 20,.5);
    check("step blocks", standing, step, body, 20,.5);
    check("same step supports", footing, step, reach, 20,.5);

    // A reachable ledge does not imply enough headroom above it.
    check("ledge below ceiling", footing, slab | ceiling, {0,0,0,.625,2,skin}, 30,2);
    check("low ceiling blocks", standing, slab | ceiling, {0,2,0,.625,3.5,skin}, 40,3.5);
    check("short body fits", standing, slab | ceiling, {0,2,0,.625,3,skin});

    // Round in binary32 first. The central value and both neighbors are
    // widened exactly, so a float comparison or an extra epsilon is visible.
    for (int side : {-1, 0, 1}) {
        auto adjacent = [side](float x) -> double {
            return side == 0 ? x : std::nextafter(x, x + float(side));
        };
        // Slab spans [1,2]. Both standing limits are strict.
        check("standing bottom", standing, slab, {0,adjacent(1.875f),0,.625,3,skin},
              side < 0 ? 30 : -1, 2);
        check("standing top", standing, slab, {0,0,0,.625,adjacent(1.125f),skin},
              side > 0 ? 30 : -1, 2);
        check("footing lower", footing, slab, {0,adjacent(2.f),0,.625,3,skin},
              side <= 0 ? 30 : -1, 2);
        check("footing reach", footing, slab, {0,0,0,.625,adjacent(1.875f),skin},
              side >= 0 ? 30 : -1, 2);

        for (auto query : {standing, footing}) {
            check("face", query, slab, {adjacent(1.5f),0,0,.625,3,skin},
                  side <= 0 ? 30 : -1, 2);
            // Corner offsets 3/8 and 4/8 give exactly 5/8 after skin.
            check("corner", query, slab, {1.375,0,adjacent(1.5f),.75,3,skin},
                  side <= 0 ? 30 : -1, 2);
            check("radius", query, slab, {1.5,0,0,adjacent(.625f),3,skin},
                  side >= 0 ? 30 : -1, 2);
            check("skin threshold", query, slab, {1.5,0,0,.625,3,adjacent(.125f)},
                  side <= 0 ? 30 : -1, 2);
            // The local Z projection at the tangent is .8 * .9375 = .75.
            check("yaw", query, rotated, {0,0,adjacent(.9375f),.625,3,skin},
                  side <= 0 ? 60 : -1, 2);
            check("skin exceeds radius", query, slab, {adjacent(1.f),0,0,.0625,3,skin},
                  side <= 0 ? 30 : -1, 2);
        }
    }
    std::printf("collision_footprint queries=%u\n", count);
}
