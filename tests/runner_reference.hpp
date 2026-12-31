#pragma once

#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace runner_ref {

struct Sample {
    double position[3], normal[3], clip[4];
};

namespace detail {
static_assert(CHAR_BIT == 8 && sizeof(float) == 4 && std::numeric_limits<float>::is_iec559,
              "Runner vertex data requires IEEE binary32 floats and 8-bit bytes");

inline std::uint32_t little32(const unsigned char* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

inline double scalar(const unsigned char* p) {
    const std::uint32_t bits = little32(p);
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// One row of a column-major matrix times a homogeneous column vector.
inline double row(const float* m, int r, const double* v, double w) {
    return m[r] * v[0] + m[4 + r] * v[1] + m[8 + r] * v[2] + m[12 + r] * w;
}
} // namespace detail

// vertex supplies 64 bytes. Counts measure shape records, scalar controls
// and joint matrices respectively. Validate only records used by this vertex.
inline bool evaluate(const unsigned char* vertex, const float* shapes, std::size_t shape_count,
                     const float* controls, std::size_t control_count, const float* palette,
                     std::size_t joint_count, const float* camera, Sample& out) {
    constexpr auto max_floats = std::numeric_limits<std::size_t>::max() / sizeof(float);
    if (!vertex || !palette || !camera || !joint_count ||
        (shape_count && !shapes) || (control_count && !controls) ||
        shape_count > max_floats / 4 || control_count > max_floats ||
        joint_count > max_floats / 16) return false;

    double point[3], normal[3];
    for (int k = 0; k < 3; ++k) {
        point[k] = detail::scalar(vertex + 4 * k);
        normal[k] = detail::scalar(vertex + 16 + 4 * k);
        if (!std::isfinite(point[k]) || !std::isfinite(normal[k]) ||
            !std::isfinite(detail::scalar(vertex + 32 + 4 * k))) return false;
    }
    if ((normal[0] == 0 && normal[1] == 0 && normal[2] == 0) ||
        !std::isfinite(detail::scalar(vertex + 48)) ||
        !std::isfinite(detail::scalar(vertex + 52))) return false;

    std::uint32_t weights[4], sum = 0;
    for (int j = 0; j < 4; ++j) {
        if (vertex[12 + j] >= joint_count) return false;
        const unsigned char* p = vertex + 56 + 2 * j;
        weights[j] = std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8);
        sum += weights[j];
    }
    if (sum != 65535) return false;

    const std::size_t first = detail::little32(vertex + 28);
    const std::size_t count = detail::little32(vertex + 44);
    if (first > shape_count || count > shape_count - first) return false;
    for (std::size_t i = 0; i < count; ++i) {
        const float* shape = shapes + 4 * (first + i);
        const double index = shape[3];
        if (!std::isfinite(index) || index < 0 || index >= static_cast<double>(control_count) ||
            std::trunc(index) != index) return false;
        const double control = controls[static_cast<std::size_t>(index)];
        if (!std::isfinite(control)) return false;
        for (int k = 0; k < 3; ++k) {
            if (!std::isfinite(shape[k])) return false;
            point[k] += shape[k] * control;
        }
    }

    // Morph in bind space first. Translation affects the point only.
    // Keep world w through projection and normalize the blended direction once.
    Sample result{};
    double world_w = 0;
    for (int j = 0; j < 4; ++j) {
        const float* matrix = palette + 16 * vertex[12 + j];
        for (int k = 0; k < 16; ++k)
            if (!std::isfinite(matrix[k])) return false;
        const double weight = weights[j] / 65535.0;
        for (int r = 0; r < 3; ++r) {
            result.position[r] += weight * detail::row(matrix, r, point, 1.0);
            result.normal[r] += weight * detail::row(matrix, r, normal, 0.0);
        }
        world_w += weight * detail::row(matrix, 3, point, 1.0);
    }
    const double length = std::hypot(result.normal[0], result.normal[1], result.normal[2]);
    if (!std::isfinite(length) || length == 0 || !std::isfinite(world_w)) return false;
    for (int k = 0; k < 3; ++k) {
        if (!std::isfinite(result.position[k])) return false;
        result.normal[k] /= length;
    }
    for (int k = 0; k < 16; ++k)
        if (!std::isfinite(camera[k])) return false;
    for (int r = 0; r < 4; ++r) {
        result.clip[r] = detail::row(camera, r, result.position, world_w);
        if (!std::isfinite(result.clip[r])) return false;
    }
    out = result;
    return true;
}

} // namespace runner_ref
