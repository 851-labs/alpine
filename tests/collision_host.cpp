#include <alpine_collision.h>
#include <alpine/collision.hpp>
#include "footprint_cases.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <thread>
#include <vector>

namespace {

using Box = std::array<double, 16>;
using Query = std::array<double, 8>;
using Contact = std::array<double, 6>;
using World = std::vector<double>;

Box box(uint32_t id, double x = 0, double y = 0, double z = 0) {
    return {double(id), x, y, z, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1};
}

void require(bool ok, const char* name) {
    if (!ok) {
        std::fprintf(stderr, "collision_host failed: %s\n", name);
        std::exit(1);
    }
}

World build(const std::vector<Box>& boxes) {
    std::vector<double> input;
    for (const auto& b : boxes)
        input.insert(input.end(), b.begin(), b.end());
    World world(alpine_collision_words(boxes.size()));
    require(!world.empty(), "world size");
    require(alpine_collision_build(input.data(), input.size(), world.data(), world.size()) == 1,
            "build valid world");
    return world;
}

struct Result {
    int32_t status;
    Contact contact;
};

Result sweep(const World& w, const Query& q) {
    Result result{};
    result.contact.fill(std::numeric_limits<double>::quiet_NaN());
    result.status = alpine_collision_sweep(w.data(), w.size(), q.data(), q.size(),
                                          result.contact.data(), result.contact.size());
    return result;
}

Result check(const char* name, const World& world, const Query& q, int status,
           Contact expected = {}, double tolerance = 1e-7) {
    const auto actual = sweep(world, q);
    bool ok = actual.status == status;
    if (status == 1) {
        ok = ok && actual.contact[0] == expected[0];
        for (size_t i = 1; i < expected.size(); ++i)
            ok = ok && std::abs(actual.contact[i] - expected[i]) <= tolerance;
    }
    if (ok) return actual;
    std::fprintf(stderr, "%s query", name);
    for (double v : q) std::fprintf(stderr, " %.17g", v);
    std::fprintf(stderr, "\nexpected %d", status);
    if (status == 1)
        for (double v : expected) std::fprintf(stderr, " %.17g", v);
    std::fprintf(stderr, "\nreceived %d", int(actual.status));
    if (actual.status == 1)
        for (double v : actual.contact) std::fprintf(stderr, " %.17g", v);
    std::fprintf(stderr, "\n");
    std::exit(1);
}

void analytic() {
    const World w = build({box(7)});
    check("flush inward", w, {2,0,0, -1,0,0, 1,0}, 1, {7,0, 1,0,0, 0});
    check("flush outward", w, {2,0,0, 1,0,0, 1,0}, 0);
    check("flush parallel", w, {2,0,0, 0,0,4, 1,0}, 0);
    check("flush stationary", w, {2,0,0, 0,0,0, 1,0}, 0);
    check("overlap separating", w, {1.75,0,0, 1,0,0, 1,0}, 1, {7,0, 1,0,0, .25});
    check("endpoint", w, {-6,0,0, 4,0,0, 1,0}, 1, {7,1, -1,0,0, 0});
    check("capsule bottom", w, {0,6,0, 0,-4,0, 1,2}, 1, {7,.5, 0,1,0, 0});
    check("capsule shaft", w, {4,2,0, -4,0,0, 1,2}, 1, {7,.5, 1,0,0, 0});

    // A 3:4:5 edge normal and a 2:1:2 corner normal give rational roots.
    check("edge", w, {3.6,0,1.8, -4,0,0, 1,0}, 1, {7,.5, .6,0,.8, 0});
    check("edge tangent", w, {4,0,2, -8,0,0, 1,0}, 0);
    check("corner", w, {7,2,3, -8,0,0, 3,0}, 1, {7,.5, 2./3,1./3,2./3, 0});
    check("cap corner", w, {7,4,3, -8,0,0, 3,2}, 1, {7,.5, 2./3,1./3,2./3, 0});
    check("corner tangent", w, {4,4,5, -8,0,0, 5,0}, 0);
    check("expanded box false positive", w, {4,1.8,1.8, -8,0,0, 1,0}, 0);
    check("edge penetration", w, {1.3,0,1.4, 0,0,0, 1,0}, 1, {7,0, .6,0,.8, .5});

    const Box yaw = {8, 10,2,5, 2,1,1, .8,0,-.6, 0,1,0, .6,0,.8};
    check("yaw capsule", build({yaw}), {14,3,2, -3.2,0,2.4, 1,1}, 1,
          {8,.5, .8,0,-.6, 0});
    const Box tilt = {9, 0,0,0, 2,1,1, .8,.6,0, -.6,.8,0, 0,0,1};
    const World rotated = build({tilt});
    check("tilted sphere sweep", rotated, {4,3,0, -3.2,-2.4,0, 1,0}, 1,
          {9,.5, .8,.6,0, 0});
    check("tilted capsule unsupported", rotated, {4,3,0, -3.2,-2.4,0, 1,1}, -2);

    const Query line = {-6,0,0, 12,0,0, 1,0};
    check("input tie", build({box(UINT32_MAX), box(0)}), line, 1,
          {double(UINT32_MAX),1./3, -1,0,0, 0});
    check("reversed tie", build({box(0), box(UINT32_MAX)}), line, 1,
          {0,1./3, -1,0,0, 0});
    check("earlier second", build({box(8,3), box(6)}), line, 1,
          {6,1./3, -1,0,0, 0});
}

// Construct contact in world space, then vary the origin and the yaw.
// A slight intentional overlap must still block a separating cast.
void translated_contacts() {
    const uint32_t layers[] = {1};
    for (double offset : {0., 1., 10., 30., 100.}) {
        for (int degrees = 0; degrees < 90; ++degrees) {
            const double angle = degrees * (std::acos(-1.) / 180.);
            const double c = std::cos(angle), s = std::sin(angle);
            const World w = build({Box{7, offset,0,-offset, 1,1,1, c,0,-s, 0,1,0, s,0,c}});
            for (double margin : {0., .11}) {
                const double x = offset + (1 + margin) * c;
                const double z = -offset - (1 + margin) * s;
                auto verify = [&](bool ok, const char* what) {
                    if (!ok) {
                        std::fprintf(stderr, "offset=%g yaw=%d margin=%g ", offset, degrees, margin);
                        require(false, what);
                    }
                };
                Contact hit{};
                auto cast = [&](double dx, double dz, double inset) {
                    const double q[] = {x-inset*c,0,z+inset*s, dx,0,dz, margin};
                    return alpine_collision_grown_box(w.data(),w.size(),layers,1,1,q,7,hit.data(),6);
                };
                verify(cast(s,c,0)==0, "flush parallel");
                verify(cast(c,-s,0)==0, "flush separating");
                verify(cast(-c,s,0)==1 && hit[1]==0 && hit[5]==0, "flush inward");
                verify(cast(c,-s,1e-10)==1 && hit[1]==0 && hit[5]>0, "embedded separating");
                if (margin == 0) continue;
                for (double inset : {0., 1e-10}) {
                    const double q[] = {x-inset*c,0,z+inset*s,margin,1};
                    const int expected = inset > 0;
                    verify(alpine_collision_cylinder(w.data(),w.size(),layers,1,1,q,5,hit.data(),2)==expected,
                           "cylinder wall");
                    verify(alpine_collision_support(w.data(),w.size(),layers,1,1,q,5,hit.data(),2)==expected,
                           "support edge");
                }
            }
        }
    }
    std::puts("collision_contacts offsets=5 angles=90 queries=5400");
}

void masked_queries() {
    const World world = build({box(23), box(42, 0, 1, 0)});
    const uint32_t layers[] = {1, 0x80000000u};
    const double q[] = {-2, 1.1, 1.1, 4, 0, 0, .125};
    Contact result{};
    auto grown = [&](uint32_t mask) {
        return alpine_collision_grown_box(world.data(), world.size(), layers, 2, mask,
                                          q, 7, result.data(), result.size());
    };
    require(grown(1)==1 && result[0]==23 && result[1]==.21875 && result[2]==-1,
            "square corner hit");
    require(grown(layers[1])==1 && result[0]==42 && result[1]==.21875,
            "high layer bit");
    require(grown(0)==0 && !alpine_collision_last_trap_code(), "mask excludes all");
    require(alpine_collision_grown_box(world.data(),world.size(),layers,1,1,
                                       q,7,result.data(),6)==-1, "short layer array");
    require(alpine_collision_floor(1.25,-2,.25,0,.00001)==.5, "floor crossing");
    const double band[] = {0, 1, 0, .4, 2};
    double found[2]{};
    require(alpine_collision_cylinder(world.data(),world.size(),layers,2,1,
                                      band,5,found,2)==0, "flush feet");
    require(alpine_collision_cylinder(world.data(),world.size(),layers,2,UINT32_MAX,
                                      band,5,found,2)==1 && found[0]==42, "blocking step");
    require(alpine_collision_support(world.data(),world.size(),layers,2,UINT32_MAX,
                                     band,5,found,2)==1 && found[0]==42 && found[1]==2,
            "highest in reach");
    require(alpine_collision_support(world.data(),world.size(),layers,2,1,
                                     band,5,found,2)==1 && found[0]==23 && found[1]==1,
            "lowest reachable boundary");
    const World yaw = build({{8, 0,0,0, 1,1,1, .8,0,-.6, 0,1,0, .6,0,.8}});
    // The expanded corner projects more than the margin onto world X.
    const double rotated[] = {1.565,0,.224, 0,0,0, .125};
    require(alpine_collision_grown_box(yaw.data(),yaw.size(),layers,1,1,rotated,7,
                                       result.data(),6)==1 && result[0]==8,
            "rotated growth survives broad phase");
}

void shared_layers() {
    constexpr size_t count=170;
    std::vector<Box> boxes;
    std::vector<uint32_t> layers;
    for (size_t i=0; i<count; ++i) {
        const double x=10*(i%17), z=10*(i/17);
        boxes.push_back({double(100+i),x,0,z, 1,1,1, .8,0,-.6, 0,1,0, .6,0,.8});
        layers.push_back(1u<<(i%4));
    }
    const auto world=build(boxes);
    const auto before=world;
    const auto original=layers;
    std::array<std::thread,4> workers;
    for (size_t t=0; t<workers.size(); ++t) {
        workers[t]=std::thread([&,t] {
            const uint32_t mask=1u<<t;
            for (size_t n=0; n<count*8; ++n) {
                const auto i=(n+t*17)%count;
                const auto &b=boxes[i];
                const int hit=(i%4==t);
                const double path[]={b[1]-2.4,0,b[3]+1.8, 4.8,0,-3.6, .125};
                const double band[]={b[1],0,b[3],.25,2};
                double out[6]{};
                auto ok=alpine_collision_grown_box(world.data(),world.size(),layers.data(),count,
                                                     mask,path,7,out,6);
                require(ok==hit && !alpine_collision_last_trap_code() &&
                        (!hit || (out[0]==b[0] && std::abs(out[1]-.3125)<1e-12)),
                        "shared rotated cast");
                for (auto query : {alpine_collision_cylinder,alpine_collision_support}) {
                    ok=query(world.data(),world.size(),layers.data(),count,mask,band,5,out,2);
                    require(ok==hit && !alpine_collision_last_trap_code() &&
                            (!hit || (out[0]==b[0] && out[1]==1)), "shared footprint");
                }
            }
        });
    }
    for (auto& w:workers) w.join();
    require(world==before && layers==original,"shared geometry or masks mutated");
    std::printf("collision_layers boxes=%zu readers=%zu queries=%zu\n",
                count,workers.size(),count*8*3*workers.size());
}

void invalid_inputs() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    World storage(alpine_collision_words(1));
    const Box b = box(1);
    auto reject = [&](size_t field, double value, const char* label) {
        Box bad = b;
        bad[field] = value;
        require(alpine_collision_build(bad.data(), bad.size(), storage.data(), storage.size()) == 0,
                label);
    };
    reject(0, -1, "negative id");
    reject(0, 4294967296., "oversize id");
    reject(0, .5, "fractional id");
    reject(1, nan, "nan center");
    reject(4, 0, "zero extent");
    reject(5, -1, "negative extent");
    reject(6, inf, "infinite extent");
    reject(7, 2, "axis length");
    Box parallel = b;
    parallel[10] = 1;
    parallel[11] = 0;
    require(alpine_collision_build(parallel.data(), 16, storage.data(), storage.size()) == 0,
            "parallel unit axes");
    require(alpine_collision_build(b.data(), 15, storage.data(), storage.size()) == 0,
            "partial box");
    require(alpine_collision_build(b.data(), 16, storage.data(), storage.size()-1) == 0,
            "short build storage");

