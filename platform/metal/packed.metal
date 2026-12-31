#include <metal_stdlib>
using namespace metal;

// The vertex stream uses packed triples. A native float3 would move the
// joint indices and subsequent fields to different offsets.
struct Vertex {
    packed_float3 point;
    uchar4 joints;
    packed_float3 normal;
    uint first;
    packed_float3 tint;
    uint count;
    float2 uv;
    ushort4 weights;
};
static_assert(sizeof(Vertex) == 64, "packed vertex stride");

struct Sample { float4 world; float4 normal; float4 clip; };
struct Varying { float4 position [[position]]; float3 light; };

inline Sample evaluate(Vertex v, const device float4 *shapes,
                       const device float4x4 *palette, constant float4x4 &camera,
                       const device float *controls) {
    float3 p = float3(v.point);
    for (uint i=0; i<v.count; ++i) {
        float4 shape = shapes[v.first+i];
        p += shape.xyz * controls[uint(shape.w)];
    }
    float3 pos = float3(0.0f);
    float3 n = float3(0.0f);
    for (uint i=0; i<4; ++i) {
        float weight = float(v.weights[i]) / 65535.0f;
        float4x4 joint = palette[v.joints[i]];
        pos += (joint * float4(p,1.0f)).xyz * weight;
        n += (joint * float4(float3(v.normal),0.0f)).xyz * weight;
    }
    float4 world = float4(pos,1.0f);
    return Sample{world, float4(normalize(n),0.0f), camera * world};
}

vertex Varying packed_skin(uint i [[vertex_id]],
                    const device float4 *shapes [[buffer(0)]],
                    const device Vertex *vertices [[buffer(1)]],
                    const device float4x4 *palette [[buffer(2)]],
                    constant float4x4 &camera [[buffer(3)]],
                    const device float *controls [[buffer(4)]]) {
    Vertex v = vertices[i];
    Sample s = evaluate(v,shapes,palette,camera,controls);
    float3 n = s.normal.xyz;
    float sun = max(0.0f,dot(n,float3(0.24f,0.8f,0.55f)));
    float rim = max(0.0f,dot(n,float3(-0.95f,0.2f,0.22f)));
    float3 light = float3(v.tint)*(0.28f+0.8f*sun) + float3(0.05f,0.3f,0.47f)*rim*rim;
    return Varying{s.clip,light};
}

fragment float4 packed_shade(Varying v [[stage_in]]) {
    return float4(sqrt(saturate(v.light)),1.0f);
}

kernel void packed_inspect(uint i [[thread_position_in_grid]],
                    const device float4 *shapes [[buffer(0)]],
                    const device Vertex *vertices [[buffer(1)]],
                    const device float4x4 *palette [[buffer(2)]],
                    constant float4x4 &camera [[buffer(3)]],
                    const device float *controls [[buffer(4)]],
                    device Sample *points [[buffer(5)]]) {
    points[i] = evaluate(vertices[i],shapes,palette,camera,controls);
}
