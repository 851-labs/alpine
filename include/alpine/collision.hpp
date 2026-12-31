#pragma once
#include <alpine/space.hpp>
#include <array>
#include <cstdint>
#include <vector>

namespace alpine {
struct Box {
    Vec3 low, high;
    std::uint32_t id = 0;
    std::uint32_t layers = ~0u;
    Vec3 closest(Vec3 p) const {
        return {std::clamp(p.x,low.x,high.x), std::clamp(p.y,low.y,high.y),
                std::clamp(p.z,low.z,high.z)};
    }
};

struct Contact {
    double fraction = 1; // fraction along the supplied displacement
    Vec3 normal{};
    double penetration = 0;
    std::uint32_t id = 0;
    bool hit = false;
};

namespace detail {
inline Contact cast_box(Vec3 start, double radius, Vec3 delta, const Box& box) {
    // Cheap rejection using the bounds of the entire swept volume.
    Vec3 end = start + delta;
    auto clear = [radius](double a,double b,double lo,double hi) {
        return std::max(a,b)+radius < lo || std::min(a,b)-radius > hi;
    };
    if (clear(start.x,end.x,box.low.x,box.high.x) ||
        clear(start.y,end.y,box.low.y,box.high.y) ||
        clear(start.z,end.z,box.low.z,box.high.z)) return {};

    Vec3 gap = start - box.closest(start);
    double distance = gap.length();
    if (distance == 0) {
        // Inside a solid, choose the shortest escape with stable tie breaks.
        auto a = start-box.low, b = box.high-start;
        double depths[] = {a.x,b.x,a.y,b.y,a.z,b.z};
        Vec3 axes[] = {{-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}};
        auto index = std::min_element(depths,depths+6)-depths;
        return {0, axes[index], radius+depths[index], box.id, true};
    }
    if (distance < radius)
        return {0, gap/distance, radius-distance, box.id, true};

    // The closest point changes formula at each face plane. Between crossings,
    // the separation is affine. Solve |gap + velocity*t| = radius on each
    // interval, including the rounded corners and edges of the swept shape.
    double times[8] = {0,1};
    int n = 2;
    auto plane = [&](double p, double v, double boundary) {
        if (v == 0) return;
        double t = (boundary-p)/v;
        if (t <= 0 || t >= 1) return;
        int i = n++;
        while (i > 0 && times[i-1] > t) {
            times[i] = times[i-1];
            --i;
        }
        times[i] = t;
    };
    for (Vec3 p : {box.low,box.high}) {
        plane(start.x,delta.x,p.x);
        plane(start.y,delta.y,p.y);
        plane(start.z,delta.z,p.z);
    }
    for (int i=1; i<n; ++i) {
        double lo = times[i-1], span = times[i]-lo;
        if (span == 0) continue;
        Vec3 p = start + delta*lo;
        Vec3 mid = start + delta*(lo + .5*span);
        Vec3 v = delta;
        if (mid.x >= box.low.x && mid.x <= box.high.x) v.x = 0;
        if (mid.y >= box.low.y && mid.y <= box.high.y) v.y = 0;
        if (mid.z >= box.low.z && mid.z <= box.high.z) v.z = 0;
        Vec3 d = p-box.closest(p);
        double b = d.dot(v);
        if (b >= 0) continue;
        double c = d.dot(d)-radius*radius;
        // Use the distance across the path. The two squared terms in
        // b*b - v.dot(v)*c almost cancel for a long, head-on sweep.
        Vec3 cross = d.cross(v);
        double discriminant = radius*radius*v.dot(v) - cross.dot(cross);
        if (discriminant <= 0) continue;
        double root = std::sqrt(discriminant);
        double t = std::max(0., c/(-b+root));
        if (t <= span + 1e-12) {
            Vec3 normal = v.cross(cross) - v*root;
            return {std::min(1.,lo+t), normal/normal.length(), 0, box.id, true};
        }
    }
    return {};
}
}

// Vertical capsule centered at position. half_segment is the distance from
// the midpoint to either cap center. A zero length segment gives a sphere.
struct Capsule {
    Vec3 position, velocity;
    double radius, half_segment;
    double height() const { return 2*(radius+half_segment); }
    Vec3 feet() const { return position-Vec3{0,radius+half_segment,0}; }
};

// Positive radius, nonnegative half_segment, ordered bounds, finite coordinates.
// Equal hits keep input order.
inline Contact sweep_capsule(const std::vector<Box>& boxes, Vec3 start, double radius,
                             double half_segment, Vec3 delta, std::uint32_t mask = ~0u) {
    Contact best;
    for (const auto& box : boxes) {
        if (!(mask & box.layers)) continue;
        // A vertical segment swept against an axis-aligned box extends
        // only its Y interval. The remaining radius uses the sphere solver.
        Box expanded=box;
        expanded.low.y-=half_segment;
        expanded.high.y+=half_segment;
        auto contact = detail::cast_box(start,radius,delta,expanded);
        if (contact.hit && (!best.hit || contact.fraction < best.fraction)) best = contact;
    }
    return best;
}

inline Contact sweep_sphere(const std::vector<Box>& boxes, Vec3 start, double radius,
                            Vec3 delta, std::uint32_t mask = ~0u) {
    return sweep_capsule(boxes,start,radius,0,delta,mask);
}

// Start in a valid pose. Shrinking removes volume. Extending adds only
// the sweep of the upper cap. A blocked stand leaves the pose untouched.
inline bool try_height(const std::vector<Box>& boxes, Capsule& body, double height,
                       std::uint32_t mask = ~0u) {
    if (!std::isfinite(height) || height<2*body.radius) return false;
    double change = height-body.height();
    if (change>0) {
        Vec3 top = body.position+Vec3{0,body.half_segment,0};
        auto hit = sweep_sphere(boxes,top,body.radius,{0,change,0},mask);
        if (hit.hit && hit.fraction<1) return false;
    }
    body.position.y+=change*.5;
    body.half_segment=height*.5-body.radius;
    return true;
}

struct Sphere {
    Vec3 position, velocity;
    double radius;
};

struct Motion {
    std::array<Contact, 6> contacts{};
    int count = 0;
    bool exhausted = false;
    bool grounded(Vec3 up = {0,1,0}, double threshold = .7) const {
        for (int i=0; i<count; ++i)
            if (contacts[i].normal.dot(up) >= threshold) return true;
        return false;
    }
};

inline Motion move_and_slide(const std::vector<Box>& boxes, Capsule& body, double seconds,
                             std::uint32_t mask = ~0u) {
    Motion motion;
    while (motion.count < int(motion.contacts.size())) {
        auto delta = body.velocity*seconds;
        auto hit = sweep_capsule(boxes,body.position,body.radius,body.half_segment,delta,mask);
        if (!hit.hit) {
            body.position = body.position + delta;
            return motion;
        }
        motion.contacts[motion.count++] = hit;
        body.position = body.position + delta*hit.fraction + hit.normal*(hit.penetration+1e-7);
        body.velocity = body.velocity - hit.normal*std::min(0.,body.velocity.dot(hit.normal));
        seconds *= 1-hit.fraction;
    }
    // Stop at the last safe point instead of integrating unchecked through geometry.
    motion.exhausted = true;
    return motion;
}

inline Motion move_and_slide(const std::vector<Box>& boxes, Sphere& body, double seconds,
                             std::uint32_t mask = ~0u) {
    Capsule point{body.position,body.velocity,body.radius,0};
    auto result=move_and_slide(boxes,point,seconds,mask);
    body.position=point.position;
    body.velocity=point.velocity;
    return result;
}

// Retract the boom before a wall can hide the subject. Start outside solids.
inline Camera chase_camera(const std::vector<Box>& boxes, Vec3 pivot, Vec3 offset,
                           Vec3 target, double clearance = .25, std::uint32_t mask = ~0u) {
    auto hit = sweep_sphere(boxes,pivot,clearance,offset,mask);
    Vec3 eye = pivot + offset*hit.fraction + hit.normal*hit.penetration;
    return {eye, Basis::facing(target-eye)};
}
}