    const World w = build({b});
    const Query q = {-4,0,0, 8,0,0, 1,0};
    Contact out{};
    require(alpine_collision_sweep(w.data(), w.size(), q.data(), 7, out.data(), 6) == -1,
            "short query");
    require(alpine_collision_sweep(w.data(), w.size(), q.data(), 8, out.data(), 5) == -1,
            "short output");
    require(alpine_collision_sweep(w.data(), w.size()-1, q.data(), 8, out.data(), 6) == -1,
            "short world");
    check("nan origin", w, {nan,0,0, 8,0,0, 1,0}, -1);
    check("infinite displacement", w, {-4,0,0, inf,0,0, 1,0}, -1);
    check("negative radius", w, {-4,0,0, 8,0,0, -1,0}, -1);
    check("negative half segment", w, {-4,0,0, 8,0,0, 1,-1}, -1);
}

// Compare the public native path and the generated Blood ABI on the same
// inputs. Include the old long-path miss and the escape-direction tie.
void parity() {
    const auto world = build({box(7)});
    const std::vector<alpine::Box> boxes{{{-1,-1,-1},{1,1,1},7}};
    auto compare = [&](const Query& q) {
        const auto c = alpine::sweep_capsule(boxes, {q[0],q[1],q[2]}, q[6], q[7],
                                               {q[3],q[4],q[5]});
        check("native parity", world, q, c.hit ? 1 : 0,
              {double(c.id),c.fraction,c.normal.x,c.normal.y,c.normal.z,c.penetration}, 1e-10);
    };
    compare({10000001,0,0, -20000000,0,0, .05,0});
    compare({0,0,0, 0,0,0, .5,0});
    uint32_t seed = 754;
    auto coord = [&] {
        seed = seed * 1664525u + 1013904223u;
        return 6.0 * seed / UINT32_MAX - 3.0;
    };
    for (int i=0; i<4000; ++i) {
        Query q{coord(),coord(),coord(), coord(),coord(),coord(),
                .05 + .4*std::abs(coord()), i%2 ? .75 : 0.};
        compare(q);
    }
}

