#include <metal_stdlib>
using namespace metal;

struct Vertex {
    float4 point;
    float4 weights;
    float4 tint;
};

struct Sample { float4 world; float4 clip; };
struct Varying { float4 position [[position]]; float4 tint; };

inline Sample evaluate(Vertex v, ushort4 joints, const device float4x4 *palette,
                       constant float4x4 &camera) {
    float4 world = float4(0);
    for (uint j=0; j<4; ++j)
        world += v.weights[j] * (palette[joints[j]] * v.point);
    return Sample{world, camera * world};
}

vertex Varying skin(uint i [[vertex_id]],
                    const device Vertex *vertices [[buffer(0)]],
                    const device ushort4 *indices [[buffer(1)]],
                    const device float4x4 *palette [[buffer(2)]],
                    constant float4x4 &camera [[buffer(3)]]) {
    Vertex v = vertices[i];
    Sample s = evaluate(v, indices[i], palette, camera);
    return Varying{s.clip, v.tint};
}

fragment float4 shade(Varying v [[stage_in]]) { return v.tint; }

// Diagnostic dispatch. One write per source vertex, even when the draw
// shares vertices across triangles. No writes from the raster pipeline.
kernel void inspect(uint i [[thread_position_in_grid]],
                    const device Vertex *vertices [[buffer(0)]],
                    const device ushort4 *indices [[buffer(1)]],
                    const device float4x4 *palette [[buffer(2)]],
                    constant float4x4 &camera [[buffer(3)]],
                    device Sample *points [[buffer(4)]]) {
    points[i] = evaluate(vertices[i], indices[i], palette, camera);
}
