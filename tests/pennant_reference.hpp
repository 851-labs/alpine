#pragma once

#include <cmath>

namespace metal_reference {

struct Sample { double x, y, z, w; };

// Vertices 0..5 form left/right pairs from the bottom row to the top.
// All four joint transforms act independently on the same rest position.
inline Sample skin(int frame, int i) {
    constexpr double weights[3][4] = {
        {1.0,  0.0,  0.0, 0.0},
        {0.4,  0.3,  0.2, 0.1},
        {0.05, 0.15, 0.3, 0.5}
    };
    constexpr double degrees[4] = {0.0, 15.0, 35.0, 55.0};
    constexpr double pi = 3.141592653589793238462643383279502884;

    const int row = i / 2;
    const double x = (i % 2 == 0) ? -0.42 : 0.42;
    const double y = row - 1.0;
    if (frame == 0 || row == 0) return {x, y, 0.0, 1.0};

    // Frame 1: translate the pivot to the origin, rotate CCW about +Z,
    // then restore the pivot. Since each weight row sums to one, the
    // common pivot can be added once after blending the rotated offsets.
    constexpr double pivot_y = -0.5;
    const double dy = y - pivot_y;
    double sx = 0.0, sy = 0.0;
    for (int j = 0; j < 4; ++j) {
        const double angle = degrees[j] * (pi / 180.0);
        const double c = std::cos(angle), s = std::sin(angle);
        sx += weights[row][j] * (c * x - s * dy);
        sy += weights[row][j] * (s * x + c * dy);
    }
    return {sx, sy + pivot_y, 0.0, 1.0};
}

inline Sample vertex(int frame, int i) {
    const Sample p = skin(frame, i);

    // Right-handed camera looking down local -Z. The backward axis B is
    // (2,1,4)/sqrt(21). Right is normalize(Y cross B) = (2,0,-1)/sqrt(5),
    // and up is B cross right = (-1,10,-2)/sqrt(105). Dotting p-eye with
    // right and up cancels the eye term. Forward distance is -view_z.
    const double view_x = (2.0 * p.x - p.z) / std::sqrt(5.0);
    const double view_y = (-p.x + 10.0 * p.y - 2.0 * p.z) / std::sqrt(105.0);
    const double distance = (21.0 - 2.0 * p.x - p.y - 4.0 * p.z) / std::sqrt(21.0);

    // cot(45 degrees / 2) = 1 + sqrt(2). Keep +Y up and leave the
    // perspective divide to the caller. With clip_w = distance, the linear
    // clip_z below gives z/w = 0 at the near plane and 1 at the far plane.
    constexpr double aspect = 4.0 / 3.0;
    constexpr double near_plane = 0.1, far_plane = 20.0;
    const double focal = 1.0 + std::sqrt(2.0);
    return {view_x * (focal / aspect), view_y * focal,
            (distance - near_plane) * (far_plane / (far_plane - near_plane)),
            distance};
}

} // namespace metal_reference
