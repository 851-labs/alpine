#pragma once
#include <alpine/collision.hpp>
#include "tide_rt.h"
#include <stdexcept>

namespace tideway {
using alpine::Box;
using alpine::Vec3;
using alpine::Basis;
constexpr double dt = 1./60;
constexpr double radius = .56;
constexpr double half_width = 3.7;

template<class T> T checked(T value) {
    if (tide_rt_last_trap_code()) throw std::runtime_error(tide_rt_last_trap_msg());
    return value;
}

struct Level {
    std::vector<tideway_Landing> pads;
    std::vector<Box> solids;
    Level() {
        int count = checked(tide_count());
        if (count<1 || count>100) throw std::runtime_error("invalid course length");
        for (int i=0; i<count; ++i) {
            auto p = checked(tide_landing(i));
            if (p.start>=p.gate || p.gate>=p.end || (i && p.start<=pads.back().end))
                throw std::runtime_error("invalid landing");
            pads.push_back(p);
            solids.push_back({{p.lane-half_width,p.height-1.,double(p.start)},
                              {p.lane+half_width,double(p.height),double(p.end)},unsigned(i+1)});
            for (int sign : {-1,1}) {
                double x = p.lane + sign*(half_width-.11);
                solids.push_back({{x-.11,double(p.height),p.start+.5},
                                  {x+.11,p.height+.64,p.end-1.},unsigned(i+1)});
            }
        }
    }
};

inline const Level& course() {
    static const Level level;
    return level;
}

struct Command {
    int side=0, forward=0, orbit=0;
    bool jump=false, reset=false;
};

inline int mm(double metres) { return int(std::lround(1000*metres)); }

struct Run {
    using input_type = Command;
    alpine::Sphere ball{{0,radius,0},{},radius};
    Basis roll;
    Vec3 spin;
    double yaw=0;
    int gates=0, falls=0, grace=5, buffer=0;
    bool grounded=true, held=false, resetting=false;
    std::uint64_t elapsed=0, last_gate=0;
    std::uint64_t tick() const { return elapsed; }
    bool won() const { return gates==int(course().pads.size()); }

    void recover() {
        Vec3 spawn{0,radius,0};
        if (gates) {
            auto pad = course().pads[gates-1];
            spawn = {double(pad.lane),pad.height+radius,double(pad.gate)};
        }
        ball = {spawn,{},radius};
        roll = {};
        spin = {};
        grounded=true;
        grace=5;
        buffer=0;
        yaw=0;
        ++falls;
    }

    Vec3 facing() const { return {std::sin(yaw),0,std::cos(yaw)}; }
    alpine::Camera camera() const {
        auto f = facing();
        Vec3 pivot = ball.position + Vec3{0,.28,0};
        auto view = alpine::chase_camera(course().solids,pivot,Vec3{0,2.75,0}-f*6.1,
                                         pivot+f*3.5);
        view.vertical_fov = .93;
        return view;
    }

    void step(Command command) {
        ++elapsed;
        if (won()) return;
        bool reset=command.reset && !resetting;
        resetting=command.reset;
        if (reset) { recover(); return; }
        yaw = std::remainder(yaw + command.orbit*.038, 6.283185307179586);
        auto wish = Basis::facing(facing()).world({double(command.side),0,double(command.forward)}).unit();
        if (command.jump && !held) buffer=6;
        held=command.jump;
        auto drive = [&](double velocity, double input) {
            return checked(tide_drive(mm(velocity),mm(input),grounded))/1000.;
        };
        auto v = ball.velocity;
        ball.velocity = {drive(v.x,wish.x),checked(tide_vertical(mm(v.y),grace,buffer))/1000.,
                         drive(v.z,wish.z)};
        if (buffer && grace) buffer=grace=0;
        if (buffer) --buffer;
        Vec3 before = ball.position;
        auto move = alpine::move_and_slide(course().solids,ball,dt);
        if (move.exhausted) throw std::runtime_error("motion contact budget exhausted");
        grounded=move.grounded();
        grace=grounded ? 5 : std::max(grace-1,0);
        Vec3 travel = ball.position-before;
        if (grounded) spin=Vec3{travel.z,0,-travel.x}/radius;
        if (spin.length()>1e-8) {
            auto rotate=[&](Vec3 p) { return p.rotated(spin.unit(),spin.length()); };
            roll=Basis::facing(rotate(roll.forward),rotate(roll.up));
        }
        auto pad=course().pads[gates];
        if (before.z<pad.gate && ball.position.z>=pad.gate) {
            auto point=before + travel*((pad.gate-before.z)/travel.z);
            if (checked(tide_pass(mm(point.x-pad.lane),mm(point.y-pad.height-1.55)))) {
                ++gates;
                last_gate=elapsed;
            }
            else recover();
        } else if (ball.position.y < -3.4) recover();
    }
};
}
