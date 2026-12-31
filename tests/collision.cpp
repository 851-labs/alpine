#ifdef NDEBUG
#undef NDEBUG
#endif
#include <alpine/collision.hpp>
#include <cassert>
#include <cstdio>
#include <random>

using namespace alpine;
bool near(double a, double b) { return std::abs(a-b)<1e-6; }

int main() {
    std::vector<Box> wall{{{0,0,0},{.02,2,2},7,1}};
    auto distant = sweep_sphere({{{-1,-1,-1},{1,1,1},2}}, {10000001,0,0}, .05, {-20000000,0,0});
    assert(distant.hit && std::abs(distant.fraction-.4999999975)<1e-13 && distant.normal.x==1);
    auto fast = sweep_sphere(wall,{-8,1,1},.5,{20,0,0});
    assert(fast.hit && fast.id==7 && near(fast.fraction,7.5/20) && fast.normal.x==-1);
    assert(!sweep_sphere(wall,{-8,1,1},.5,{20,0,0},2).hit);
    assert(!sweep_sphere(wall,{-.5,1,1},.5,{-1,0,0}).hit);
    assert(!sweep_sphere(wall,{-2,2.4,2.4},.5,{4,0,0}).hit);
    auto edge = sweep_sphere(wall,{-2,2.3,1},.5,{4,0,0});
    assert(edge.hit && near(edge.fraction,.4) && near(edge.normal.y,.6));
    auto corner = sweep_sphere(wall,{-1,-1,-1},.5,{2,2,2});
    assert(corner.hit && near(corner.fraction,.5-.25/std::sqrt(3.)));
    Sphere overlap{{.001,1,1},{},.5};
    move_and_slide(wall,overlap,0);
    assert(near(overlap.position.x,-.5));
    // Independent oracle: squared distance to a convex box along a line is
    // convex. Search for its minimum, then bisect the first crossing.
    std::mt19937 rng(754);
    auto sample = [&] { return 6.*rng()/rng.max()-3.; };
    for (int i=0; i<4000; ++i) {
        Vec3 start{sample(),sample(),sample()}, end{sample(),sample(),sample()};
        double radius = .05+.4*std::abs(sample());
        auto distance = [&](double t) {
            auto point = start + (end-start)*t;
            return (point-wall[0].closest(point)).length()-radius;
        };
        double lo=0, hi=1;
        for (int j=0;j<65;++j) {
            double a=(2*lo+hi)/3, b=(lo+2*hi)/3;
            if (distance(a)<distance(b)) hi=b; else lo=a;
        }
        auto hit = sweep_sphere(wall,start,radius,end-start);
        assert(hit.hit == (distance(hi)<0));
        if (hit.hit) {
            lo=0;
            for (int j=0;j<40;++j) {
                double mid=(lo+hi)*.5;
                if (distance(mid)<0) hi=mid; else lo=mid;
            }
            assert(near(hi,hit.fraction) && near(hit.normal.length(),1));
        }
    }
    wall.push_back({{-5,-1,-5},{5,0,5},8,2});
    Sphere ball{{-2,1,0},{240,-120,60},.5};
    auto slide = move_and_slide(wall,ball,1./60);
    assert(slide.grounded() && !slide.exhausted && slide.count==2);
    assert(near(ball.position.x,-.5) && near(ball.position.y,.5) && near(ball.position.z,1));
    assert(near(ball.velocity.z,60) && near(ball.velocity.x,0));
    auto cam = chase_camera(wall,{-2,1,1},{5,0,0},{-2,1,1});
    assert(near(cam.eye.x,-.25));
    auto center = cam.project({-2,1,1},800,600);
    assert(near(center.x,400) && near(center.y,300) && center.z>0);
    assert(cam.view({2,1,1}).z<0);
    assert(near(Basis::facing({0,1,0}).up.length(),1));
    std::puts("PASS swept faces, edges, corners, layer mask, depenetration, slide and camera");
}
