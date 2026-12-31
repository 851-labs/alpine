#pragma once

#include "runner_reference.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <vector>

namespace runner_ref {
namespace pixels {
struct Point { double x, y, z; };

// Reversing a shared edge swaps the products. Include ties on both sides
// so edge ownership cannot punch a hole in the union.
inline double edge(Point a, Point b, double x, double y) {
    const double lhs = (a.x - x) * (b.y - y);
    const double rhs = (a.y - y) * (b.x - x);
    const double det = lhs - rhs;
    // Absorb cancellation at a tie even if one product is fused.
    constexpr double roundoff = 4 * std::numeric_limits<double>::epsilon();
    return std::abs(det) <= roundoff * (std::abs(lhs) + std::abs(rhs)) ? 0.0 : det;
}

inline void raster(Point a, Point b, Point c, int width, int height, double* z) {
    const double area = edge(a, b, c.x, c.y);
    if (area == 0) return;
    if (area < 0) std::swap(a, b);
    const int left = std::max(0, int(std::ceil(std::min({a.x, b.x, c.x}) - 0.5)));
    const int right = std::min(width - 1, int(std::floor(std::max({a.x, b.x, c.x}) - 0.5)));
    const int top = std::max(0, int(std::ceil(std::min({a.y, b.y, c.y}) - 0.5)));
    const int bottom = std::min(height - 1, int(std::floor(std::max({a.y, b.y, c.y}) - 0.5)));
    for (int y = top; y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            const double u = edge(b, c, x + 0.5, y + 0.5);
            const double v = edge(c, a, x + 0.5, y + 0.5);
            const double w = edge(a, b, x + 0.5, y + 0.5);
            if (u < 0 || v < 0 || w < 0) continue;
            // Metal interpolates z/w linearly in screen space.
            const double sum = u + v + w;
            if (sum == 0) continue;
            const double d = (u * a.z + v * b.z + w * c.z) / sum;
            double& nearest = z[std::size_t(y) * width + x];
            if (d <= nearest) nearest = d;
        }
    }
}
} // namespace pixels

