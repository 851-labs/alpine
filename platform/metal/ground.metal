
// Compile together with packed.metal. The caster uses the same skin function
// as the main pass, replacing the camera with an orthographic light matrix.
struct Ground {
    float4x4 sun;
    float4 eyeHeight;
    float4 rayBias;
    float4 dx;
    float4 dy;
    float4 dark;
    float4 lit;
};
static_assert(sizeof(Ground)==160,"ground constants");

vertex float4 ground_cast(uint i [[vertex_id]],
                    const device float4 *shapes [[buffer(0)]],
                    const device Vertex *vertices [[buffer(1)]],
                    const device float4x4 *palette [[buffer(2)]],
                    constant Ground &g [[buffer(3)]],
                    const device float *controls [[buffer(4)]]) {
    return evaluate(vertices[i],shapes,palette,g.sun,controls).clip;
}

vertex float4 ground_screen(uint i [[vertex_id]]) {
    return float4(i==1 ? 3.0f : -1.0f,i==2 ? 3.0f : -1.0f,1.0f,1.0f);
}

fragment float4 ground_shade(float4 pixel [[position]],
                             constant Ground &g [[buffer(0)]],
                             depth2d<float> shadow [[texture(0)]]) {
    float3 ray=g.rayBias.xyz+pixel.x*g.dx.xyz+pixel.y*g.dy.xyz;
    if (ray.y>=-1e-8f) discard_fragment();
    float3 p=g.eyeHeight.xyz+ray*((g.eyeHeight.w-g.eyeHeight.y)/ray.y);
    float3 clip=(g.sun*float4(p,1.0f)).xyz;
    float side=float(shadow.get_width());
    float2 uv=(clip.xy*float2(0.5f,-0.5f)+0.5f)*side-0.5f;
    float2 start=floor(uv);
    float2 f=uv-start;
    constexpr sampler test(coord::normalized,address::clamp_to_edge,filter::nearest,
                           compare_func::less_equal);
    float vis=0;
    for (int y=0;y<2;++y) for (int x=0;x<2;++x) {
        float2 tap=start+float2(x,y);
        float z=clip.z-g.rayBias.w+dot(tap-uv,float2(g.dx.w,g.dy.w));
        // An offset tap can lie beyond the far plane even for a receiver
        // inside the volume. Empty depth 1 must still pass the comparison.
        z=min(z,1.0f);
        float lit=1;
        if (all(tap>=0.0f) && all(tap<side))
            lit=shadow.sample_compare(test,(tap+0.5f)/side,z,level(0.0f));
        vis+=lit*(x ? f.x : 1.0f-f.x)*(y ? f.y : 1.0f-f.y);
    }
    // Preserve zero alpha for independent silhouette verification.
    return float4(mix(g.dark.xyz,g.lit.xyz,vis),0.0f);
}
