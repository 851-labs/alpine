#pragma once
#include <alpine/raster.hpp>

namespace sample {
using alpine::Vec3;
using Color = std::uint32_t;
constexpr double tau = 6.283185307179586;
constexpr Color ivory=0xffefc6, teal=0x106177, ink=0x183553, red=0xf54e2a, gold=0xffbc23;

inline Color mix(Color a,Color b,double t) {
    t=std::clamp(t,0.,1.);
    auto channel=[&](int shift) {
        unsigned x=(a>>shift)&255, y=(b>>shift)&255;
        return unsigned(x*(1-t)+y*t+.5)<<shift;
    };
    return channel(16)|channel(8)|channel(0);
}

struct Geometry {
    alpine::Raster& image;
    alpine::Camera camera;
    double time;
    unsigned seed=1128;
    Geometry(alpine::Raster& image,alpine::Camera camera,double time)
        : image(image),camera(camera),time(time) {}
    double random() { seed=1664525u*seed+1013904223u; return (seed>>8)/16777216.; }

    Color haze(Vec3 p,Color c) const {
        double d=camera.view(p).z;
        return mix(c,0xd1e6de,std::min(.87,(d-16)*.010));
    }
    void tri(Vec3 a,Vec3 b,Vec3 c,Color color) {
        image.triangle(a,b,c,haze((a+b+c)/3,color));
    }
    void quad(Vec3 a,Vec3 b,Vec3 c,Vec3 d,Color color) {
        color=haze((a+c)*.5,color);
        image.triangle(a,b,c,color);
        image.triangle(a,c,d,color);
    }
    void box(Vec3 p,Vec3 half,Color color) {
        Vec3 x{half.x,0,0},y{0,half.y,0},z{0,0,half.z};
        quad(p-y-x-z,p-y+x-z,p+y+x-z,p+y-x-z,mix(color,ink,.29));
        quad(p-y-x+z,p-y+x+z,p+y+x+z,p+y-x+z,mix(color,ivory,.09));
        quad(p-y-x-z,p-y-x+z,p+y-x+z,p+y-x-z,mix(color,ink,.1));
        quad(p-y+x-z,p-y+x+z,p+y+x+z,p+y+x-z,mix(color,ink,.46));
        quad(p+y-x-z,p+y-x+z,p+y+x+z,p+y+x-z,color);
        quad(p-y-x-z,p-y-x+z,p-y+x+z,p-y+x-z,mix(color,ink,.65));
    }
    void tube(Vec3 base,double r,double top,double height,Color color,int sides=10) {
        Vec3 cap=base+Vec3{0,height,0};
        auto radial=[&](int i) { return Vec3{std::sin(i*tau/sides),0,std::cos(i*tau/sides)}; };
        for (int i=0;i<sides;++i) {
            Vec3 a=radial(i), b=radial(i+1);
            double shadow=.29+.32*a.x-.03*a.z;
            quad(base+a*r,base+b*r,cap+b*top,cap+a*top,mix(color,ink,shadow));
            if (top>0) tri(cap+a*top,cap+b*top,cap,color);
        }
    }
    void ellipse(Vec3 p,double x,double z,Color color) {
        auto point=[&](int i){return p+Vec3{x*std::sin(tau*i/24),0,z*std::cos(tau*i/24)};};
        for(int i=0;i<24;++i) tri(p,point(i),point(i+1),color);
    }
};
}
