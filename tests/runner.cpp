#include <runner.h>
#include "runner_pixels.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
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

    bool evaluate() {
        return runner_evaluate(vertices.data(),vertices.size(),shapes.data(),shapes.size(),
            controls.data(),controls.size(),palette.data(),palette.size(),camera.data(),camera.size(),
            samples.data(),samples.size())==1;
    }

    void pose(double phase) {
        require(runner_frame(phase,controls.data(),controls.size(),palette.data(),palette.size(),
                             camera.data(),camera.size())==1,"frame");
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
        require(!evaluate() && !blood_last_trap_code(),"bad joint");
        v=saved;
        v.w0--;
        require(!evaluate() && !blood_last_trap_code(),"bad weight sum");
        v=saved;
        v.first=UINT32_MAX;
        require(!evaluate() && !blood_last_trap_code(),"bad shape range");
        v=saved;
        const auto control=shapes[3];
        shapes[3]=.5f;
        require(!evaluate() && !blood_last_trap_code(),"fractional control");
        shapes[3]=control;
        require(evaluate() && compare(samples.data(),6,"restored"),"restore");
    }

    void draw(int tick, const std::string &dir) const {
        constexpr int width=640, height=480;
        std::vector<unsigned char> rgba(4*width*height);
        std::vector<float> depth(width*height);
        require(runner_preview(vertices.data(),vertices.size(),indices.data(),indices.size(),
            samples.data(),samples.size(),rgba.data(),rgba.size(),depth.data(),depth.size())==1,"Blood preview");
        require(runner_ref::coverage(ref.data(),ref.size(),indices.data(),indices.size(),
                                     rgba.data(),depth.data(),width,height),"coverage");
        std::ofstream out(dir+"/runner-"+std::to_string(tick)+".ppm",std::ios::binary);
        out<<"P6\n"<<width<<" "<<height<<"\n255\n";
        for (size_t i=0;i<rgba.size();i+=4)
            out.write(reinterpret_cast<const char*>(rgba.data()+i),3);
        out.close();
        require(bool(out),"save frame");
    }
};

int main(int argc,char **argv) {
    const bool cycle=argc==3 && std::string(argv[2])=="--cycle";
    if (argc!=2 && !cycle) return 2;
    Frame f;
    std::vector<float> initial;
    for (int tick=0;tick<=24;++tick) {
        f.pose(tick/24.);
        require(f.compare(f.samples.data(),tick,"Blood"),"vertex comparison");
        if (!tick) initial=f.samples;
        if (tick==6) f.faults();
        if ((cycle || tick%6==0) && tick!=24) {
            std::fprintf(stderr,"tick=%d ",tick);
            f.draw(tick,argv[1]);
        }
    }
    for (size_t i=0;i<initial.size();++i)
        require(std::abs(initial[i]-f.samples[i])<1e-5,"cycle closure");
    std::printf("PASS CPU 25 poses, 97 palette entries, 31 controls, %d checked frames\n",cycle ? 24 : 4);
}
