#include <runner.h>
#include "runner_pixels.hpp"
#include "../platform/metal/packed.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

using Vertex = atelier_SkinVertex;
static_assert(sizeof(Vertex)==64 && offsetof(Vertex,j0)==12 && offsetof(Vertex,nx)==16 &&
              offsetof(Vertex,first)==28 && offsetof(Vertex,red)==32 && offsetof(Vertex,count)==44 &&
              offsetof(Vertex,u)==48 && offsetof(Vertex,w0)==56);

static void require(bool ok, const char *what) {
    if (!ok) {
        std::fprintf(stderr, "runner failed %s trap=%d\n",what,blood_last_trap_code());
        std::exit(1);
    }
}

// Independent readback with two opposite windings. The nearer half has
// unequal clip W. Draw the far rectangle last to exercise depth rejection.
static void check_readbacks() {
    const double clip[][4] = {
        {-.5, .5,.875,1}, {.5, .5,.875,1}, {.5,-.5,.875,1}, {-.5,-.5,.875,1},
        {-.5, .5, .25,1}, { 0,  1,   1,2}, { 0, -1,   1,2}, {-.5,-.5, .25,1}
    };
    runner_ref::Sample points[8]{};
    for (int i=0;i<8;++i) std::copy_n(clip[i],4,points[i].clip);
    uint32_t indices[]={4,6,5, 4,7,6, 0,1,2, 0,2,3};
    std::array<unsigned char,16*16*4> rgba{};
    std::array<float,16*16> depth;
    depth.fill(1);
    for (int y=4;y<12;++y) for (int x=4;x<12;++x) {
        rgba[4*(16*y+x)+3]=255;
        depth[16*y+x]=x<8 ? .25f+(x-3.5f)/16 : .875f;
    }
    auto valid=[&]() {
        return runner_ref::coverage(points,8,indices,12,rgba.data(),depth.data(),16,16,false);
    };
    require(valid(),"overlapping readback");
    std::rotate(indices,indices+6,indices+12);
    require(valid(),"reverse draw order");
    auto change=[&](int x,int y,unsigned char mask,float z) {
        const int i=16*y+x;
        std::swap(mask,rgba[4*i+3]);
        std::swap(z,depth[i]);
        const bool ok=valid();
        std::swap(mask,rgba[4*i+3]);
        std::swap(z,depth[i]);
        return ok;
    };
    require(!change(9,9,0,1),"hole on shared edge");
    require(!change(2,8,255,.5f),"extra coverage");
    require(!change(6,8,255,.875f),"occluded surface");
    require(!change(6,8,255,4.f/11),"perspective-corrected depth");
    require(!change(6,8,255,.40725f),"depth drift");
    require(!change(6,8,127,.40625f),"partial alpha");
    require(!change(0,0,0,.5f),"stale depth");
    require(!change(7,8,255,std::numeric_limits<float>::quiet_NaN()),"NaN at boundary");
    require(!change(4,8,255,std::numeric_limits<float>::infinity()),"infinite edge depth");
    require(!change(7,8,255,-.01f) && !change(7,8,255,1.01f),"depth range");
    require(change(4,8,0,1) && change(3,8,255,.25f),"silhouette tolerance");
    require(change(7,8,255,.875f) && change(6,8,255,.40650f),"crease and slope tolerance");
    rgba.fill(0);
    depth.fill(1);
    require(!valid(),"blank readback");
    std::puts("PASS readback controls for coverage, depth, interpolation and malformed pixels");
}

struct Frame {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<float> shapes, controls, palette, camera, samples;
    std::vector<runner_ref::Sample> ref;

    Frame() {
        uint32_t n[5]{};
        require(runner_sizes(n,5)==1 && n[0]==1152 && n[1]==6720 && n[2]==2304 &&
                n[3]==97 && n[4]==31,"dimensions");
        vertices.resize(n[0]);
        indices.resize(n[1]);
        shapes.resize(4*n[2]);
        palette.resize(16*n[3]);
        controls.resize(n[4]);
        camera.resize(16);
        samples.resize(12*n[0]);
        ref.resize(n[0]);
        require(runner_mesh(vertices.data(),vertices.size(),indices.data(),indices.size(),
                            shapes.data(),shapes.size())==1,"mesh");
        std::array<bool,97> joints{};
        std::array<bool,31> targets{};
        for (auto &v:vertices) {
            for (auto joint : {v.j0,v.j1,v.j2,v.j3}) joints.at(joint)=true;
            require(v.w0 && v.w1 && v.w2 && v.w3,"four influences");
        }
        for (size_t i=3; i<shapes.size(); i+=4) {
            const auto id=shapes[i];
            require(id>=0 && id<31 && int(id)==id,"control index");
            targets.at(size_t(id))=true;
        }
        require(std::all_of(joints.begin(),joints.end(),[](bool b){return b;}) &&
                std::all_of(targets.begin(),targets.end(),[](bool b){return b;}),"unused slot");
    }

