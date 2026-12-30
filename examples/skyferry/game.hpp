#pragma once
#include <alpine/character.hpp>
#include "ferry_rt.h"
#include <stdexcept>

namespace skyferry {
using alpine::Vec3;
constexpr double dt=1./60;
inline int checked(int value) {
    if (ferry_rt_last_trap_code()) throw std::runtime_error(ferry_rt_last_trap_msg());
    return value;
}

inline Vec3 lift(std::uint64_t time) {
    double fraction=checked(ferry_phase(int(time%540)))/120.;
    return {10+6*fraction,3+2*fraction,0};
}

inline alpine::Terrain level(std::uint64_t tick) {
    alpine::Terrain scene;
    scene.solids={{{-5,-.5,-3},{0,0,3},1}, {{6,2.5,-3},{8,3,3},2},
                  {{19,3.9,-3},{26,4.5,3},3}};
    Vec3 a{0,0,-3},b{6,3,-3},c{6,3,3},d{0,0,3};
    scene.ground={{a,b,c,7},{a,d,c,8}};
    Vec3 p=lift(tick);
    scene.platforms.push_back({{p-Vec3{2,.4,2},p+Vec3{2,0,2},42},lift(tick+1)-p});
    return scene;
}

struct Command {
    int right=0, forward=0;
    bool jump=false;
};
inline Command recorded(std::uint64_t t) {
    return {t<165 || t>=282,0,t==282};
}

struct Run {
    using input_type=Command;
    alpine::Character actor{{{-1,.9,0},{},.3,.6}};
    std::uint64_t elapsed=0;
    double stride=0;
    bool walking=false, held=false, success=false, failed=false;
    std::uint64_t tick() const { return elapsed; }
    bool won() const { return success; }
    bool finished() const { return success || failed; }

    void step(Command input) {
        if (finished()) { ++elapsed; return; }
        auto scene=level(elapsed);
        auto drive=Vec3{double(input.right),0,double(input.forward)}.unit()*4;
        double jump=checked(ferry_jump(input.jump,held))*.001;
        held=input.jump;
        auto motion=alpine::walk(scene,actor,{drive,jump},dt);
        ++elapsed;
        if (motion.exhausted || actor.body.position.y<-2) { failed=true; return; }
        walking=actor.grounded() && drive.length()>0;
        if (walking) stride+=drive.length()*dt;
        success=checked(ferry_finish(actor.grounded() && actor.support.id==3,
                                     int(std::lround(1000*actor.body.position.x))));
    }
};
}