void readers() {
    constexpr int count = 300, threads = 4, rounds = 8;
    std::vector<Box> boxes;
    std::vector<Query> queries;
    for (int i = 0; i < count; ++i) {
        const double x = 10 * (i % 20), z = 10 * (i / 20);
        boxes.push_back(box(1000+i, x, 0, z));
        queries.push_back({x-4,0,z, 8,0,0, .5, (i%2) * .75});
        queries.push_back({x-4,0,z+3, 8,0,0, .5, (i%2) * .75});
    }
    const World world = build(boxes);
    const World snapshot = world;
    std::vector<Result> baseline;
    for (size_t i = 0; i < queries.size(); ++i) {
        const Contact expected = {1000.+double(i/2), .3125, -1,0,0, 0};
        baseline.push_back(check("grid", world, queries[i], i%2 ? 0 : 1, expected));
    }

    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::array<std::thread, threads> workers;
    std::array<size_t, threads> failures{};
    for (int t = 0; t < threads; ++t) {
        workers[t] = std::thread([&, t] {
            ++ready;
            while (!go.load()) std::this_thread::yield();
            for (size_t n = 0; n < rounds * queries.size(); ++n) {
                const size_t i = (n + t*137) % queries.size();
                const auto actual = sweep(world, queries[i]);
                const auto& expected = baseline[i];
                if (actual.status != expected.status ||
                    (actual.status == 1 && actual.contact != expected.contact)) {
                    failures[t] = n+1;
                    return;
                }
            }
        });
    }
    while (ready.load() != threads) std::this_thread::yield();
    const auto start = std::chrono::steady_clock::now();
    go.store(true);
    for (auto& worker : workers) worker.join();
    const double elapsed = std::chrono::duration<double>(
        std::chrono::steady_clock::now()-start).count();
    for (int t = 0; t < threads; ++t) {
        if (failures[t]) {
            const size_t n = failures[t]-1;
            std::fprintf(stderr, "reader %d round %zu grid query %zu differs from serial\n",
                         t, n/queries.size(), (n+t*137)%queries.size());
            std::exit(1);
        }
    }
    require(std::memcmp(world.data(), snapshot.data(), world.size()*sizeof(double)) == 0, "reader changed world");
    require(elapsed > 0, "timer resolution");
    const size_t calls = threads * rounds * queries.size();
    std::printf("collision_host boxes=%d readers=%d sweeps=%zu seconds=%.6f sweeps_per_s=%.0f\n",
                count, threads, calls, elapsed, double(calls)/elapsed);
}

