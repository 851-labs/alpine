#include "game.hpp"
#ifdef ORBIT_RELAY
#include "recording.hpp"
#else
namespace orbit {
struct Session {
    Game game;
    struct Command { int turn; bool cash; };
    void step(Command input) { game.step({input.turn}); }
};
}
#endif
#include "axis_rt.h"
#include <alpine/x11.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <thread>

using namespace orbit;
using alpine::Surface;
constexpr unsigned mint=0x62ffdd, coral=0xff526e, white=0xfff5dc, gray=0x84a5c8;
constexpr int x=380, y=340, radius=218;

void text(Surface& s, int left, int top, std::string str, int scale, unsigned color) {
    // Five columns per glyph, low bit at the top.
    static const std::string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 /+-";
    static const unsigned char font[][5] = {
        {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,65,62},
        {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
        {65,65,127,65,65},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
        {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
        {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
        {63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},{99,20,8,20,99},
        {3,4,120,4,3},{97,81,73,69,67},
        {62,81,73,69,62},{0,66,127,64,0},{98,81,73,73,70},{34,65,73,73,54},
        {24,20,18,127,16},{39,69,69,69,57},{62,73,73,73,50},{1,113,9,5,3},
        {54,73,73,73,54},{38,73,73,73,62},{},{96,16,8,4,3},{8,8,62,8,8},{8,8,8,8,8}
    };
    for (char c : str) {
        auto i = alphabet.find(c);
        if (i != std::string::npos)
            for (int a=0;a<5;++a) for (int b=0;b<7;++b)
                if (font[i][a] & (1<<b)) s.rect(left+a*scale,top+b*scale,scale,scale,color);
        left += scale*6;
    }
}

void paint(Surface& s, const Session& session, bool started, [[maybe_unused]] bool demo) {
    const auto& game=session.game;
    auto pulse=game.get<Pulse>();
    auto score=game.get<Score>();
    auto points=std::int64_t(score.points);
    bool end=finished(game);
    s.rect(0,0,760,680,0x080f23);
    unsigned seed=42;
    for (int i=0;i<270;i++) {
        seed=1664525*seed+1013904223;
        s.rect(seed%760,(seed>>16)%680,2,2,i%6?0x203054:0x516993);
    }
#ifdef ORBIT_RELAY
    auto totals=features::totals(session.rules);
    text(s,32,32,"ORBIT / RELAY",3,white);
    if (demo) text(s,348,36,"REPLAY",2,mint);
    text(s,40,298,"BANK",2,gray);
    for (int i=0;i<3;++i) s.rect(30+i*26,330,21,24,i<totals.stored?mint:0x263955);
    text(s,654,298,"BONUS",2,gray);
    text(s,650,330,"+"+std::to_string(totals.bonus),3,mint);
    points += totals.bonus;
#else
    text(s,32,32,"ORBIT / 01",3,white);
#endif
    text(s,548,36,"PULSE "+std::to_string(std::min(20,pulse.wave+1))+" / 20",2,gray);
    for (int i=0;i<20;++i) s.rect(32+35*i,72,31,4,i<pulse.wave?mint:0x263955);
    for (int r : {100,140,180,218}) s.arc(x,y,r,0,1,1,0x233659);
    for (int a=0;a<120;a+=2) s.arc(x,y,236,a/120.,.0008,a%10?2:5,0x456188);
    s.arc(x,y,radius,0,1,5,0x354775);
    if (!end) {
        double center=pulse.target()/120.;
        int r=started?92+126*pulse.age/pulse.period():155;
        for (int d : {0,1}) {
            double span=(d?21:13)/120.;
            double start=center+d*.5-span/2;
            unsigned color=d?coral:mint;
            s.arc(x,y,radius,start,span,16,d?0x57233e:0x165056);
            s.arc(x,y,radius,start,span,3,color);
            s.arc(x,y,r,start,span,11,d?0x57233e:0x165056);
            s.arc(x,y,r,start,span,5,color);
        }
    }
    double angle=game.get<Pilot>().angle*6.28318530718/120;
    int px=x+std::lround(radius*sin(angle)), py=y-std::lround(radius*cos(angle));
    s.disk(px,py,16,0x664935);
    s.disk(px,py,11,0xffbc47);
    s.disk(px,py,6,white);
    s.disk(x,y,82,0x111d39);
    auto label=[&](std::string str,int offset,int size,unsigned color) {
        text(s,x-int(str.size())*3*size+size/2,y+offset,str,size,color);
    };
    label(end?"FINAL":"SCORE",-46,2,gray);
    label(std::to_string(points),-18,5,white);
    label(end?std::to_string(score.hits)+"/20":"X"+std::to_string(score.combo),32,2,mint);
#ifdef ORBIT_RELAY
    if (!started || end) label("SPACE TO PLAY / R FOR DEMO",260,3,white);
#else
    if (!started) label("SPACE TO LAUNCH",260,3,white);
    else if (end) label("SPACE TO REPLAY",260,3,white);
#endif
    else if (pulse.wave && pulse.age<32)
        label(score.result>0?"CONTACT":score.result<0?"IMPACT":"MISS",260,3,score.result>0?mint:coral);
#ifdef ORBIT_RELAY
    text(s,36,644,"A / D STEER",2,gray);
    text(s,218,644,"MINT BANKS / RED CLEARS",2,mint);
    text(s,542,644,"HOLD W TO CASH",2,white);
#else
    text(s,78,644,"A / D   STEER",2,gray);
    text(s,300,644,"CATCH MINT",2,mint);
    text(s,504,644,"AVOID RED",2,coral);
#endif
}

int main() try {
    using Timer=std::chrono::steady_clock;
    Surface screen("Orbit",760,680);
    Session session;
    alpine::Clock<> clock;
    bool started=false, held=false, demo=false;
    auto last=Timer::now();
    while (screen.poll() && !screen.down(XK_Escape)) {
        auto now=Timer::now();
        bool watch=false;
#ifdef ORBIT_RELAY
        watch=screen.down(XK_r);
#endif
        bool launch=screen.down(XK_space) || watch;
        if (launch && !held && (!started || finished(session.game))) {
            demo=watch;
            session=Session{};
            started=true;
            clock={};
            last=now;
        }
        held=launch;
        int right=screen.down(XK_d)||screen.down(XK_Right);
        int left=screen.down(XK_a)||screen.down(XK_Left);
        auto steps=clock.advance(now-last);
        last=now;
        int turn=alpine_axis_turn(right-left, 0);
        if (axis_rt_last_trap_code()) throw std::runtime_error(axis_rt_last_trap_msg());
        for (unsigned i=0; started && !finished(session.game) && i<steps; ++i) {
#ifdef ORBIT_RELAY
            if (demo) {
                session.step(recorded(session.tick()));
                continue;
            }
#endif
            session.step({turn, screen.down(XK_w)});
        }
        paint(screen,session,started,demo);
        screen.present();
        std::this_thread::sleep_until(now+std::chrono::milliseconds(16));
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
