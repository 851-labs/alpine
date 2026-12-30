#pragma once
#include <alpine/raster.hpp>
#include <alpine/world.hpp>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
#ifdef SAMPLE_WINDOW
#include <alpine/x11.hpp>
#include <thread>
#endif

namespace sample {
struct Keys { int side, forward, orbit; bool jump, reset; };

// Both the live window and the offline RGB writer execute the same commands
// and call the same scene renderer. The host supplies the title and bindings.
template<class App>
struct Player {
    using Run=typename App::Run;
    alpine::Raster screen{960,540};
    Run run;

    void frame() {
        App::render(screen,run,true);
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
        if (tick>=0) {
            while (run.tick()<unsigned(tick) && !App::finished(run)) run.step(App::tape(run.tick()));
            if (run.tick()!=unsigned(tick)) throw std::runtime_error("tick past finish");
            frame();
            return;
        }
        while (!App::finished(run)) {
            frame();
            for(int i=0;i<2 && !App::finished(run);++i) run.step(App::tape(run.tick()));
            if (run.tick()>App::limit) throw std::runtime_error("replay did not finish");
        }
        if (!run.won()) throw std::runtime_error("recorded run failed");
        for (int i=0;i<30;++i) frame();
    }
#ifdef SAMPLE_WINDOW
    void play() {
        using Timer=std::chrono::steady_clock;
        alpine::Surface window(App::title,screen.width,screen.height);
        alpine::Clock<> clock;
        auto last=Timer::now();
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
            Keys keys{
                (window.down(XK_d)||window.down(XK_Right))-(window.down(XK_a)||window.down(XK_Left)),
                (window.down(XK_w)||window.down(XK_Up))-(window.down(XK_s)||window.down(XK_Down)),
                window.down(XK_e)-window.down(XK_q), window.down(XK_space),window.down(XK_BackSpace)};
            started=started || keys.forward || keys.side || keys.jump || keys.orbit;
            unsigned steps=clock.advance(now-last);
            last=now;
            for(unsigned i=0; started && !App::finished(run) && i<steps; ++i)
                run.step(replay ? App::tape(run.tick()) : App::control(keys));
            App::render(screen,run,replay);
            window.blit(screen.pixels);
            window.present();
            std::this_thread::sleep_until(now+std::chrono::milliseconds(32));
        }
    }
#endif
    int main(int argc,char** argv) try {
        if (argc==2 && std::string(argv[1])=="--frames") { capture(-1); return 0; }
        if (argc==3 && std::string(argv[1])=="--frame") {
            int tick=std::stoi(argv[2]);
            if (tick<0 || tick>App::limit) throw std::runtime_error("invalid tick");
            capture(tick);
            return 0;
        }
#ifdef SAMPLE_WINDOW
        if (argc==1) { play(); return 0; }
#endif
        std::cerr << "Usage: " << argv[0] << " --frames | --frame TICK (RGB24, 960x540)\n";
        return 2;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
};
}
