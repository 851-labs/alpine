#include "pennant.h"
#include "pennant_reference.hpp"
#include "metal_mask.hpp"
#include "../platform/metal/probe.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace {
constexpr unsigned width = 640, height = 480;
constexpr uint16_t expected[] = {0,1,2, 2,1,3, 2,3,4, 4,3,5};

struct Packet {
    float vertex[72]{}, palette[64]{}, clip[16]{};
    uint16_t joints[24]{}, indices[12]{};

    bool fill(double phase) {
        return pennant_frame(phase, vertex, 72, joints, 24, indices, 12,
                             palette, 64, clip, 16) == 1;
    }

    // Evaluate exactly the packed values a graphics API will receive.
    bool evaluate(float *samples) const {
        if (!std::equal(std::begin(indices), std::end(indices), expected)) return false;
        for (int i=0; i<6; ++i) {
            const float *v = vertex+12*i;
            float *world = samples+8*i;
            std::fill_n(world, 8, 0.f);
            for (int j=0; j<4; ++j) {
                unsigned joint = joints[4*i+j];
                if (joint>=4 || !(v[4+j]>=0 && v[4+j]<=1)) return false;
                for (int col=0; col<4; ++col)
                    for (int row=0; row<4; ++row)
                        world[row] += v[4+j]*palette[16*joint+4*col+row]*v[col];
            }
            for (int col=0; col<4; ++col)
                for (int row=0; row<4; ++row)
                    world[4+row] += clip[4*col+row]*world[col];
        }
        return true;
    }
};

bool compare(const float *points, int frame, const char *stage) {
    double worst[2]{};
    for (int i=0; i<6; ++i) {
        const auto s = metal_reference::skin(frame,i);
        const auto c = metal_reference::vertex(frame,i);
        const double ref[] = {s.x,s.y,s.z,s.w, c.x,c.y,c.z,c.w};
        for (int j=0; j<8; ++j) {
            double value = points[8*i+j];
            double error = std::abs(value-ref[j]);
            if (!(error <= 0.00001)) {
                if (stage) std::fprintf(stderr,
                    "%s frame=%d vertex=%d %s[%d] expected=%.9g actual=%.9g\n",
                    stage, frame, i, j<4 ? "skin" : "clip", j%4, ref[j], value);
                return false;
            }
            worst[j/4] = std::max(worst[j/4],error);
        }
    }
    if (stage) std::printf("%s frame=%d vertices=6 max_skin_error=%.9g max_clip_error=%.9g\n",
                           stage,frame,worst[0],worst[1]);
    return true;
}

// An axis-aligned rectangle of known coverage. Deliberately remove a
// center pixel on the join, add an outside pixel and reject a blank mask.
bool mask_controls() {
    const double ndc[6][2] = {{-.5,-.5},{.5,-.5},{-.5,0},{.5,0},{-.5,.5},{.5,.5}};
    unsigned char pixels[32*32*4]{};
    auto check = [&] { return metal_mask::check(pixels,32,32,ndc,false); };
    if (check()) return false;
    for (int y=8; y<24; ++y)
        for (int x=8; x<24; ++x) pixels[4*(32*y+x)+3]=255;
    if (!check()) return false;
    pixels[3]=255;
    if (check()) return false;
    pixels[3]=0;
    pixels[4*(32*16+16)+3]=0;
    return !check();
}

bool negative_controls(const Packet &p) {
    float samples[48];
    Packet bad = p;
    // Lose the last joint on the top row.
    bad.vertex[12*4+7] = 0;
    if (!bad.evaluate(samples) || compare(samples,1,nullptr)) return false;
    bad = p;
    std::swap(bad.clip[3],bad.clip[12]);
    if (!bad.evaluate(samples) || compare(samples,1,nullptr)) return false;
    bad = p;
    bad.joints[0] = 4;
    return !bad.evaluate(samples);
}

#ifdef ALPINE_METAL
bool capture(const Packet &p, int frame, const char *directory) {
    float points[48]{};
    std::vector<unsigned char> rgba(width*height*4);
    alpine::metal::Mesh mesh{6,4,12,p.vertex,p.joints,p.indices,p.palette,p.clip};
    if (!alpine::metal::probe("platform/metal/skin.metal",mesh,width,height,points,rgba.data()) ||
        !compare(points,frame,"Metal")) return false;
    double ndc[6][2];
    for (int i=0; i<6; ++i) {
        auto c = metal_reference::vertex(frame,i);
        ndc[i][0] = c.x/c.w;
        ndc[i][1] = c.y/c.w;
    }
    if (!metal_mask::check(rgba.data(),width,height,ndc)) return false;
    unsigned warm = 0, cool = 0;
    for (size_t j=0; j<rgba.size(); j+=4) {
        if (!rgba[j+3]) continue;
        warm += rgba[j] > rgba[j+2]+40;
        cool += rgba[j+2] > rgba[j]+40;
    }
    if (warm<100 || cool<100) {
        std::fprintf(stderr,"missing tint frame=%d warm=%u cool=%u\n",frame,warm,cool);
        return false;
    }
    // Alpha serves as a coverage mask. Save the actual RGB including the clear color.
    std::string name = std::string(directory)+"/pennant-"+std::to_string(frame)+".ppm";
    std::ofstream out(name,std::ios::binary);
    out << "P6\n" << width << ' ' << height << "\n255\n";
    for (size_t i=0; i<rgba.size(); i+=4)
        out.write(reinterpret_cast<const char *>(rgba.data()+i),3);
    out.close();
    if (!out) return false;
    std::printf("Metal capture %s warm=%u cool=%u\n",name.c_str(),warm,cool);
    return true;
}
#endif
} // namespace

int main(int argc, char **argv) {
#ifdef ALPINE_METAL
    if (argc!=2) return 2;
#else
    (void)argc;
    (void)argv;
#endif
    if (!mask_controls()) return 1;
    Packet p;
    if (p.fill(-1) || p.fill(2) || pennant_last_trap_code()) return 1;
    for (int frame=0; frame<=1; ++frame) {
        float samples[48];
        if (!p.fill(frame) || !p.evaluate(samples) || !compare(samples,frame,"CPU")) return 1;
        if (frame==1 && !negative_controls(p)) return 1;
#ifdef ALPINE_METAL
        if (!capture(p,frame,argv[1])) return 1;
#endif
    }
#ifdef ALPINE_METAL
    std::puts("PASS Metal readback and two raster frames");
#else
    std::puts("PASS Blood packet and negative controls (CPU only)");
#endif
}
