#include "pennant.h"
#include "pennant_reference.hpp"
#include "metal_mask.hpp"
#include "../platform/metal/probe.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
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

// Probe a pixel near each triangle centroid. Depth is linear in screen
// coordinates. Tint is perspective-correct, with weights divided by clip W.
struct Pixel {
    size_t index;
    double z;
    double rgb[3];
};

Pixel reference_pixel(int frame, int t) {
    const double tint[][3] = {{.06,.79,.84},{1,.32,.17},{1,.79,.17}};
    double x[3], y[3], z[3], w[3];
    for (int j=0; j<3; ++j) {
        auto c = metal_reference::vertex(frame,expected[3*t+j]);
        x[j] = width*(1+c.x/c.w)*.5;
        y[j] = height*(1-c.y/c.w)*.5;
        z[j] = c.z/c.w;
        w[j] = c.w;
    }
    const unsigned u = unsigned((x[0]+x[1]+x[2])/3);
    const unsigned v = unsigned((y[0]+y[1]+y[2])/3);
    if (u>=width || v>=height) std::abort();
    const double dx=u+.5-x[0],dy=v+.5-y[0];
    const double a=x[1]-x[0], b=x[2]-x[0], c=y[1]-y[0], d=y[2]-y[0];
    const double s=(d*dx-b*dy)/(a*d-b*c), r=(a*dy-c*dx)/(a*d-b*c);
    double lambda[] = {1-s-r,s,r};
    Pixel out{v*width+u,0,{}};
    double sum=0;
    for (int j=0; j<3; ++j) {
        out.z += lambda[j]*z[j];
        const double weight=lambda[j]/w[j];
        sum += weight;
        for (int k=0; k<3; ++k)
            out.rgb[k] += weight*tint[expected[3*t+j]/2][k];
    }
    for (auto &channel : out.rgb) channel *= 255/sum;
    return out;
}

bool matches(const Pixel &p, float z, const unsigned char *rgb) {
    if (!(std::abs(p.z-z)<=1e-5)) return false;
    for (int i=0; i<3; ++i) if (!(std::abs(p.rgb[i]-rgb[i])<=2)) return false;
    return true;
}

bool pixel_controls(int frame) {
    for (int t=0;t<4;++t) {
        const auto p=reference_pixel(frame,t);
        unsigned char rgb[3];
        for (int k=0; k<3; ++k) rgb[k]=std::lround(p.rgb[k]);
        if (!matches(p,float(p.z),rgb) || matches(p,1.f,rgb)) return false;
        std::swap(rgb[0],rgb[2]);
        if (matches(p,float(p.z),rgb)) return false;
    }
    return true;
}

#ifdef ALPINE_METAL
bool capture(const Packet &p, int frame, const char *directory) {
    float points[48]{};
    std::vector<unsigned char> rgba(width*height*4);
    std::vector<float> depth(width*height);
    alpine::metal::Mesh mesh{6,4,12,p.vertex,p.joints,p.indices,p.palette,p.clip};
    if (!alpine::metal::probe("platform/metal/skin.metal",mesh,width,height,points,rgba.data(),depth.data()) ||
        !compare(points,frame,"Metal")) return false;
    double ndc[6][2];
    for (int i=0; i<6; ++i) {
        auto c = metal_reference::vertex(frame,i);
        ndc[i][0] = c.x/c.w;
        ndc[i][1] = c.y/c.w;
    }
    if (!metal_mask::check(rgba.data(),width,height,ndc)) return false;
    for (int t=0; t<4; ++t) {
        const auto q=reference_pixel(frame,t);
        const auto rgb=rgba.data()+4*q.index;
        if (!matches(q,depth[q.index],rgb)) {
            std::fprintf(stderr, "frame=%d triangle=%d pixel=%zu depth=%.8g expected=%.8g "
                "rgb=%u,%u,%u expected=%.2f,%.2f,%.2f\n", frame,t,q.index,depth[q.index],
                q.z,unsigned(rgb[0]),unsigned(rgb[1]),unsigned(rgb[2]),q.rgb[0],q.rgb[1],q.rgb[2]);
            return false;
        }
    }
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
        if (!pixel_controls(frame) || !p.fill(frame) || !p.evaluate(samples) || !compare(samples,frame,"CPU")) return 1;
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
