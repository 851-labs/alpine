#pragma once
#include <alpine/terrain.hpp>

namespace alpine {
// Geometry at a command boundary. displacement is the platform's complete
// translation from this tick to the next. The caller owns the platform clock.
struct Platform {
    Box start;
    Vec3 displacement;
};
struct Terrain {
    std::vector<Box> solids;
    std::vector<GroundTriangle> ground;
    std::vector<Platform> platforms;
};

struct SurfaceHit {
    Contact contact;
    Vec3 displacement{}; // full platform tick, even for a partial sweep
    bool moving=false;
};

// Sweep over [begin, begin+span] within a single tick. Set span to zero
// for an instantaneous query against the scene frozen at begin.
inline SurfaceHit sweep_terrain(const Terrain& scene, const Capsule& body, Vec3 travel,
                                double begin=0, double span=1, std::uint32_t mask=~0u) {
    SurfaceHit best{sweep_capsule(scene.solids,body.position,body.radius,body.half_segment,travel,mask)};
    auto prefer=[&](Contact h) {
        return h.hit && (!best.contact.hit || h.fraction<best.contact.fraction);
    };
    auto floor=sweep_ground(scene.ground,body.position,body.radius,body.half_segment,travel,mask);
    if (prefer(floor)) best={floor};
    for (const auto& platform : scene.platforms) {
        if (!(mask & platform.start.layers)) continue;
        Box box=platform.start;
        box.low.y-=body.half_segment;
        box.high.y+=body.half_segment;
        auto hit=detail::cast_box(body.position-platform.displacement*begin,body.radius,
                                  travel-platform.displacement*span,box);
        if (prefer(hit)) best={hit,platform.displacement,true};
    }
    return best;
}

struct WalkSettings {
    double gravity=24;       // downward acceleration
    double min_up=.707107;   // minimum Y component of walkable normals
    double snap=.12;         // maximum follow distance across downhill seams
    std::uint32_t mask=~0u;
};
struct WalkInput {
    Vec3 velocity;           // desired horizontal velocity relative to support
    double jump=0;           // positive takeoff speed on a jump edge
};
struct Character {
    Capsule body;
    Contact support{};
    Vec3 inherited{};        // horizontal momentum retained in flight
    bool grounded() const { return support.hit; }
};

namespace detail {
inline bool walkable(Contact hit, const WalkSettings& settings) {
    return hit.hit && hit.normal.y>=settings.min_up;
}

inline Vec3 surface_velocity(Vec3 desired, Vec3 normal) {
    // Keep the authored horizontal speed on a grade, with no idle drift.
    desired.y=-(normal.x*desired.x+normal.z*desired.z)/normal.y;
    return desired;
}
}

// Advance exactly one command. On exhaustion (e.g. a closing lift trapping
// the capsule) the character stays at the old snapshot. The caller decides
// whether to roll back the platform tick, reset the actor or stop the lift.
inline Motion walk(const Terrain& scene, Character& actor, WalkInput input,
                   double seconds, WalkSettings settings={}) {
    if (!(seconds>0)) return {};
    constexpr double skin=1e-7;
    constexpr double probe=1e-5;
    auto body=actor.body;
    auto inherited=actor.inherited;
    const Vec3 down{0,-1,0};
    auto floor=sweep_terrain(scene,body,down*probe,0,0,settings.mask);
    bool standing=detail::walkable(floor.contact,settings) &&
                  (actor.grounded() || body.velocity.y<=0);
    bool jumping=standing && input.jump>0;
    Vec3 desired{input.velocity.x,0,input.velocity.z};
    if (standing) {
        Vec3 carry=floor.displacement/seconds;
        inherited={carry.x,0,carry.z};
        body.velocity=carry+(jumping ? desired+Vec3{0,input.jump,0}
                                    : detail::surface_velocity(desired,floor.contact.normal));
    } else {
        body.velocity=desired+inherited+Vec3{0,body.velocity.y-settings.gravity*seconds,0};
    }
    Motion motion;
    double begin=0;
    bool landed=false;
    while (begin<1) {
        if (motion.count==int(motion.contacts.size())) {
            motion.exhausted=true;
            return motion;
        }
        double span=1-begin;
        Vec3 delta=body.velocity*(seconds*span);
        auto surface=sweep_terrain(scene,body,delta,begin,span,settings.mask);
        auto hit=surface.contact;
        if (!hit.hit) {
            body.position=body.position+delta;
            break;
        }
        motion.contacts[motion.count++]=hit;
        body.position=body.position+delta*hit.fraction+hit.normal*(hit.penetration+skin);
        begin+=span*hit.fraction;
        Vec3 platform=surface.displacement/seconds;
        auto relative=body.velocity-platform;
        if (detail::walkable(hit,settings) && relative.dot(hit.normal)<0) {
            landed=true;
            // Follow an ascending grade. Preserve horizontal collision
            // response at walls already encountered during this tick.
            if (standing && !jumping)
                relative=detail::surface_velocity(relative,hit.normal);
            else
                relative=relative-hit.normal*relative.dot(hit.normal);
        } else {
            auto normal=hit.normal;
            if (normal.y>0 && normal.y<settings.min_up) {
                // Reject uphill drive on steep ground without converting
                // horizontal motion into artificial lift.
                Vec3 wall=Vec3{normal.x,0,normal.z}.unit();
                relative=relative-wall*std::min(0.,relative.dot(wall));
            }
            relative=relative-normal*std::min(0.,relative.dot(normal));
        }
        body.velocity=relative+platform;
    }

    // Probe the final poses. Initial ground contact alone must never glue
    // a character to a departing ledge or cancel takeoff.
    double reach=standing && !jumping ? std::max(probe,settings.snap) : probe;
    auto end=sweep_terrain(scene,body,down*reach,1,0,settings.mask);
    bool attached=detail::walkable(end.contact,settings) &&
                  ((standing && !jumping) || landed ||
                   body.velocity.y<=end.displacement.y/seconds);
    if (attached) {
        body.position=body.position+down*(reach*end.contact.fraction);
        body.velocity.y=end.displacement.y/seconds;
        inherited={};
    }
    actor={body,attached ? end.contact : Contact{},inherited};
    return motion;
}
}
