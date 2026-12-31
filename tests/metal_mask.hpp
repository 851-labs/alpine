#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <vector>

namespace metal_mask {
namespace detail {
struct Point {
    double x, y;
    Point operator-(Point p) const { return {x - p.x, y - p.y}; }
    Point operator+(Point p) const { return {x + p.x, y + p.y}; }
    Point operator*(double s) const { return {x * s, y * s}; }
};

inline double dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }
inline double cross(Point a, Point b) { return a.x * b.y - a.y * b.x; }

struct Edge {
    Point start, delta;
    double side(Point p) const { return cross(delta, p - start); }
    bool within_pixel(Point p) const {
        const Point offset = p - start;
        const double t = std::clamp(dot(offset, delta) / dot(delta, delta), 0.0, 1.0);
        const Point gap = offset - delta * t;
        return dot(gap, gap) <= 1.0 + 1e-9;
    }
};

struct Triangle {
    Edge edges[3]; // Interior is on the positive side of every edge.
    bool contains(Point p) const {
        return edges[0].side(p) >= 0 && edges[1].side(p) >= 0 && edges[2].side(p) >= 0;
    }

    // Does the triangle cover a point infinitesimally across the source edge?
    bool covers_outside(Point p, Point direction) const {
        for (const Edge& e : edges) {
            const double side = e.side(p);
            const double tolerance = 1e-8 * std::hypot(e.delta.x, e.delta.y);
            if (side < -tolerance ||
                (std::abs(side) <= tolerance && dot(e.delta, direction) >= 0))
                return false;
        }
        return true;
    }
};

// Split at triangle crossings so even a partially occluded edge only
// contributes its exposed portions. Shared diagonals get no tolerance.
inline std::vector<Edge> boundary(const std::vector<Triangle>& triangles) {
    std::vector<Edge> result;
    for (const Triangle& source : triangles) {
        for (const Edge& edge : source.edges) {
            std::vector<double> cuts{0, 1};
            for (const Triangle& other : triangles) {
                if (&other == &source) continue;
                for (const Edge& line : other.edges) {
                    const double slope = cross(line.delta, edge.delta);
                    if (slope == 0) continue;
                    const double t = -line.side(edge.start) / slope;
                    if (t > 0 && t < 1) cuts.push_back(t);
                }
            }
            std::sort(cuts.begin(), cuts.end());
            for (std::size_t i = 1; i < cuts.size(); ++i) {
                const double a = cuts[i - 1], b = cuts[i];
                if (a == b) continue;
                const Point mid = edge.start + edge.delta * ((a + b) * 0.5);
                const bool hidden = std::any_of(triangles.begin(), triangles.end(),
                    [&](const Triangle& other) {
                        return &other != &source && other.covers_outside(mid, edge.delta);
                    });
                if (!hidden) result.push_back({edge.start + edge.delta * a, edge.delta * (b - a)});
            }
        }
    }
    return result;
}
} // namespace detail

// Tightly packed, top-down RGBA8. All distances are in framebuffer pixels.
inline bool check(const unsigned char* rgba, int width, int height, const double (*ndc)[2], bool report = true) {
    using namespace detail;
    if (!rgba || !ndc || width <= 0 || height <= 0 ||
        std::size_t(width) > std::numeric_limits<std::size_t>::max() / 4 / std::size_t(height)) {
        std::fprintf(stderr, "metal_mask FAIL invalid input width=%d height=%d\n", width, height);
        return false;
    }
    Point v[6];
    for (int i = 0; i < 6; ++i) {
        v[i] = {(1.0 + ndc[i][0]) * 0.5 * width, (1.0 - ndc[i][1]) * 0.5 * height};
        if (!std::isfinite(v[i].x) || !std::isfinite(v[i].y)) {
            std::fprintf(stderr, "metal_mask FAIL nonfinite vertex=%d\n", i);
            return false;
        }
    }

    constexpr int indices[][3] = {{0,1,2}, {2,1,3}, {2,3,4}, {4,3,5}};
    std::vector<Triangle> triangles;
    for (const auto& ids : indices) {
        Point a = v[ids[0]], b = v[ids[1]], c = v[ids[2]];
        const double area2 = cross(b - a, c - a);
        if (!std::isfinite(area2)) {
            std::fprintf(stderr, "metal_mask FAIL invalid projected area\n");
            return false;
        }
        if (area2 == 0) continue;
        if (area2 < 0) std::swap(b, c);
        triangles.push_back(Triangle{{{a, b - a}, {b, c - b}, {c, a - c}}});
    }
    const auto outline = boundary(triangles);
    constexpr std::size_t min_pixels = 16;
    std::size_t expected = 0, actual = 0, interior = 0, band = 0, tolerated = 0;
    std::size_t missing = 0, extra = 0, invalid_alpha = 0;
    int first_x = -1, first_y = -1;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const Point p{x + 0.5, y + 0.5};
            const bool inside = std::any_of(triangles.begin(), triangles.end(),
                [&](const Triangle& t) { return t.contains(p); });
            const unsigned char alpha = rgba[4 * (std::size_t(y) * width + x) + 3];
            const bool covered = alpha == 255;
            const bool invalid = alpha != 0 && !covered;
            expected += inside;
            actual += covered;
            invalid_alpha += invalid;
            const bool ambiguous = std::any_of(outline.begin(), outline.end(),
                [&](const Edge& e) { return e.within_pixel(p); });
            band += ambiguous;
            interior += inside && !ambiguous;
            tolerated += ambiguous && inside != covered && !invalid;
            if (invalid || (!ambiguous && inside != covered)) {
                if (first_x < 0) { first_x = x; first_y = y; }
                missing += !ambiguous && inside && !covered;
                extra += !ambiguous && !inside && alpha != 0;
            }
        }
    }
    const bool ok = expected >= min_pixels && actual >= min_pixels && interior > 0 &&
                    missing == 0 && extra == 0 && invalid_alpha == 0;
    if (report) std::fprintf(stderr,
        "metal_mask %s size=%dx%d cpu=%zu readback=%zu min_pixels=%zu interior=%zu "
        "band_1px=%zu tolerated=%zu missing=%zu extra=%zu invalid_alpha=%zu first_bad=(%d,%d)\n",
        ok ? "PASS" : "FAIL", width, height, expected, actual, min_pixels, interior,
        band, tolerated, missing, extra, invalid_alpha, first_x, first_y);
    return ok;
}
} // namespace metal_mask
