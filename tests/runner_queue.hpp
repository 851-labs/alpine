#pragma once

#include "../platform/metal/stream.hpp"
#ifdef ALPINE_RUNNER_LIGHT
#include "runner_ground.hpp"
#endif

// Delayed software consumer for the exact submission and readback contract.
// Keep a private snapshot of the mesh and copy each set of frame inputs.
// Defer the Blood calls until collection to expose lifetime mistakes.
class SoftwareQueue final : public alpine::metal::Stream {
    struct Pending {
        std::vector<float> palette,camera,controls,ground;
        std::vector<uint32_t> indices,casters;
    };
    Pending frames[slots];
    const std::vector<Vertex> vertices;
    const std::vector<float> shapes;
    const std::vector<uint32_t> indices;

    bool encode(unsigned slot,const alpine::metal::Submission& in) override {
        auto& frame=frames[slot];
        frame.palette.assign(in.palette,in.palette+in.paletteFloats);
        frame.camera.assign(in.camera,in.camera+in.cameraFloats);
        frame.controls.assign(in.controls,in.controls+in.controlFloats);
        if (in.ground) frame.ground.assign(in.ground,in.ground+in.groundFloats);
        auto expand=[&](alpine::metal::DrawList list,std::vector<uint32_t>& dst) {
            dst.clear();
            for (size_t i=0;i<list.words;i+=2) {
                const auto start=indices.begin()+list.pairs[i];
                dst.insert(dst.end(),start,start+list.pairs[i+1]);
            }
        };
        expand(in.main_list(),frame.indices);
        if (in.ground) expand(in.light_list(),frame.casters);
        return true;
    }

    bool collect(unsigned slot,const alpine::metal::Readback& out) override {
        const auto& f=frames[slot];
        if (runner_evaluate(vertices.data(),vertices.size(),shapes.data(),shapes.size(),
                f.controls.data(),f.controls.size(),f.palette.data(),f.palette.size(),
                f.camera.data(),f.camera.size(),out.samples,out.sampleFloats)!=1) return false;
        const auto src=f.indices.empty() ? indices.data() : f.indices.data();
        if (runner_subset(vertices.data(),vertices.size(),src,f.indices.size(),out.samples,
                   out.sampleFloats,out.rgba,out.rgbaBytes,out.depth,out.depthFloats)!=1) return false;
#ifdef ALPINE_RUNNER_LIGHT
        if (out.shadow) return ground_reference(f.ground.data(),out.samples,f.casters.data(),f.casters.size(),
                                                out.shadow,out.rgba);
#endif
        return !out.shadow;
    }
public:
    explicit SoftwareQueue(const Frame& f,bool ground=false)
        : Stream(f.packet(),640,480,ground ? 256 : 0),vertices(f.vertices),shapes(f.shapes),indices(f.indices) {}
};
