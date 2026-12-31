#pragma once
#include "probe.hpp"
#include <cmath>
#include <cstring>

namespace alpine::metal {
// 64-byte interleaved vertices. Shape counts are float4 records, control
// counts are scalar floats. All four joint indices must be addressable.
struct PackedMesh {
    size_t count, bones, elements, shapeCount, controlCount;
    const void *vertices;
    const uint32_t *triangles;
    const float *shapes, *controls, *palette, *camera;

    bool valid() const;
};

// As above, with three float4s per vertex for world, unit normal and clip.
bool probe_packed(const char *shader, PackedMesh mesh, unsigned width, unsigned height,
                  float *samples, uint8_t *rgba, float *depth);

// Check addressability before submitting a draw. The caller owns all buffers
// and validates the numerical deformation with atelier.evaluate_skin.
inline bool PackedMesh::valid() const {
    if (!vertices || !triangles || !shapes || !controls || !palette || !camera ||
        !count || count > 4194304 || !bones || bones > 256 ||
        !elements || elements % 3 || elements > 16777216 ||
        !shapeCount || shapeCount > 16777216 || !controlCount || controlCount > 16777216)
        return false;
    for (size_t i=0; i<elements; ++i)
        if (triangles[i] >= count) return false;
    for (size_t i=0; i<count; ++i) {
        const auto *record = static_cast<const unsigned char *>(vertices) + 64*i;
        for (size_t k=0; k<4; ++k)
            if (record[12+k] >= bones) return false;
        uint32_t start, length;
        std::memcpy(&start, record+28, sizeof start);
        std::memcpy(&length, record+44, sizeof length);
        if (start > shapeCount || length > shapeCount-start) return false;
    }
    for (size_t i=0; i<shapeCount; ++i) {
        const float id = shapes[4*i+3];
        if (!(id >= 0 && id < controlCount && std::trunc(id) == id)) return false;
    }
    return true;
}
}