// Fixed paths enter a flat face well inside both side bounds or clear
// the entire fixture. No ties, grazing, endpoint or start-solid cases.
void static_fixtures() {
    std::vector<Box> boxes = {box(31,8,0,0), box(17,-8,0,0), box(53,0,0,8)};
    for (auto& b : boxes) {
        b[4] = 1.5;
        b[5] = 2;
        b[6] = 1.25;
    }
    const World world = build(boxes);
    const std::array<Query, 8> paths = {{
        {-16, .25, 0, 32,0,.5, .5,0},
        {16, -.5, 0, -32,0,0, .25,0},
        {0, 0, 0, .5,0,16, .75,0},
        {0, 0, 16, 0,0,-16, .25,0},
        {-8, 10, .5, 0,-20,0, .5,0},
        {8, -10, .5, 0,20,0, .5,0},
        {-16, 5, 0, 32,0,0, .5,0},
        {4, 0, -10, 0,0,24, .5,0}
    }};
    // Closed-form face contacts for the six hits, followed by two misses.
    const std::array<Contact, 6> hits = {{
        {17, 6./32, -1,0,0, 0}, {31, 6.25/32, 1,0,0, 0},
        {53, 6./16, 0,0,-1, 0}, {53, 6.5/16, 0,0,1, 0},
        {17, 7.5/20, 0,1,0, 0}, {31, 7.5/20, 0,-1,0, 0}
    }};
    for (size_t i = 0; i < paths.size(); ++i) {
        const bool hit = i < hits.size();
        check("static fixture", world, paths[i], hit ? 1 : 0, hit ? hits[i] : Contact{});
    }
}

} // namespace

int main() {
    analytic();
    invalid_inputs();
    masked_queries();
    translated_contacts();
    check_footprint_cases();
    shared_layers();
    static_fixtures();
    parity();
    readers();
    return 0;
}
