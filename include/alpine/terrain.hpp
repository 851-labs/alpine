#pragma once
#include <alpine/collision.hpp>

namespace alpine {
// One-sided ground, in metres. Winding is normalized on construction. The
// lower sphere of an upright capsule is the only cap tested against ground.
// Use boxes for vertical sides, ceilings and the underside of a bridge.
struct GroundTriangle {
    Vec3 a, b, c;
    std::uint32_t id;
    std::uint32_t layers;
    Vec3 normal;
    GroundTriangle(Vec3 a, Vec3 b, Vec3 c, std::uint32_t id, std::uint32_t layers=~0u)
        : a(a), b(b), c(c), id(id), layers(layers), normal((b-a).cross(c-a).unit()) {
        if (normal.y<0) {
            std::swap(this->b,this->c);
            normal=normal*(-1);
        }
    }
};

namespace detail {
inline Contact cast_floor(Vec3 start, double radius, Vec3 delta, const GroundTriangle& tri) {
    const Vec3 n=tri.normal;
    if (n.y<=0) return {};
    const double distance=(start-tri.a).dot(n);
    if (distance<0) return {};
    double approach=-delta.dot(n);
    if (distance>=radius && (approach<=0 || distance-radius>approach)) return {};

    // If the first contact with the plane lies inside the patch, the face
    // wins. Adjacent coplanar triangles therefore share a continuous surface.
    double t=distance<radius ? 0 : (distance-radius)/approach;
    Vec3 p=start+delta*t;
    const Vec3 corners[]={tri.a,tri.b,tri.c,tri.a};
    bool inside=true;
    for (int i=0;i<3;++i)
        if ((corners[i+1]-corners[i]).cross(p-corners[i]).dot(n)<-1e-11) inside=false;
    if (inside) return {t,n,std::max(0.,radius-distance),tri.id,true};

    // In edge-local coordinates each segment is a zero-width box. The
    // existing sweep handles both the shaft and its rounded endpoints.
    Contact best;
    for (int i=0;i<3;++i) {
        Vec3 edge=corners[i+1]-corners[i];
        auto frame=Basis::facing(edge,n);
        auto hit=cast_box(frame.local(start-corners[i]),radius,frame.local(delta),
                          {{},{0,0,edge.length()},tri.id});
        if (!hit.hit || (best.hit && hit.fraction>=best.fraction)) continue;
        hit.normal=frame.world(hit.normal);
        if (hit.normal.y>0 && hit.normal.dot(n)>=0) best=hit;
    }
    return best;
}
}

inline Contact sweep_ground(const std::vector<GroundTriangle>& terrain, Vec3 center,
                            double radius, double half_segment, Vec3 delta,
                            std::uint32_t mask=~0u) {
    Contact best;
    Vec3 bottom=center-Vec3{0,half_segment,0};
    for (const auto& triangle : terrain) {
        if (!(triangle.layers & mask)) continue;
        auto hit=detail::cast_floor(bottom,radius,delta,triangle);
        if (hit.hit && (!best.hit || hit.fraction<best.fraction)) best=hit;
    }
    return best;
}
}
