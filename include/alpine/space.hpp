#pragma once
#include <algorithm>
#include <cmath>

namespace alpine {
struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 b) const { return {x+b.x, y+b.y, z+b.z}; }
    Vec3 operator-(Vec3 b) const { return {x-b.x, y-b.y, z-b.z}; }
    Vec3 operator*(double s) const { return {x*s, y*s, z*s}; }
    Vec3 operator/(double s) const { return *this * (1/s); }
    double dot(Vec3 b) const { return x*b.x + y*b.y + z*b.z; }
    Vec3 cross(Vec3 b) const { return {y*b.z-z*b.y, z*b.x-x*b.z, x*b.y-y*b.x}; }
    double length() const { return std::sqrt(dot(*this)); }
    Vec3 unit() const { double d = length(); return d > 1e-12 ? *this / d : Vec3{}; }
    Vec3 rotated(Vec3 axis, double radians) const {
        double c = std::cos(radians), s = std::sin(radians);
        return *this*c + axis.cross(*this)*s + axis*(axis.dot(*this)*(1-c));
    }
};

struct Basis {
    Vec3 right{1,0,0}, up{0,1,0}, forward{0,0,1};
    Vec3 local(Vec3 v) const { return {right.dot(v), up.dot(v), forward.dot(v)}; }
    Vec3 world(Vec3 v) const { return right*v.x + up*v.y + forward*v.z; }
    static Basis facing(Vec3 direction, Vec3 vertical = {0,1,0}) {
        Vec3 f = direction.unit();
        if (!f.dot(f)) return {};
        Vec3 r = vertical.cross(f).unit();
        if (!r.dot(r)) r = (std::abs(f.x) < .9 ? Vec3{1,0,0} : Vec3{0,0,1}).cross(f).unit();
        return {r, f.cross(r), f};
    }
};

// Camera space uses +Z forward and +Y up. Clip before dividing by depth.
struct Camera {
    Vec3 eye;
    Basis basis;
    double vertical_fov = 1.0; // radians
    double near_plane = .1;
    Vec3 view(Vec3 point) const { return basis.local(point - eye); }
    double focal_length(int height) const { return .5*height/std::tan(vertical_fov*.5); }
    Vec3 project(Vec3 point, int width, int height) const {
        auto p = view(point);
        if (p.z < near_plane) return {0,0,p.z};
        double k = focal_length(height)/p.z;
        return {width*.5 + p.x*k, height*.5 - p.y*k, p.z};
    }
};
}