    alpine::metal::PackedMesh packet() const {
        return {vertices.size(),palette.size()/16,indices.size(),shapes.size()/4,controls.size(),
                vertices.data(),indices.data(),shapes.data(),controls.data(),palette.data(),camera.data()};
    }

    bool evaluate() {
        return runner_evaluate(vertices.data(),vertices.size(),shapes.data(),shapes.size(),
            controls.data(),controls.size(),palette.data(),palette.size(),camera.data(),camera.size(),
            samples.data(),samples.size())==1;
    }

    void pose(double phase, float shift=0) {
        require(runner_frame(phase,controls.data(),controls.size(),palette.data(),palette.size(),
                             camera.data(),camera.size())==1,"frame");
        // Optional off-axis projection for the host-side stream challenge.
        // Add a fraction of clip W to clip X, before either evaluator runs.
        if (shift!=0) for (int i=0;i<4;++i) camera[4*i]+=shift*camera[4*i+3];
        require(evaluate(),"evaluate");
        for (size_t i=0; i<vertices.size(); ++i)
            require(runner_ref::evaluate(reinterpret_cast<const unsigned char*>(&vertices[i]),
                shapes.data(),shapes.size()/4,controls.data(),controls.size(),palette.data(),
                palette.size()/16,camera.data(),ref[i]),"independent decode");
    }

    bool compare(const float *actual, int tick, const char *label) const {
        double worst[3]{};
        for (size_t i=0; i<ref.size(); ++i) {
            auto &v=ref[i];
            const double expected[]={v.position[0],v.position[1],v.position[2],1,
                v.normal[0],v.normal[1],v.normal[2],0,v.clip[0],v.clip[1],v.clip[2],v.clip[3]};
            for (int j=0;j<12;++j) {
                const double error=std::abs(expected[j]-actual[12*i+j]);
                if (!(error<=1e-5)) {
                    if (label) std::fprintf(stderr,"%s tick=%d vertex=%zu component=%d expected=%g actual=%g\n",
                        label,tick,i,j,expected[j],actual[12*i+j]);
                    return false;
                }
                worst[j/4]=std::max(worst[j/4],error);
            }
        }
        if (label && tick%6==0)
            std::printf("%s tick=%d position=%.8g normal=%.8g clip=%.8g\n",label,tick,worst[0],worst[1],worst[2]);
        return true;
    }

    void faults() {
        // Keep the expected mesh fixed. A valid but wrong joint or a lost
        // head weight should be detectable without consulting the silhouette.
        auto &v=vertices[2*72+30];
        const auto saved=v;
        std::swap(v.j0,v.j3);
        require(evaluate() && !compare(samples.data(),6,nullptr),"swapped joint went undetected");
        v=saved;
        v.j3=0;
        require(evaluate() && !compare(samples.data(),6,nullptr),"leaked weight went undetected");
        v=saved;
        v.j0=97;
        require(!packet().valid() && !evaluate() && !blood_last_trap_code(),"bad joint");
        v=saved;
        v.w0--;
        require(!evaluate() && !blood_last_trap_code(),"bad weight sum");
        v=saved;
        v.first=UINT32_MAX;
        require(!packet().valid() && !evaluate() && !blood_last_trap_code(),"bad shape range");
        v=saved;
        const auto control=shapes[3];
        shapes[3]=.5f;
        require(!packet().valid() && !evaluate() && !blood_last_trap_code(),"fractional control");
        shapes[3]=control;
        const auto index=indices[0];
        indices[0]=uint32_t(vertices.size());
        require(!packet().valid(),"bad triangle");
        indices[0]=index;
        require(evaluate() && compare(samples.data(),6,"restored"),"restore");
    }

    // Deliberately break the regular layout. A shader that assumes the usual
    // four weights, two shapes or first record of 2*i must fail this draw.
    void challenge() {
        pose(0.25);
        const auto baseline=ref;
        const int head=2*72+50;
        auto *v=vertices.data()+head;
        std::swap(v[0].j0,v[0].j3);
        v[1].j3=0;
        std::swap(v[2].w0,v[2].w3);
        v[3].first=vertices[42].first;
        v[4].count=1;
        v[5].count=0;
        pose(0.25);
        require(compare(samples.data(),6,"Blood challenge"),"challenge vertex comparison");
        for (int i=head;i<head+6;++i) {
            double error=0;
            for (int j=0;j<3;++j) {
                error=std::max(error,std::abs(ref[i].position[j]-baseline[i].position[j]));
                error=std::max(error,std::abs(ref[i].normal[j]-baseline[i].normal[j]));
            }
            std::printf("challenge vertex=%d reference_change=%.8g\n",i,error);
            require(error>1e-4,"ineffective challenge");
        }
    }

