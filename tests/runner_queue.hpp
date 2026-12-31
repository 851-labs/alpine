#pragma once

#include "../platform/metal/stream.hpp"

// Delayed software consumer for the exact submission and readback contract.
// Keep a private snapshot of the mesh and copy each set of frame inputs.
// Defer the Blood calls until collection to expose lifetime mistakes.
class SoftwareQueue final : public alpine::metal::Stream {
    struct Pending {
        std::vector<float> palette,camera,controls;
        std::vector<uint32_t> indices;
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
        frame.indices.clear();
        for (size_t i=0;i<in.words;i+=2) {
            const auto start=indices.begin()+in.pairs[i];
            frame.indices.insert(frame.indices.end(),start,start+in.pairs[i+1]);
        }
        return true;
    }

    bool collect(unsigned slot,const alpine::metal::Readback& out) override {
        const auto& f=frames[slot];
        if (runner_evaluate(vertices.data(),vertices.size(),shapes.data(),shapes.size(),
                f.controls.data(),f.controls.size(),f.palette.data(),f.palette.size(),
                f.camera.data(),f.camera.size(),out.samples,out.sampleFloats)!=1) return false;
        const auto src=f.indices.empty() ? indices.data() : f.indices.data();
        return runner_subset(vertices.data(),vertices.size(),src,f.indices.size(),out.samples,
                   out.sampleFloats,out.rgba,out.rgbaBytes,out.depth,out.depthFloats)==1;
    }
public:
    explicit SoftwareQueue(const Frame& f)
        : Stream(f.packet(),640,480),vertices(f.vertices),shapes(f.shapes),indices(f.indices) {}
};