// Fully in-frustum triangle list, with tightly packed top-down readbacks.
// A sentinel above 1 distinguishes a far-plane hit from empty space.
inline bool coverage(const Sample* samples, std::size_t vertex_count,
                     const std::uint32_t* indices, std::size_t index_count,
                     const unsigned char* rgba, const float* depth, int width, int height,
                     bool verbose = true, const unsigned char *lighting = nullptr) {
    constexpr double empty = 2.0;
    constexpr double tolerance = 2e-5;
    if (!samples || !indices || !rgba || !depth || !vertex_count || !index_count ||
        index_count % 3 || width <= 0 || height <= 0 ||
        std::size_t(width) > std::vector<double>().max_size() / std::size_t(height) ||
        vertex_count > std::vector<pixels::Point>().max_size()) {
        std::fprintf(stderr, "runner_pixels invalid inputs\n");
        return false;
    }
    std::vector<pixels::Point> points(vertex_count);
    for (std::size_t i = 0; i < vertex_count; ++i) {
        const double* c = samples[i].clip;
        if (!(std::isfinite(c[3]) && c[3] > 0 && std::abs(c[0]) <= c[3] &&
              std::abs(c[1]) <= c[3] && c[2] >= 0 && c[2] <= c[3])) {
            std::fprintf(stderr, "runner_pixels invalid clip vertex=%zu\n", i);
            return false;
        }
        points[i] = {(1 + c[0] / c[3]) * 0.5 * width,
                     (1 - c[1] / c[3]) * 0.5 * height, c[2] / c[3]};
    }
    const std::size_t count = std::size_t(width) * height;
    std::vector<double> z(count, empty);
    for (std::size_t i = 0; i < index_count; i += 3) {
        const auto a = indices[i], b = indices[i + 1], c = indices[i + 2];
        if (a >= vertex_count || b >= vertex_count || c >= vertex_count) {
            std::fprintf(stderr, "runner_pixels invalid triangle=%zu\n", i / 3);
            return false;
        }
        pixels::raster(points[a], points[b], points[c], width, height, z.data());
    }

    std::size_t expected = 0, actual = 0, missing = 0, extra = 0, invalid = 0;
    std::size_t checked = 0, bad_depth = 0;
    std::size_t tolerated = 0, shaded = 0, bad_color = 0;
    int color_x = -1, color_y = -1;
    double worst = 0;
    int first_x = -1, first_y = -1;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t i = std::size_t(y) * width + x;
            const bool hit = z[i] != empty;
            const unsigned alpha = rgba[4 * i + 3];
            const bool body = alpha == 255;
            expected += hit;
            actual += body;

            // Derive the one-pixel band only from the resolved CPU mask.
            // Neither internal triangle seams nor readback holes widen it.
            bool boundary = false;
            bool smooth = lighting && hit && lighting[4*i+3] == 255;
            double low = z[i], high = z[i], curvature = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || nx >= width || ny < 0 || ny >= height) continue;
                    const std::size_t j = std::size_t(ny) * width + nx;
                    const double neighbor = z[j];
                    if (smooth) {
                        if (lighting[4*j+3] != 255) smooth = false;
                        for (int k=0; k<3; ++k)
                            if (std::abs(int(lighting[4*j+k])-lighting[4*i+k]) > 12) smooth = false;
                    }
                    if ((neighbor != empty) != hit) boundary = true;
                    low = std::min(low, neighbor);
                    high = std::max(high, neighbor);
                    // Opposite samples agree on the center of a tilted plane.
                    // Large second differences indicate an occlusion or crease.
                    if (hit && (dy > 0 || (dy == 0 && dx > 0)) &&
                        x - dx >= 0 && x - dx < width && y - dy >= 0) {
                        const double opposite = z[std::size_t(y - dy) * width + (x - dx)];
                        curvature = std::max(curvature, std::abs(neighbor + opposite - 2 * z[i]));
                    }
                }
            }
            const bool malformed = (alpha != 0 && !body) || !std::isfinite(depth[i]) ||
                                   depth[i] < 0 || depth[i] > 1 || (!body && depth[i] != 1);
            invalid += malformed;
            const bool mismatch = !boundary && hit != body;
            tolerated += boundary && hit != body;
            missing += mismatch && hit;
            extra += mismatch && !hit;
            bool wrong = false;
            if (hit && body && !boundary && !malformed && curvature <= 5 * tolerance) {
                ++checked;
                const double error = std::abs(z[i] - depth[i]);
                worst = std::max(worst, error);
                // Allow small subpixel shifts on steep, continuous surfaces.
                wrong = error > tolerance + (high - low) / 256.0;
                bad_depth += wrong;
                if (smooth) {
                    ++shaded;
                    int error_rgb = 0;
                    for (int k=0; k<3; ++k)
                        error_rgb = std::max(error_rgb, std::abs(int(rgba[4*i+k])-lighting[4*i+k]));
                    if (error_rgb > 3) {
                        ++bad_color;
                        if (color_x < 0) { color_x = x; color_y = y; }
                    }
                }
            }
            if ((malformed || mismatch || wrong) && first_x < 0) {
                first_x = x;
                first_y = y;
            }
        }
    }
    // A sparse set of matching samples cannot establish frame agreement.
    const bool enough = !lighting || (checked*2 >= expected && shaded >= 1000 && bad_color*100 <= shaded);
    const bool ok = enough && expected && actual && checked && !missing && !extra && !invalid && !bad_depth;
    if (verbose && lighting)
        std::fprintf(stderr, "outline_differences=%zu shaded=%zu bad_rgb=%zu first_rgb=(%d,%d) ",
                     tolerated,shaded,bad_color,color_x,color_y);
    if (verbose) std::fprintf(stderr, "runner_pixels %s cpu=%zu body=%zu missing=%zu extra=%zu invalid=%zu "
                 "depth_checked=%zu bad_depth=%zu max_error=%.8g first_bad=(%d,%d)\n",
                 ok ? "PASS" : "FAIL", expected, actual, missing, extra, invalid,
                 checked, bad_depth, worst, first_x, first_y);
    return ok;
}
} // namespace runner_ref
