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

// Queue four copies of one pose. Only the two section lists may differ.
// Reading in reverse submission order also checks per-slot ownership.
static void check_pass_lists(alpine::metal::Stream& stream,Frame& f) {
    using namespace alpine::metal;
    f.pose(0.0);
    std::array<float,40> packet{};
    require(runner_ground(0,packet.data(),packet.size())==1,"list receiver");
    std::array<uint32_t,32> pairs{};
    require(runner_draws(0xffff,pairs.data(),pairs.size())==16 && !blood_last_trap_code(),
            "full section list");
    const Submission shared{f.palette.data(),f.camera.data(),f.controls.data(),
        f.palette.size(),f.camera.size(),f.controls.size(),pairs.data(),pairs.size(),
        packet.data(),packet.size()};
    auto casterOnly=shared;
    casterOnly.pairs=nullptr;
    casterOnly.words=0;
    casterOnly.casters=shared.main_list();
    auto cameraOnly=shared;
    cameraOnly.casters=DrawList{};
    auto invalid=shared;
    const uint32_t overlap[]={0,420,417,420};
    for (auto bad : {DrawList{nullptr,2},DrawList{pairs.data(),3},DrawList{overlap,4}}) {
        invalid.casters=bad;
        require(!stream.submit(0,241,invalid),"invalid caster list consumed a ticket");
    }
    require(stream.submit(0,241,shared),"shared draws");
    require(stream.submit(1,242,casterOnly),"caster only");
    require(stream.submit(2,243,cameraOnly),"camera only");
    pairs.fill(UINT32_MAX);
    packet.fill(std::numeric_limits<float>::quiet_NaN());

    std::vector<float> samples(f.samples.size()),depth(640*480),shadow(256*256);
    std::vector<uint8_t> rgba(640*480*4);
    const Readback out{samples.data(),depth.data(),rgba.data(),samples.size(),
                       depth.size(),rgba.size(),shadow.data(),shadow.size()};
    auto empty=[](const std::vector<float>& z) {
        return std::all_of(z.begin(),z.end(),[](float d){return d==1.f;});
    };
    require(stream.read(2,243,out) && !empty(depth) && empty(shadow),"camera-only depth");
    const auto body=depth;
    const auto lit=rgba;
    // Reuse slot 2 while the older shared and caster-only tickets are live.
    // Both lists have holes, shared shells and exclusive shells.
    constexpr uint32_t eyeMask=0x5555, sunMask=0xf0f3;
    std::array<uint32_t,32> casters{};
    require(runner_draws(eyeMask,pairs.data(),pairs.size())==8 && !blood_last_trap_code(),
            "partial camera draws");
    require(runner_draws(sunMask,casters.data(),casters.size())==10 && !blood_last_trap_code(),
            "partial caster draws");
    require(runner_ground(0,packet.data(),packet.size())==1 && !blood_last_trap_code(),
            "partial receiver");
    auto partial=shared;
    partial.words=16;
    partial.casters=DrawList{casters.data(),20};
    require(stream.submit(2,244,partial),"requeue partial lists");
    pairs.fill(UINT32_MAX);
    casters.fill(UINT32_MAX);
    packet.fill(std::numeric_limits<float>::quiet_NaN());
    require(!stream.read(2,243,out),"accepted previous slot ticket");

    require(stream.read(1,242,out) && empty(depth) && !empty(shadow),"caster-only depth");
    const auto cast=shadow;
    const auto floor=rgba;
    require(stream.read(0,241,out) && depth==body && shadow==cast,"shared pass depths");
    size_t changed=0;
    for (size_t i=0;i<rgba.size();i+=4) {
        require(floor[i+3]==0,"caster leaked into main pass");
        if (rgba[i+3] || lit[i+3]) continue;
        require(std::equal(rgba.data()+i,rgba.data()+i+3,floor.data()+i),"caster lost on floor");
        if (lit[i]>floor[i]+40) ++changed;
    }
    require(changed>100,"no distinct caster footprint");
    std::printf("PASS separate camera and caster lists floor_pixels=%zu\n",changed);

    // Use the original shell order, never the ranges submitted to the backend.
    auto select=[&](uint32_t mask) {
        std::vector<uint32_t> result;
        for (unsigned i=0;i<16;++i) {
            if (!(mask&(1u<<i))) continue;
            const auto first=f.indices.begin()+420*i;
            result.insert(result.end(),first,first+420);
        }
        return result;
    };
    const auto eye=select(eyeMask),sun=select(sunMask);
    require(stream.read(2,244,out),"read partial lists");
    require(runner_ref::coverage(f.ref.data(),f.ref.size(),eye.data(),eye.size(),
                                 rgba.data(),depth.data(),640,480,true),"partial camera depth");
    using runner_light_ref::Vec;
    const Vec z=Vec{1,1.35,0}.unit();
    const Vec y=z.cross({1,0,0}).unit();
    const runner_light_ref::Light light{y.cross(z),y,z};
    auto projected=f.ref;
    for (auto& vertex : projected) {
        const double* p=vertex.position;
        const Vec a=light.project({p[0],p[1],p[2]});
        vertex={{},{},{a.x,a.y,a.z,1}};
    }
    std::vector<uint8_t> mask(4*shadow.size());
    for (size_t i=0;i<shadow.size();++i) mask[4*i+3]=shadow[i]<1.f ? 255 : 0;
    require(runner_ref::coverage(projected.data(),projected.size(),sun.data(),sun.size(),
                                 mask.data(),shadow.data(),256,256,true),"partial caster depth");
    std::printf("PASS partial lists camera=0x%x caster=0x%x reused_slot=2\n",eyeMask,sunMask);
}

