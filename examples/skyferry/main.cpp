#include "scene.hpp"
#include "../common/player.hpp"

struct Skyferry {
    using Run=skyferry::Run;
    static constexpr auto title="Skyferry";
    static constexpr int limit=600;
    static bool finished(const Run& run) { return run.finished(); }
    static auto tape(std::uint64_t t) { return skyferry::recorded(t); }
    static skyferry::Command control(sample::Keys k) { return {k.side,k.forward,k.jump}; }

    static void render(alpine::Raster& screen,const Run& run,bool replay) {
        using namespace skyferry;
        Vec3 p=run.actor.body.position;
        double h=p.y-.9;
        Vec3 eye{p.x+3,3.4+.84*h,p.z-7.8};
        Vec3 look{p.x+1.2,1.23+.79*h,p.z};
        alpine::Camera camera{eye,alpine::Basis::facing(look-eye),.90};
        Scene{screen,camera,run.tick()*dt}.draw(run);

        auto label=[&](int x,int y,const std::string& line,Color color) {
            screen.rect(x,y,int(line.size())*12+28,36,night);
            sample::text(screen,x+15,y+11,line,2,color);
        };
        label(20,20,replay?"SKYFERRY / REPLAY":"SKYFERRY",white);
        std::string status="BOARD";
        if (run.failed) status="MISSED";
        else if (run.won()) status="DELIVERED";
        else if (run.actor.support.id==3) status="DOCK";
        else if (run.actor.support.id==42) status=lift(run.tick()).x>=14.7?"JUMP":"RIDE";
        else if (!run.actor.grounded() && run.elapsed) status="AIR";
        label(910-int(status.size())*12,20,status,mint);
        if (!run.tick() && !replay) label(194,478,"WASD MOVE   SPACE JUMP   R REPLAY   ESC EXIT",white);
        if (run.finished()) label(304,456,run.won()?"DELIVERED  /  ENTER TO RESET":"MISSED  /  ENTER TO RETRY",yellow);
    }
};
int main(int argc,char** argv) {
    return sample::Player<Skyferry>{}.main(argc,argv);
}
