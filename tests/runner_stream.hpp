#pragma once

#include "../platform/metal/stream.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

// Included after Frame and require() in runner.cpp. One encoder thread drives
// the same schedule on both backends, with up to three unretired commands.
static void check_stream(alpine::metal::Stream& stream, Frame& f, const std::string& dir) {
    using alpine::metal::Readback;
    using alpine::metal::Submission;
    constexpr int width=640, height=480;
    constexpr std::size_t pixels=width*height;
    struct Job {
        unsigned slot;
        int tick;
        std::uint32_t mask;
        int capture;
    };
    // Tickets are one-based. Ticket 6 clears slot 2 after 3, then 7 restores
    // all shells there. Ticket 9 returns to the opening pose and visibility.
    constexpr Job jobs[] = {
        {0, 0,0xffff, 0}, {1, 3,0xb5af,-1}, {2, 6,0x5ad7,-1},
        {1, 9,0xcdb7, 1}, {0,12,0x76eb,-1}, {2,15,0x0000,-1},
        {2,18,0xffff, 2}, {1,21,0xaaaa,-1}, {0, 0,0xffff,-1}
    };

    // Keep submitted storage alive but overwrite it before any read. A
    // backend retaining a pointer must not benefit from rebuilding the pose.
    auto palette=f.palette, camera=f.camera, controls=f.controls;
    std::array<std::uint32_t,32> pairs{};
    std::array<std::vector<std::uint32_t>,3> visible;
    const float poison=std::numeric_limits<float>::quiet_NaN();
    std::vector<float> actual(f.samples.size()), depth(pixels), cpuDepth(pixels);
    std::vector<std::uint8_t> rgba(4*pixels), lighting(4*pixels);
    const Readback out{actual.data(),depth.data(),rgba.data(),
                       actual.size(),depth.size(),rgba.size()};

    require(runner_draws(0x10000u,pairs.data(),pairs.size())==-1 && !blood_last_trap_code(),
            "stream accepted mask beyond shell 15");
    require(runner_draws(0xffffu,pairs.data(),30)==-1 && !blood_last_trap_code(),
            "stream accepted short draw storage");

    auto pose=[&](const Job& job) {
        // Preserve the two full views for comparison with the single draw.
        const float shift=job.mask==0xffff ? 0.f : (job.tick-11)*.011f;
        f.pose(job.tick/24.0,shift);
    };
    auto submit=[&](unsigned ticket) {
        const Job job=jobs[ticket-1];
        pose(job);
        std::copy(f.palette.begin(),f.palette.end(),palette.begin());
        std::copy(f.camera.begin(),f.camera.end(),camera.begin());
        std::copy(f.controls.begin(),f.controls.end(),controls.begin());
        pairs.fill(UINT32_MAX);
        const int draws=runner_draws(job.mask,pairs.data(),pairs.size());
        require(!blood_last_trap_code() && draws>=0 && draws<=16,"stream draw list");

        // Build the oracle from shell numbers alone, never from returned ranges.
        auto& selected=visible[job.slot];
        selected.clear();
        std::size_t words=0;
        for (unsigned shell=0;shell<16;++shell) {
            if (!(job.mask & (1u<<shell))) continue;
            const unsigned first=420*shell;
            require(pairs[words]==first && pairs[words+1]==420,"stream shell offset/count");
            selected.insert(selected.end(),f.indices.begin()+first,f.indices.begin()+first+420);
            words+=2;
        }
        require(words==2u*unsigned(draws),"stream wrong draw count");
        const Submission in{palette.data(),camera.data(),controls.data(),
                            palette.size(),camera.size(),controls.size(),
                            words ? pairs.data() : nullptr,words};
        if (ticket==1) {
            require(!stream.submit(3,1,in),"stream invalid slot");
            require(!stream.submit(0,0,in),"stream zero ticket");
            auto bad=in;
            bad.casters=alpine::metal::DrawList{};
            require(!stream.submit(0,1,bad),"casters without a shadow pass");
            bad=in;
            --bad.paletteFloats;
            require(!stream.submit(0,1,bad),"stream short palette");
            bad=in;
            --bad.words;
            require(!stream.submit(0,1,bad),"stream odd draw list");
            auto reject=[&](std::uint32_t first,std::uint32_t count) {
                const std::uint32_t ranges[]={0,420,first,count};
                auto malformed=in;
                malformed.pairs=ranges;
                malformed.words=4;
                require(!stream.submit(0,1,malformed),"stream malformed draw range");
            };
            reject(417,420);  // overlap
            reject(421,420);  // misaligned first
            reject(420,419);  // incomplete triangle
            reject(420,0);
            reject(6300,423); // overrun
            reject(420,UINT32_MAX);
        }
        if (ticket==2) {
            require(!stream.submit(0,2,in),"stream overwrote busy slot");
            require(!stream.submit(1,1,in),"stream duplicate ticket on another slot");
        }
        if (ticket==4)
            require(!stream.submit(job.slot,2,in),"stream reused retired ticket");
        require(stream.submit(job.slot,ticket,in),"stream submit");
        std::fill(palette.begin(),palette.end(),0.f);
        std::fill(camera.begin(),camera.end(),0.f);
        std::fill(controls.begin(),controls.end(),0.f);
        pairs.fill(0);
    };

    auto retire=[&](unsigned ticket) {
        const Job job=jobs[ticket-1];
        std::fprintf(stderr,"stream ticket=%u slot=%u tick=%d mask=%04x ",
                     ticket,job.slot,job.tick,unsigned(job.mask));
        if (ticket==2) {
            require(!stream.read(job.slot,3,out),"stream wrong pending ticket");
            auto shortOut=out;
            --shortOut.depthFloats;
            require(!stream.read(job.slot,ticket,shortOut),"stream short depth read");
        }
        if (ticket==7)
            require(!stream.read(job.slot,6,out),"stream stale read after reuse");
        std::fill(actual.begin(),actual.end(),poison);
        std::fill(depth.begin(),depth.end(),poison);
        std::fill(rgba.begin(),rgba.end(),127);
        require(stream.read(job.slot,ticket,out),"stream read");
        pose(job);
        require(f.compare(actual.data(),job.tick,"Stream"),"stream vertex readback");
        const auto& selected=visible[job.slot];
        if (selected.empty()) {
            for (std::size_t i=0;i<pixels;++i)
                require(depth[i]==1.f && rgba[4*i+3]==0,"stream stale pixels after clear");
            std::fprintf(stderr,"clear pixels=%zu\n",pixels);
        } else {
            require(runner_subset(f.vertices.data(),f.vertices.size(),selected.data(),selected.size(),
                                  f.samples.data(),f.samples.size(),lighting.data(),lighting.size(),
                                  cpuDepth.data(),cpuDepth.size())==1,"stream subset reference");
            require(runner_ref::coverage(f.ref.data(),f.ref.size(),selected.data(),selected.size(),
                                         rgba.data(),depth.data(),width,height,true,lighting.data()),
                    "stream coverage, depth or lighting");
            if (job.capture>=0) {
                std::ofstream file(dir+"/stream-"+std::to_string(job.capture)+".ppm",std::ios::binary);
                file<<"P6\n"<<width<<" "<<height<<"\n255\n";
                for (std::size_t i=0;i<rgba.size();i+=4)
                    file.write(reinterpret_cast<const char*>(rgba.data()+i),3);
                file.close();
                require(bool(file),"stream capture");
            }
        }
        require(!stream.read(job.slot,ticket,out),"stream double retirement");
    };

    submit(1); submit(2); submit(3);
    retire(2); submit(4);
    retire(1); submit(5);
    retire(3); submit(6);
    retire(6); submit(7);
    retire(4); submit(8);
    retire(5); submit(9);
    retire(8); retire(7); retire(9);
    std::puts("PASS stream 9 frames, 3 slots, out-of-order reads, clear and restore");
}
