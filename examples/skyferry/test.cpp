#include "game.hpp"
#include <alpine/history.hpp>
#include <cstdio>

using namespace skyferry;
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
int main() try {
    Run live;
    alpine::History<Run> predicted(90);
    for (unsigned t=0;t<360 && !live.finished();++t) {
        auto input=recorded(t);
        live.step(input);
        predicted.step({input.right,input.forward,false});
        auto& rider=live.actor;
        if (t>=165 && t<282) {
            require(rider.support.id==42 && rider.grounded(),"rider detached");
            require((rider.body.feet()-lift(t+1)).length()<1e-5,"rider slip");
        }
        if (t==335) {
            require(predicted.current().actor.body.feet().y<3,"counterfactual failed");
            require(predicted.correct(282,recorded(282)),"late jump expired");
        }
        if (t>=335) {
            const auto& other=predicted.current();
            require(!other.failed && (rider.body.position-other.actor.body.position).length()==0 &&
                    (rider.body.velocity-other.actor.body.velocity).length()==0 &&
                    other.actor.support.id==rider.support.id && other.success==live.success,
                    "replay divergence");
        }
    }
    require(live.success && live.elapsed==348,"unexpected arrival");
    std::printf("PASS 117 riding ticks, takeoff 282, correction 335, arrival %llu\n",
                (unsigned long long)live.elapsed);
    Run fall;
    for(int t=0;t<180 && !fall.finished();++t) fall.step({0,1});
    require(fall.failed,"side exit did not fall");
    Run waiting;
    for(int t=0;t<1080;++t) waiting.step({t<165,0});
    require(waiting.actor.support.id==42 && (waiting.actor.body.feet()-lift(0)).length()<1e-5,
            "round trip drift");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
