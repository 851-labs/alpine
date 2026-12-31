#pragma once

#include "runner_pixels.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace runner_light_ref {
struct Vec {
    double x,y,z;
    Vec operator+(Vec b) const { return {x+b.x,y+b.y,z+b.z}; }
    Vec operator-(Vec b) const { return {x-b.x,y-b.y,z-b.z}; }
    Vec operator*(double k) const { return {x*k,y*k,z*k}; }
    double dot(Vec b) const { return x*b.x+y*b.y+z*b.z; }
    Vec cross(Vec b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
    Vec unit() const { return *this*(1.0/std::sqrt(dot(*this))); }
};

struct Light {
    Vec x,y,z;
    Vec project(Vec p) const {
        const Vec q=p-Vec{0,0.9,0};
        return {q.dot(x)/1.5,-q.dot(y)/1.5,(2-q.dot(z))/4};
    }
};
} // namespace runner_light_ref

static void check_light(Frame& f,const std::string& dir) {
    using runner_light_ref::Vec;
    using runner_light_ref::Light;
    using runner_ref::pixels::Point;
    constexpr int w=640,h=480,n=256;
    constexpr double pi=3.14159265358979323846;
    const float poison=std::numeric_limits<float>::quiet_NaN();
    std::vector<std::uint8_t> base(w*h*4),rgba,mask(n*n*4);
    std::vector<float> depth(w*h),shadow(n*n),stale;
    std::vector<runner_ref::Sample> projected(f.ref.size());
    std::vector<Point> texels(f.ref.size());
    std::vector<double> reference(n*n);
    std::array<float,16> matrix{};

    // Unproject top-left pixel centers independently of the supplied camera.
    const Vec eye{3.15,1.36,2.35};
    const Vec forward=(Vec{0,.95,.08}-eye).unit();
    const Vec right=forward.cross({0,1,0}).unit();
    const Vec up=right.cross(forward);
    const double scale=2*std::tan(16*pi/180)/h;
    struct Probe { int pixel; Vec ground; };
    std::vector<Probe> probes;
    for (int y=2;y<h;y+=4) for (int x=2;x<w;x+=4) {
        const Vec ray=forward+right*((x+.5-w*.5)*scale)+up*((h*.5-y-.5)*scale);
        if (ray.y<0) probes.push_back({y*w+x,eye+ray*((-.08-eye.y)/ray.y)});
    }

    auto agrees=[&](const std::vector<float>& map) {
        for (int i=0;i<n*n;++i) mask[4*i+3]=map[i]<1.f ? 255 : 0;
        return runner_ref::coverage(projected.data(),projected.size(),f.indices.data(),
                                    f.indices.size(),mask.data(),map.data(),n,n,false);
    };

    double maxMatrix=0,maxProjection=0;
    std::size_t lit=0,dark=0,body=0,shadowHits=0;
    int darkFrames=0;
    for (int t=0;t<240;++t) {
        const double phase=t/240.0;
        f.pose((t%24)/24.0);
        require(runner_preview(f.vertices.data(),f.vertices.size(),f.indices.data(),f.indices.size(),
                               f.samples.data(),f.samples.size(),base.data(),base.size(),
                               depth.data(),depth.size())==1,"light base preview");
        rgba=base;
        matrix.fill(poison);
        std::fill(shadow.begin(),shadow.end(),poison);
        if (t==0) {
            auto reject=[&](double badPhase,std::size_t count) {
                require(runner_light(badPhase,f.samples.data(),f.samples.size(),f.indices.data(),
                                     f.indices.size(),matrix.data(),matrix.size(),shadow.data(),count,
                                     rgba.data(),rgba.size())==0 && !blood_last_trap_code(),
                        "invalid light input");
                const auto untouched=[](float x){return std::isnan(x);};
                require(rgba==base && std::all_of(matrix.begin(),matrix.end(),untouched) &&
                        std::all_of(shadow.begin(),shadow.end(),untouched),"partial light output");
            };
            reject(poison,shadow.size());
            reject(phase,shadow.size()-1);
            const auto last=f.indices.back();
            f.indices.back()=uint32_t(f.ref.size());
            reject(phase,shadow.size());
            f.indices.back()=last;
        }
        require(runner_light(phase,f.samples.data(),f.samples.size(),f.indices.data(),f.indices.size(),
                             matrix.data(),matrix.size(),shadow.data(),shadow.size(),
                             rgba.data(),rgba.size())==1,"light export");

        const double angle=2*pi*phase;
        const Vec z=Vec{std::cos(angle),1.35,std::sin(angle)}.unit();
        const Vec y=z.cross({1,0,0}).unit();
        const Light light{y.cross(z),y,z};
        // Project the world origin and unit displacements to recover all
        // columns, including the translation and homogeneous bottom row.
        const Vec origin=light.project({0,0,0});
        const Vec columns[]={light.project({1,0,0})-origin,light.project({0,1,0})-origin,
                             light.project({0,0,1})-origin,origin};
        for (int c=0;c<4;++c) {
            const Vec a=columns[c];
            const double expected[]={a.x,a.y,a.z,c==3 ? 1.0 : 0.0};
            for (int r=0;r<4;++r) {
                const double error=std::abs(matrix[4*c+r]-expected[r]);
                if (!(error<=1e-6))
                    std::fprintf(stderr,"light tick=%d matrix[%d,%d] error=%g\n",t,r,c,error);
                require(error<=1e-6,"light matrix");
                maxMatrix=std::max(maxMatrix,error);
            }
        }
        for (std::size_t i=0;i<f.ref.size();++i) {
            const double* p=f.ref[i].position;
            const Vec a=light.project({p[0],p[1],p[2]});
            projected[i]={{},{},{a.x,a.y,a.z,1}};
            texels[i]={(1+a.x)*n*.5,(1-a.y)*n*.5,a.z};
            for (int r=0;r<4;++r) {
                double actual=0;
                for (int c=0;c<4;++c)
                    actual+=double(matrix[4*c+r])*f.samples[12*i+c];
                const double error=std::abs(actual-projected[i].clip[r]);
                if (!(error<=1e-5))
                    std::fprintf(stderr,"light tick=%d vertex=%zu component=%d error=%g\n",t,i,r,error);
                require(error<=1e-5,"light vertex projection");
                maxProjection=std::max(maxProjection,error);
            }
        }
        if (!agrees(shadow)) {
            std::fprintf(stderr,"light tick=%d shadow mismatch\n",t);
            require(false,"shadow coverage or depth");
        }
        shadowHits+=std::count_if(shadow.begin(),shadow.end(),[](float d){return d<1.f;});
        if (t==0) {
            stale=shadow;
            auto flipped=shadow;
            for (int row=0;row<n;++row)
                std::copy_n(shadow.data()+row*n,n,flipped.data()+(n-1-row)*n);
            require(!agrees(flipped),"vertically flipped shadow accepted");
        }
        // Same pose, different light. Rebuild the alpha mask for each map.
        if (t==48) require(!agrees(stale),"stale shadow accepted");

        for (int i=0;i<w*h;++i) {
            const auto* before=base.data()+4*i;
            const auto* after=rgba.data()+4*i;
            if (before[3]!=after[3] || (before[3] && !std::equal(before,before+3,after))) {
                std::fprintf(stderr,"light tick=%d pixel=(%d,%d)\n",t,i%w,i/w);
                require(false,"light changed alpha or body RGB");
            }
            body+=before[3]!=0;
        }

        // Rebuild depth from the independent geometry. Never derive the
        // expected floor color from the returned map or the rendered RGB.
        std::fill(reference.begin(),reference.end(),1.0);
        for (std::size_t i=0;i<f.indices.size();i+=3)
            runner_ref::pixels::raster(texels[f.indices[i]],texels[f.indices[i+1]],
                                       texels[f.indices[i+2]],n,n,reference.data());
        const auto oldLit=lit,oldDark=dark;
        for (const auto& probe:probes) {
            const int i=probe.pixel;
            if (base[4*i+3]) continue;
            const Vec a=light.project(probe.ground);
            const double u=(1+a.x)*n*.5,v=(1-a.y)*n*.5;
            // Stay away from the filter footprint, clipping and depth bias.
            // Clear neighborhoods are lit. Every blocker must be at least
            // 8 cm nearer the light for a fully occluded sample.
            if (u<3 || v<3 || u>=n-3 || v>=n-3 || a.z<=0 || a.z>=1) continue;
            bool clear=true,blocked=true;
            for (int dy=-3;dy<=3 && (clear || blocked);++dy) {
                for (int dx=-3;dx<=3;++dx) {
                    const double d=reference[(int(v)+dy)*n+int(u)+dx];
                    clear=clear && d==1;
                    blocked=blocked && d<a.z-.02;
                }
            }
            if (!clear && !blocked) continue;
            const int expected[]={clear ? 134 : 34,clear ? 165 : 50,clear ? 194 : 66};
            for (int k=0;k<3;++k) {
                const int actual=rgba[4*i+k];
                if (actual!=expected[k]) {
                    std::fprintf(stderr,"light tick=%d floor=(%d,%d) channel=%d expected=%d actual=%d\n",
                                 t,i%w,i/w,k,expected[k],actual);
                    require(false,"ground illumination");
                }
            }
            lit+=clear;
            dark+=blocked;
        }
        require(lit>oldLit,"no lit ground probes");
        darkFrames+=dark>oldDark;
        if (t%60==0) {
            std::ofstream file(dir+"/runner-light-"+std::to_string(t)+".ppm",std::ios::binary);
            file<<"P6\n"<<w<<" "<<h<<"\n255\n";
            for (int i=0;i<w*h;++i)
                file.write(reinterpret_cast<const char*>(rgba.data()+4*i),3);
            file.close();
            require(bool(file),"light capture");
        }
    }
    require(dark>=100 && darkFrames==240,"insufficient fully shadowed ground probes");
    std::printf("PASS light frames=240 vertices=%zu matrix_error=%.8g projection_error=%.8g "
                "shadow_texels=%zu body_pixels=%zu lit=%zu occluded=%zu occluded_frames=%d "
                "stale_rejected=1 flip_rejected=1\n",
                240*f.ref.size(),maxMatrix,maxProjection,shadowHits,body,lit,dark,darkFrames);
}
