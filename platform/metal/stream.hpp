#pragma once

#include "packed.hpp"
#include <memory>

namespace alpine::metal {

// One immutable packed mesh per stream. Only these inputs change on submit.
// All sizes are element counts. Each pair is (first index, number of indices).
struct Submission {
    const float *palette, *camera, *controls;
    size_t paletteFloats, cameraFloats, controlFloats;
    const uint32_t *pairs;
    size_t words;
};

struct Readback {
    float *samples, *depth;
    uint8_t *rgba;
    size_t sampleFloats, depthFloats, rgbaBytes;
};

// Single encoder thread. The client chooses when to retire each ticket.
// Failed requests leave outstanding slots alone. A backend read error always
// retires its command. Discard the result on any error.
class Stream {
public:
    static constexpr unsigned slots=3;
    virtual ~Stream()=default;
    Stream(const Stream&)=delete;
    Stream& operator=(const Stream&)=delete;

    bool submit(unsigned slot, uint64_t ticket, const Submission& in) {
        if (slot>=slots || pending[slot] || ticket<=last ||
            !in.palette || !in.camera || !in.controls ||
            in.paletteFloats!=16*bones || in.cameraFloats!=16 || in.controlFloats!=controls ||
            (in.words && !in.pairs) || in.words%2 || in.words/2>elements/3) return false;
        size_t end=0;
        for (size_t i=0;i<in.words;i+=2) {
            const size_t first=in.pairs[i], n=in.pairs[i+1];
            if (first<end || first%3 || !n || n%3 || first>elements || n>elements-first)
                return false;
            end=first+n;
        }
        if (!encode(slot,in)) return false;
        pending[slot]=last=ticket;
        return true;
    }

    bool read(unsigned slot, uint64_t ticket, const Readback& out) {
        if (slot>=slots || !ticket || pending[slot]!=ticket ||
            !out.samples || !out.rgba || !out.depth || out.sampleFloats!=12*vertices ||
            out.depthFloats!=pixels || out.rgbaBytes!=4*pixels) return false;
        const bool ok=collect(slot,out);
        pending[slot]=0;
        return ok;
    }

protected:
    Stream(const PackedMesh& m,unsigned width,unsigned height)
        : vertices(m.count),bones(m.bones),controls(m.controlCount),
          elements(m.elements),pixels(size_t(width)*height) {}
private:
    virtual bool encode(unsigned,const Submission&)=0;
    virtual bool collect(unsigned,const Readback&)=0;
    const size_t vertices,bones,controls,elements,pixels;
    uint64_t pending[slots]{},last=0;
};

// Copies the immutable vertices, indices and shape records at creation.
// Submit copies the dynamic data and consumes the draw list before returning.
std::unique_ptr<Stream> open_stream(const char *shader,const PackedMesh& mesh,
                                   unsigned width,unsigned height);

}
