#include <alpine/character.hpp>
#include <alpine/history.hpp>
#include <cstdio>
#include <stdexcept>
#include <string>

using namespace alpine;
constexpr double dt=1./60;
constexpr double radius=.3, half=.6;
void expect(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}
bool close(double a,double b) { return std::abs(a-b)<1e-5; }
Character spawn(double x,double y=0,double z=0) {
    return {{{x,y+radius+half,z},{},radius,half}};
}
void ramp(Terrain& scene, double grade) {
    Vec3 a{0,0,-3},b{6,grade*6,-3},c{6,grade*6,3},d{0,0,3};
    scene.ground.emplace_back(a,b,c,7,2);
    scene.ground.emplace_back(a,d,c,8,2);
}
void advance(Terrain const& scene,Character& actor,Vec3 speed={},double jump=0) {
    auto m=walk(scene,actor,{speed,jump},dt);
    expect(!m.exhausted,"solver exhausted");
}
void grades() {
    Terrain scene;
    ramp(scene,.5);
    scene.solids.push_back({{-4,-.5,-3},{0,0,3},1});
    scene.solids.push_back({{6,2.5,-3},{10,3,3},2});
    auto hit=sweep_ground(scene.ground,{2,9,0},radius,half,{0,-20,0});
    double rise=radius*(std::sqrt(1.25)-1);
    expect(hit.hit && close(hit.fraction,(9-1-.9-rise)/20),"fast slope sweep");
    expect(!sweep_ground(scene.ground,{2,9,0},radius,half,{0,-20,0},1).hit,"mask");
    expect(!sweep_ground(scene.ground,{2,0,0},radius,half,{0,8,0}).hit,"backface");
    expect(!sweep_ground(scene.ground,{2,9,4},radius,half,{0,-20,0}).hit,"finite extent");
    auto actor=spawn(-1);
    for (int i=0; i<160; ++i) {
        advance(scene,actor,{3,0,0});
        expect(actor.grounded(),"lost uphill support");
        double x=actor.body.position.x;
        if (x>.3 && x<5.7) expect(close(actor.body.feet().y,x*.5+rise),"slope height");
    }
    expect(close(actor.body.position.x,7) && close(actor.body.feet().y,3),"crest");
    for (int i=0; i<80; ++i) {
        advance(scene,actor,{-3,0,0});
        expect(actor.grounded(),"lost downhill support");
    }
    auto rest=actor.body.position;
    for (int i=0; i<300; ++i) advance(scene,actor);
    expect((actor.body.position-rest).length()<1e-5,"idle drift");
    for (int i=0; i<80; ++i) advance(scene,actor,{-3,0,0});
    expect(close(actor.body.feet().y,0) && actor.grounded(),"base");
    Terrain steep;
    ramp(steep,2);
    steep.solids.push_back({{-3,-1,-3},{0,0,3},1});
    actor=spawn(-1);
    for (int i=0; i<80; ++i) advance(steep,actor,{3,0,0});
    expect(actor.body.position.x<0 && close(actor.body.feet().y,0),"steep ascent");
    std::puts("PASS continuous ramp ascent, seam, crest, descent, idle and slope limit");
}
void movers() {
    Terrain scene;
    scene.platforms.push_back({{{-2,-.4,-2},{2,0,2},21}, {.025,.01,0}});
    auto actor=spawn(0);
    auto& lift=scene.platforms[0];
    for (int i=0;i<180;++i) {
        if (i==90) lift.displacement=lift.displacement*(-1);
        advance(scene,actor);
        lift.start.low=lift.start.low+lift.displacement;
        lift.start.high=lift.start.high+lift.displacement;
        expect(actor.grounded() && actor.support.id==21,"lost lift");
        expect(close(actor.body.feet().y,lift.start.high.y),"lift height");
    }
    expect(close(actor.body.position.x,0),"round trip drift");
    advance(scene,actor,{},6);
    expect(!actor.grounded() && close(actor.body.velocity.y,5.4) &&
           close(actor.body.velocity.x,-1.5),"jump momentum");
    scene.platforms={{{{-3,-1,-2},{-2,2,2},31},{4,0,0}}};
    actor=spawn(0,1);
    advance(scene,actor);
    expect(close(actor.body.position.x,2.3),"fast lateral push");
    scene.platforms={{{{-2,-1,-2},{2,0,2},11},{0,.4,0}}};
    scene.solids={{{-2,2,-2},{2,3,2},12}};
    actor=spawn(0);
    auto initial=actor.body.position;
    auto motion=walk(scene,actor,{},dt);
    expect(motion.exhausted && (actor.body.position-initial).length()==0,"crush rollback");
    std::puts("PASS translating lift, inherited momentum, side push and blocked lift rollback");
}

struct Crossing {
    using input_type=WalkInput;
    Character actor=spawn(-1);
    std::uint64_t time=0;
    std::uint64_t tick() const { return time; }
    void step(WalkInput cmd) {
        Terrain world;
        ramp(world,.5);
        world.solids={{{-4,-.5,-3},{0,0,3},1}, {{6,2.5,-3},{8,3,3},2},
                      {{19,3.5,-3},{25,4.5,3},3}};
        auto pose=[](std::uint64_t t) {
            double f=std::clamp((double(t)-180)/120,0.,1.);
            return Vec3{10+6*f,3+2*f,0};
        };
        Vec3 start=pose(time);
        world.platforms.push_back({{start-Vec3{2,.4,2},start+Vec3{2,0,2},42},pose(time+1)-start});
        advance(world,actor,cmd.velocity,cmd.jump);
        ++time;
    }
};

void crossing() {
    Crossing reference;
    History<Crossing> client(80);
    for (unsigned t=0;t<355;++t) {
        WalkInput input{{t<165 || (t>=282 && t<350) ? 4. : 0.,0,0},t==282 ? 6.5 : 0.};
        reference.step(input);
        auto& actor=reference.actor;
        if ((t<282 && !actor.grounded()) || (t>=163 && t<282 && actor.support.id!=42))
            throw std::runtime_error("boarding or transport failed at "+std::to_string(t));
        if (t==281) {
            expect(close(actor.body.position.x,15.1) && close(actor.body.feet().y,4.7),
                   "rider changed local coordinates");
        }
        client.step({input.velocity,0});
        if (t==335) {
            expect(client.current().actor.body.feet().y<3,"missing jump did not fall");
            expect(client.correct(282,{{4,0,0},6.5}),"late jump refused");
        }
        if (t>=335) {
            const auto& restored=client.current().actor;
            expect((restored.body.position-actor.body.position).length()==0 &&
                   (restored.body.velocity-actor.body.velocity).length()==0 &&
                   restored.support.id==actor.support.id &&
                   (restored.inherited-actor.inherited).length()==0,"replay diverged");
        }
    }
    expect(reference.actor.grounded() && reference.actor.support.id==3,"landing missed");
    std::printf("PASS 355 ticks, ramp to ferry to shore, corrected tick 282, final x=%.4f\n",
                reference.actor.body.position.x);
}

int main() try {
    grades();
    movers();
    crossing();
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
