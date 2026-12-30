#include "recording.hpp"
#include <alpine/history.hpp>
#include <iostream>

using namespace tideway;
void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}

int main() try {
    Run run;
    alpine::History<Run> prediction(160);
    std::uint64_t hash=14695981039346656037ull;
    int jumps=0;
    while (!run.won() && run.tick()<600) {
        auto tick=run.tick();
        auto cmd=recorded(tick);
        bool jump_requested=cmd.jump;
        int gates=run.gates;
        run.step(cmd);
        if (tick==99) cmd.jump=false;
        prediction.step(cmd);
        if (tick==150) {
            const auto& fallen=prediction.current();
            require(fallen.falls==1 && fallen.gates==1 && fallen.ball.position.z>=8 &&
                    fallen.ball.position.z<13,"missing jump did not restore checkpoint one");
            require(prediction.correct(99,recorded(99)),"late jump outside history");
        }
        if (tick>=150) {
            const auto& other=prediction.current();
            require((other.ball.position-run.ball.position).length()==0 &&
                    (other.ball.velocity-run.ball.velocity).length()==0 &&
                    other.falls==run.falls && other.gates==run.gates, "corrected trace differs");
        }
        if (jump_requested && run.ball.velocity.y>8) ++jumps;
        if (run.gates!=gates) std::cout << "gate " << run.gates << " at tick " << run.tick() << '\n';
        require(!run.falls,"unexpected respawn");
        auto p=run.ball.position, v=run.ball.velocity;
        require(std::isfinite(p.length()),"invalid position");
        for (const auto& box : course().solids)
            require((box.closest(p)-p).length()>=radius-1e-6,"overlap at end of tick");
        auto camera=run.camera();
        auto point=camera.project(p,960,540);
        require(point.z>camera.near_plane && point.x>0 && point.x<960 &&
                point.y>0 && point.y<540,"ball left the camera");
        for(int value : {mm(p.x),mm(p.y),mm(p.z),mm(v.x),mm(v.y),mm(v.z),run.gates,int(run.grounded)}) {
            hash ^= std::uint32_t(value);
            hash *= 1099511628211ull;
        }
    }
    std::cout << run.tick() << " ticks, " << jumps << " jumps, " << run.falls
              << " resets, trajectory " << std::hex << hash << std::dec << '\n';
    require(hash==0xb3eab45c4be0dbc1ull,"millimetre trajectory changed");
    require(run.won() && jumps==3 && run.tick()==392,"recording did not finish on time");

    // A character host can query the same deck and rail set as the ball.
    alpine::Capsule walker{{0,.9,0},{6,-1,2},.32,.58};
    auto curb=alpine::move_and_slide(course().solids,walker,1.);
    require(curb.grounded() && !curb.exhausted && walker.position.x<3.2 &&
            walker.position.x>3.1 && std::abs(walker.position.z-2)<1e-6,
            "capsule did not slide along the first platform curb");
    Run drive;
    for (int i=0; i<100; ++i) drive.step({1});
    require(drive.ball.position.x<3 && drive.ball.position.x>2.8,"curb failed");
    drive.step({0,0,0,false,true});
    require(drive.ball.position.x==0 && drive.falls==1,"manual reset failed");
    for (int i=0;i<41;++i) drive.step({0,0,1});
    for (int i=0;i<18;++i) drive.step({0,1});
    require(drive.ball.position.x>1 && std::abs(drive.ball.position.z)<.1,"camera-relative input failed");
    Run miss;
    for (int i=0;i<100 && !miss.falls;++i) miss.step({1,1});
    require(miss.gates==0 && miss.falls==1,"missed gate was accepted");
    std::cout << "PASS checkpoint, late jump correction, curb, orbit steering and missed gate\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