static void check_light(Frame& f,const std::string& dir,alpine::metal::Stream* stream=nullptr) {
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

    std::array<std::array<float,40>,3> constants{};
    std::vector<float> actual(f.samples.size());
    auto submit=[&](int t) {
        const unsigned slot=t%3;
        f.pose((t%24)/24.0);
        std::array<uint32_t,32> pairs{};
        require(runner_draws(0xffff,pairs.data(),pairs.size())==16 && !blood_last_trap_code(),
                "shadow draw list");
        std::array<float,40> packet;
        packet.fill(poison);
        require(runner_ground(t/240.0,packet.data(),packet.size())==1,"receiver constants");
        constants[slot]=packet;
        const alpine::metal::Submission in{f.palette.data(),f.camera.data(),f.controls.data(),
            f.palette.size(),f.camera.size(),f.controls.size(),pairs.data(),pairs.size(),
            packet.data(),packet.size()};
        if (!t) {
            auto bad=in;
            bad.groundFloats--;
            require(!stream->submit(0,1,bad),"short receiver");
            bad=in;
            bad.ground=nullptr;
            require(!stream->submit(0,1,bad),"missing receiver");
            packet[31]=poison;
            require(!stream->submit(0,1,in),"nonfinite depth gradient");
            packet=constants[slot];
        }
        require(stream->submit(slot,t+1,in),"submit ground passes");
        std::fill(f.palette.begin(),f.palette.end(),poison);
        std::fill(f.controls.begin(),f.controls.end(),poison);
        std::fill(f.camera.begin(),f.camera.end(),poison);
        packet.fill(poison);
        pairs.fill(UINT32_MAX);
    };
    double maxMatrix=0,maxProjection=0;
    std::size_t lit=0,dark=0,body=0,shadowHits=0,mixed=0,badMixed=0;
    std::vector<uint8_t> filtered;
    int darkFrames=0;
    for (int t=0;t<240;++t) {
        if (stream && t%3==0) for (int j=t;j<t+3;++j) submit(j);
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

        if (stream) {
            require(std::equal(matrix.begin(),matrix.end(),constants[t%3].begin()),"light projection drift");
#ifndef ALPINE_METAL_STREAM
            // The delayed CPU backend uses the independent packed-packet
            // implementation. Compare it directly to the Blood rendering.
            filtered=rgba;
#endif
            std::fill(actual.begin(),actual.end(),poison);
            std::fill(depth.begin(),depth.end(),poison);
            std::fill(shadow.begin(),shadow.end(),poison);
            std::fill(rgba.begin(),rgba.end(),127);
            const alpine::metal::Readback out{actual.data(),depth.data(),rgba.data(),
                actual.size(),depth.size(),rgba.size(),shadow.data(),shadow.size()};
            if (!t) {
                auto bad=out;
                bad.shadowFloats--;
                require(!stream->read(0,1,bad),"accepted short shadow output");
                bad=out;
                bad.shadow=nullptr;
                require(!stream->read(0,1,bad),"accepted missing shadow output");
            }
            require(stream->read(t%3,t+1,out),"read ground passes");
            require(f.compare(actual.data(),t,"stream"),"ground vertex comparison");
            if (!runner_ref::coverage(f.ref.data(),f.ref.size(),f.indices.data(),f.indices.size(),
                                      rgba.data(),depth.data(),w,h,false,base.data())) {
                std::fprintf(stderr,"ground tick=%d ",t);
                runner_ref::coverage(f.ref.data(),f.ref.size(),f.indices.data(),f.indices.size(),
                                     rgba.data(),depth.data(),w,h,true,base.data());
                require(false,"ground character coverage");
            }
#ifdef ALPINE_METAL_STREAM
            // Inspect the comparison filter independently of silhouette
            // tolerance. Use the actual map, so a raster edge shift cannot
            // compensate for a nearest-only or reversed depth comparison.
            filtered=base;
            require(ground_reference(constants[t%3].data(),nullptr,nullptr,0,
                                     shadow.data(),filtered.data()),"ground comparison filter");
#endif
            std::size_t checked=0,errors=0;
            for (int i=0;i<w*h*4;i+=4) {
                if (filtered[i+3] || rgba[i+3] || filtered[i]<38 || filtered[i]>130) continue;
                ++checked;
                for (int k=0;k<3;++k) if (std::abs(int(filtered[i+k])-rgba[i+k])>3) {
                    if (!errors) std::fprintf(stderr,"filter tick=%d pixel=(%d,%d) rgb[%d]=%d expected=%d\n",
                        t,i/4%w,i/(4*w),k,rgba[i+k],filtered[i+k]);
                    ++errors;
                    break;
                }
            }
            require(checked>=100 && errors*100<=checked,"shadow edge filter");
            mixed+=checked;
            badMixed+=errors;
        }

        if (!t) {
            // The left tap at this pixel is beyond the back plane. Its empty
            // texel must stay lit even though the test depth exceeds 1.
            const int i=4*(346*w+266);
            require(rgba[i]==134 && rgba[i+1]==165 && rgba[i+2]==194 && !rgba[i+3],
                    "far-plane false occlusion");
        }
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
            if (!stream && (before[3]!=after[3] || (before[3] && !std::equal(before,before+3,after)))) {
                std::fprintf(stderr,"light tick=%d pixel=(%d,%d)\n",t,i%w,i/w);
                require(false,"light changed alpha or body RGB");
            }
            body+=after[3]!=0;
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
            if (base[4*i+3] || rgba[4*i+3]) continue;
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
            std::ofstream file(dir+(stream ? "/ground-" : "/runner-light-")+std::to_string(t)+".ppm",std::ios::binary);
            file<<"P6\n"<<w<<" "<<h<<"\n255\n";
            for (int i=0;i<w*h;++i)
                file.write(reinterpret_cast<const char*>(rgba.data()+4*i),3);
            file.close();
            require(bool(file),"light capture");
        }
    }
    require(dark>=100 && darkFrames==240,"insufficient fully shadowed ground probes");
    if (stream) check_pass_lists(*stream,f);
    if (stream) std::printf("PASS ground slots=3 batches=80 filtered=%zu bad_filtered=%zu\n",mixed,badMixed);
    std::printf("PASS light frames=240 vertices=%zu matrix_error=%.8g projection_error=%.8g "
                "shadow_texels=%zu body_pixels=%zu lit=%zu occluded=%zu occluded_frames=%d "
                "stale_rejected=1 flip_rejected=1\n",
                240*f.ref.size(),maxMatrix,maxProjection,shadowHits,body,lit,dark,darkFrames);
}
