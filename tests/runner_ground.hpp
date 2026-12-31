#pragma once

#include "runner_pixels.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// With vertex samples, emulate the caster pass. With a null sample pointer,
// evaluate the receiver against an actual readback of the light texture.
static bool ground_reference(const float* sun, const float* samples,
                             const std::uint32_t* indices, std::size_t count,
                             float* shadow, std::uint8_t* rgba) {
    using runner_ref::pixels::Point;
    constexpr int n = 256;
    if (!sun || ((!indices || !samples) && count) || count % 3 || count > 6720 ||
        !shadow || !rgba) return false;
    for (int i = 0; i < 39; ++i)
        if (i != 35 && !std::isfinite(sun[i])) return false;

    // Orthographic clip W is one. Raster coordinates start at the top-left
    // corner, while filter coordinates below start at the first texel center.
    auto project = [sun](double x, double y, double z) -> Point {
        const double cx = sun[0]*x + sun[4]*y + sun[8]*z + sun[12];
        const double cy = sun[1]*x + sun[5]*y + sun[9]*z + sun[13];
        const double cz = sun[2]*x + sun[6]*y + sun[10]*z + sun[14];
        return {(.5 + .5*cx)*n, (.5 - .5*cy)*n, cz};
    };
    if (samples) {
        std::array<Point,1152> vertices;
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            const float* p = samples + 12*i;
            const Point a = project(p[0], p[1], p[2]);
            // Runner fits entirely inside the light volume.
            if (!(a.x >= 0 && a.x <= n && a.y >= 0 && a.y <= n && a.z >= 0 && a.z <= 1))
                return false;
            vertices[i] = a;
        }
        std::vector<double> depth(n*n, 1.0);
        for (std::size_t i = 0; i < count; i += 3) {
            const auto a = indices[i], b = indices[i+1], c = indices[i+2];
            if (a >= vertices.size() || b >= vertices.size() || c >= vertices.size()) return false;
            runner_ref::pixels::raster(vertices[a], vertices[b], vertices[c], n, n, depth.data());
        }
        for (int i = 0; i < n*n; ++i) shadow[i] = static_cast<float>(depth[i]);
    }

    // Compare against the quantized map at each tap before interpolating.
    auto visibility = [sun, shadow](Point p) {
        const double u = p.x - .5, v = p.y - .5;
        if (u <= -1 || v <= -1 || u >= n || v >= n) return 1.0;
        const int left = int(std::floor(u)), top = int(std::floor(v));
        const double fx = u - left, fy = v - top;
        double light = 0;
        for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) {
            const int x = left + i, y = top + j;
            const double ref = p.z - sun[23] + (x-u)*sun[27] + (y-v)*sun[31];
            if (x < 0 || x >= n || y < 0 || y >= n || std::min(1.0, ref) <= shadow[y*n+x])
                light += (i ? fx : 1-fx) * (j ? fy : 1-fy);
        }
        return light;
    };

    for (int y = 0; y < 480; ++y) for (int x = 0; x < 640; ++x) {
        auto* pixel = rgba + 4*(640*y+x);
        if (pixel[3]) continue;
        auto ray = [&](int k) {
            return sun[20+k] + (x+.5)*sun[24+k] + (y+.5)*sun[28+k];
        };
        const double dy = ray(1);
        if (dy >= -1e-8) continue;
        const double t = (double(sun[19]) - sun[17]) / dy;
        const Point p = project(sun[16] + t*ray(0), sun[19], sun[18] + t*ray(2));
        const double light = visibility(p);
        for (int k = 0; k < 3; ++k) {
            const double color = (1-light)*sun[32+k] + light*sun[36+k];
            pixel[k] = static_cast<std::uint8_t>(255*std::clamp(color, 0.0, 1.0) + .5);
        }
    }
    return true;
}