    void draw(int tick, const std::string &dir, bool challenge=false) const {
        constexpr int width=640, height=480;
        std::vector<unsigned char> rgba(4*width*height);
        std::vector<float> depth(width*height);
        require(runner_preview(vertices.data(),vertices.size(),indices.data(),indices.size(),
            samples.data(),samples.size(),rgba.data(),rgba.size(),depth.data(),depth.size())==1,"Blood preview");
        require(packet().valid(),"packed buffer ranges");
        auto check=[&](const unsigned char *pixels,const float *z,bool report) {
            return runner_ref::coverage(ref.data(),ref.size(),indices.data(),indices.size(),
                                        pixels,z,width,height,report,rgba.data());
        };
        std::fprintf(stderr,"CPU tick=%d challenge=%d ",tick,int(challenge));
        require(check(rgba.data(),depth.data(),true),"CPU coverage");
        if (tick==0) {
            auto altered=rgba;
            for (size_t i=0;i<altered.size();i+=4)
                altered[i]=altered[i+1]=altered[i+2]=0;
            require(!check(altered.data(),depth.data(),false),"black shading went undetected");
            altered=rgba;
            for (size_t i=0;i<altered.size();i+=4) std::swap(altered[i],altered[i+2]);
            require(!check(altered.data(),depth.data(),false),"swapped colors went undetected");
        }
#ifdef ALPINE_METAL
        std::vector<float> actual(samples.size(),std::numeric_limits<float>::quiet_NaN());
        std::vector<unsigned char> pixels(rgba.size());
        std::vector<float> z(depth.size());
        require(alpine::metal::probe_packed("platform/metal/packed.metal",packet(),width,height,
                    actual.data(),pixels.data(),z.data()),"Metal draw and inspection");
        require(compare(actual.data(),tick,challenge ? "Metal challenge" : "Metal"),"Metal vertices");
        std::fprintf(stderr,"Metal tick=%d challenge=%d ",tick,int(challenge));
        require(check(pixels.data(),z.data(),true),"Metal readback");
        rgba.swap(pixels);
#endif
        if (challenge) return;
        std::ofstream out(dir+"/runner-"+std::to_string(tick)+".ppm",std::ios::binary);
        out<<"P6\n"<<width<<" "<<height<<"\n255\n";
        for (size_t i=0;i<rgba.size();i+=4)
            out.write(reinterpret_cast<const char*>(rgba.data()+i),3);
        out.close();
        require(bool(out),"save frame");
    }
};

#include "runner_queue.hpp"
#include "runner_stream.hpp"
#ifdef ALPINE_RUNNER_LIGHT
#include "runner_light.hpp"
#endif

int main(int argc,char **argv) {
    std::setvbuf(stdout,nullptr,_IOLBF,0);
#ifdef ALPINE_RUNNER_LIGHT
    if (argc==3 && std::string(argv[2])=="--ground") {
        check_readbacks();
        Frame f;
        f.pose(0);
#ifdef ALPINE_METAL_STREAM
        auto stream=alpine::metal::open_ground_stream("platform/metal/packed.metal",
                          "platform/metal/ground.metal",f.packet(),640,480,256);
        require(bool(stream),"open ground stream");
        check_light(f,argv[1],stream.get());
        std::puts("PASS Metal Runner ground");
#else
        SoftwareQueue stream(f,true);
        check_light(f,argv[1],&stream);
        std::puts("PASS CPU Runner ground");
#endif
        return 0;
    }
    if (argc==3 && std::string(argv[2])=="--light") {
        Frame f;
        check_light(f,argv[1]);
        return 0;
    }
#endif
    const bool cycle=argc==3 && std::string(argv[2])=="--cycle";
    if (argc==3 && std::string(argv[2])=="--stream") {
        check_readbacks();
        Frame f;
        f.pose(0);
#ifdef ALPINE_METAL_STREAM
        auto stream=alpine::metal::open_stream("platform/metal/packed.metal",f.packet(),640,480);
        require(bool(stream),"open stream");
        check_stream(*stream,f,argv[1]);
        std::puts("PASS Metal Runner stream");
#else
        SoftwareQueue stream(f);
        check_stream(stream,f,argv[1]);
        std::puts("PASS CPU Runner stream");
#endif
        return 0;
    }
    if (argc!=2 && !cycle) return 2;
    check_readbacks();
    Frame f;
    std::vector<float> initial;
    for (int tick=0;tick<=24;++tick) {
        f.pose(tick/24.);
        require(f.compare(f.samples.data(),tick,"Blood"),"vertex comparison");
        if (!tick) initial=f.samples;
        if (tick==6) f.faults();
        if ((cycle || tick%6==0) && tick!=24) {
            f.draw(tick,argv[1]);
        }
    }
    for (size_t i=0;i<initial.size();++i)
        require(std::abs(initial[i]-f.samples[i])<1e-5,"cycle closure");
    f.challenge();
    f.draw(6,argv[1],true);
    std::puts("PASS packed challenge for joints, weights and shape ranges");
#ifdef ALPINE_METAL
    std::printf("PASS Metal Runner %d poses plus challenge draw\n",cycle ? 24 : 4);
#endif
    std::printf("PASS CPU 25 poses, 97 palette entries, 31 controls, %d checked frames\n",cycle ? 24 : 4);
    return 0;
}
