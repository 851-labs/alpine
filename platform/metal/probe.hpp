#pragma once
#include <cstddef>
#include <cstdint>

namespace alpine::metal {
struct Mesh {
    size_t count, bones, elements;
    const float *vertices;       // position, weights, tint, each a float4
    const uint16_t *joints;      // four palette indices per vertex
    const uint16_t *triangles;   // elements indices
    const float *palette;        // bones column-major matrices
    const float *camera;         // one column-major view-projection matrix
};

// Synchronous offscreen test. Callers supply eight floats per vertex for
// world and clip coordinates, plus width * height * 4 bytes for RGBA8 and one float per depth pixel.
bool probe(const char *shader, Mesh mesh, unsigned width, unsigned height,
           float *samples, uint8_t *rgba, float *depth);
}
