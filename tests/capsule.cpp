#ifdef NDEBUG
#undef NDEBUG
#endif
#include <alpine/collision.hpp>
#include <cassert>
#include <cstdio>

using namespace alpine;
static bool near(double a, double b) { return std::abs(a-b)<1e-6; }

int main() {
    // Floor and a passage with 1.25 m of clearance.
    std::vector<Box> course{{{-8,-1,-8},{8,0,8},1,1},
                            {{-2,1.25,0},{2,2,2},2,2}};
    Capsule person{{0,1,-2},{1,-1,10},.3,.7};
    auto stop=move_and_slide(course,person,.3);
    assert(!stop.exhausted && stop.grounded() && stop.count==2);
    assert(near(person.position.z,-.3) && near(person.position.x,.3));
    assert(near(person.velocity.z,0) && near(person.velocity.x,1));
    assert(try_height(course,person,1));
    assert(near(person.feet().y,0) && near(person.height(),1));
    person.velocity={0,0,10};
    move_and_slide(course,person,.13);
    assert(near(person.position.z,1));
    auto crouched=person;
    assert(!try_height(course,person,2));
    assert((person.position-crouched.position).length()==0 && person.height()==1);
    assert(!try_height(course,person,.4));
    assert(try_height(course,crouched,2,1)); // exclude the passage roof
    person.velocity={0,100,0};
    auto ceiling=move_and_slide(course,person,.1);
    assert(ceiling.count==1 && ceiling.contacts[0].id==2);
    assert(near(person.position.y,.75) && !ceiling.grounded());
    person.velocity={0,-1,10};
    move_and_slide(course,person,.3);
    assert(try_height(course,person,2) && near(person.feet().y,0));

    // The middle of a tall capsule can hit a thin bar that both end caps miss.
    std::vector<Box> bar{{{0,.93,0},{.02,1.07,1},3}};
    Vec3 p{-5,1,.5}, d{10,0,0};
    for(double y : {-.7,.7}) assert(!sweep_sphere(bar,p+Vec3{0,y,0},.3,d).hit);
    auto mid=sweep_capsule(bar,p,.3,.7,d);
    assert(mid.hit && near(mid.fraction,.47) && mid.normal.x==-1);

    // Sweep an end cap past the lip. Exact round clearance matters.
    auto lip=sweep_capsule(course,{0,.7,-1},.3,.3,{0,0,2},2);
    assert(lip.hit && near(lip.fraction,(1-std::sqrt(.3*.3-.25*.25))/2));
    assert(near(lip.normal.y,-.25/.3));
    std::puts("PASS capsule slide, crouch, headroom, ceiling, layer mask, midsection and lip");
}
