#include "hud.hpp"
#include "recording.hpp"
#include <cstdio>
#include <iostream>
#ifdef TIDEWAY_WINDOW
#include <alpine/world.hpp>
#include <alpine/x11.hpp>
#include <thread>
#endif

namespace {
using namespace tideway;
constexpr int width=960, height=540;

void render(alpine::Raster& screen, const Run& run, bool demo) {
    draw(screen,run);
    overlay(screen,run,demo);
}

// Write packed RGB24 rows directly, independent of the window system.
void frame(const alpine::Raster& screen) {
    std::vector<unsigned char> rgb;
    rgb.reserve(screen.pixels.size()*3);
    for (auto p : screen.pixels) {
        rgb.push_back(p>>16);
        rgb.push_back(p>>8);
        rgb.push_back(p);
    }
    if (std::fwrite(rgb.data(),1,rgb.size(),stdout)!=rgb.size())
        throw std::runtime_error("frame write failed");
}

void capture(int tick) {
    alpine::Raster screen(width,height);
    Run run;
    if (tick>=0) {
        while (run.tick()<unsigned(tick) && !run.won()) run.step(recorded(run.tick()));
        if (run.tick()!=unsigned(tick)) throw std::runtime_error("tick past finish");
        render(screen,run,true);
        frame(screen);
        return;
    }
    while (!run.won()) {
        render(screen,run,true);
        frame(screen);
        for(int i=0;i<2 && !run.won();++i) run.step(recorded(run.tick()));
        if (run.tick()>600) throw std::runtime_error("replay did not finish");
    }
    render(screen,run,true);
    for (int i=0;i<30;++i) frame(screen);
}

#ifdef TIDEWAY_WINDOW
void play() {
    using Timer=std::chrono::steady_clock;
    alpine::Surface window("Tideway",width,height);
    alpine::Raster screen(width,height);
    alpine::Clock<> clock;
    auto last=Timer::now();
    Run run;
    bool replay=false, held=false, started=false;
    while (window.poll() && !window.down(XK_Escape)) {
        auto now=Timer::now();
        bool watch=window.down(XK_r), start=watch || window.down(XK_Return);
        if (start && !held) {
            replay=watch;
            run=Run{};
            started=watch;
            clock={};
            last=now;
        }
        held=start;
        Command input;
        input.side=(window.down(XK_d)||window.down(XK_Right))-(window.down(XK_a)||window.down(XK_Left));
        input.forward=(window.down(XK_w)||window.down(XK_Up))-(window.down(XK_s)||window.down(XK_Down));
        input.orbit=window.down(XK_e)-window.down(XK_q);
        input.jump=window.down(XK_space);
        input.reset=window.down(XK_BackSpace);
        started=started || input.forward || input.side || input.jump || input.orbit;
        unsigned steps=clock.advance(now-last);
        last=now;
        for(unsigned i=0; started && !run.won() && i<steps; ++i)
            run.step(replay ? recorded(run.tick()) : input);
        render(screen,run,replay);
        window.blit(screen.pixels);
        window.present();
        std::this_thread::sleep_until(now+std::chrono::milliseconds(32));
    }
}
#endif
}

int main(int argc,char** argv) try {
    if (argc==2 && std::string(argv[1])=="--frames") { capture(-1); return 0; }
    if (argc==3 && std::string(argv[1])=="--frame") {
        int tick=std::stoi(argv[2]);
        if (tick<0 || tick>600) throw std::runtime_error("invalid tick");
        capture(tick);
        return 0;
    }
#ifdef TIDEWAY_WINDOW
    if (argc==1) { play(); return 0; }
#endif
    std::cerr << "Usage: tideway --frames | --frame TICK (RGB24, 960x540)\n";
    return 2;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
