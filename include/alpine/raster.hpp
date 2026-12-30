#pragma once
#include <alpine/space.hpp>
#include <cstdint>
#include <vector>

namespace alpine {
// Optional, CPU-only triangle target. Colors are 0x00RRGGBB. Camera-space
// near clipping precedes projection. Interpolate reciprocal Z in screen space.
class Raster {
    std::vector<double> depth_;
    Camera camera_;
    double focal_ = 1;

    Vec3 project(Vec3 p) const {
        double iz = 1/p.z;
        return {width*.5 + p.x*focal_*iz, height*.5 - p.y*focal_*iz, iz};
    }
    void fill(Vec3 a, Vec3 b, Vec3 c, std::uint32_t color) {
        double area = (b.x-a.x)*(c.y-a.y) - (b.y-a.y)*(c.x-a.x);
        if (std::abs(area) < 1e-9) return;
        int x0 = int(std::clamp(std::min({a.x,b.x,c.x}),0.,double(width)));
        int x1 = int(std::clamp(std::max({a.x,b.x,c.x})+1,0.,double(width)));
        int y0 = int(std::clamp(std::min({a.y,b.y,c.y}),0.,double(height)));
        int y1 = int(std::clamp(std::max({a.y,b.y,c.y})+1,0.,double(height)));
        double ux=(c.y-a.y)/area, uy=(a.x-c.x)/area;
        double vx=(a.y-b.y)/area, vy=(b.x-a.x)/area;
        for (int y=y0; y<y1; ++y) {
            double u=ux*(x0+.5-a.x)+uy*(y+.5-a.y);
            double v=vx*(x0+.5-a.x)+vy*(y+.5-a.y);
            int i=y*width+x0;
            for (int x=x0; x<x1; ++x,++i,u+=ux,v+=vx) {
                if (u < -1e-9 || v < -1e-9 || u+v > 1.000000001) continue;
                double iz = a.z + u*(b.z-a.z) + v*(c.z-a.z);
                if (iz > depth_[i]) {
                    depth_[i] = iz;
                    pixels[i] = color;
                }
            }
        }
    }

public:
    const int width, height;
    std::vector<std::uint32_t> pixels;

    Raster(int w, int h) : depth_(w*h), width(w), height(h), pixels(w*h) {}
    void begin(Camera camera, std::uint32_t background = 0) {
        camera_ = camera;
        focal_ = camera.focal_length(height);
        std::fill(pixels.begin(), pixels.end(), background);
        std::fill(depth_.begin(), depth_.end(), 0.);
    }
    // Screen-space overlay. Draw after opaque geometry.
    void rect(int x, int y, int w, int h, std::uint32_t color) {
        int left = std::clamp(x,0,width), right = std::clamp(x+w,0,width);
        if (right<=left) return;
        for (int row=std::max(y,0); row<std::min(y+h,height); ++row)
            std::fill(pixels.begin()+row*width+left, pixels.begin()+row*width+right, color);
    }

    void triangle(Vec3 a, Vec3 b, Vec3 c, std::uint32_t color) {
        Vec3 points[] = {camera_.view(a), camera_.view(b), camera_.view(c)};
        double near_z = camera_.near_plane;
        Vec3 poly[4], prev = points[2];
        int count = 0;
        for (auto p : points) {
            if ((prev.z >= near_z) != (p.z >= near_z)) {
                auto clip = prev + (p-prev)*((near_z-prev.z)/(p.z-prev.z));
                clip.z = near_z;
                poly[count++] = project(clip);
            }
            if (p.z >= near_z) poly[count++] = project(p);
            prev = p;
        }
        for (int i=2;i<count;++i) fill(poly[0],poly[i-1],poly[i],color);
    }
};
}
