#include <cstddef>
#include <cstdint>
#include "lookout.h"
#include <alpine/blood.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

using Matrix = std::array<float, 16>;
using Box = std::array<float, 6>;
constexpr Matrix identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
constexpr size_t capacity = 80;
constexpr uint32_t seed = 0x713ac92du;
constexpr uint32_t guard = 0xdeadbeefu;

struct Scene {
    std::array<uint32_t, 3 * capacity> sections{};
    std::array<float, 6 * capacity> boxes{};
    size_t size = 0;
    uint32_t elements = 0;

    void add(Box box, uint32_t mask = 1) {
        const uint32_t count = 3 * (1 + uint32_t(size % 5));
        sections[3*size] = elements;
        sections[3*size+1] = count;
        sections[3*size+2] = mask;
        std::copy(box.begin(), box.end(), boxes.begin() + 6*size);
        elements += count + (size % 3 == 0 ? 3 : 0);
        ++size;
    }
};

// Test the six homogeneous inequalities before dividing by w. Each plane
// gets its own best corner, even when no single corner is inside the view.
bool intersects(const float* box, const Matrix& m) {
    std::array<double, 6> best;
    best.fill(-std::numeric_limits<double>::infinity());
    for (int i = 0; i < 8; ++i) {
        const double x = box[(i & 1) ? 3 : 0];
        const double y = box[(i & 2) ? 4 : 1];
        const double z = box[(i & 4) ? 5 : 2];
        auto row = [&](int r) {
            const double a = x*m[r], b = y*m[r+4], c = z*m[r+8], d = m[r+12];
            return a+b+c+d;
        };
        const double X = row(0), Y = row(1), Z = row(2), W = row(3);
        const double distances[] = {W+X, W-X, W+Y, W-Y, Z, W-Z};
        for (size_t p = 0; p < best.size(); ++p)
            best[p] = std::max(best[p], distances[p]);
    }
    const double margin = *std::min_element(best.begin(), best.end());
    return margin >= 0;
}

using Output = std::array<uint32_t, 2 * capacity + 2>;

void verify(const char* name, int view, const Scene& s, const Matrix& m, uint32_t mask,
            size_t words, size_t coords, size_t floats, size_t room,
            int expected, const Output& want) {
    Output got;
    got.fill(guard);
    constexpr auto draw = alpine::bind_blood<blood_last_trap_code>(&lookout_draws);
    const auto result = draw(s.elements, s.sections.data(), words, s.boxes.data(), coords,
                             mask, m.data(), floats, got.data()+1, room);
    if (!result) {
        std::fprintf(stderr, "lookout %s view=%d seed=%08x trap=%d\n",
                     name, view, unsigned(seed), result.trap);
        std::exit(1);
    }
    if (result.value == expected && got == want) return;
    std::fprintf(stderr, "lookout %s view=%d seed=%08x mask=%x count=%d expected=%d\n",
                 name, view, unsigned(seed), unsigned(mask), result.value, expected);
    for (size_t i = 0; i < got.size(); ++i) {
        if (got[i] == want[i]) continue;
        std::fprintf(stderr, "first differing output word %d: %u expected %u\n",
                     int(i)-1, unsigned(got[i]), unsigned(want[i]));
        break;
    }
    std::exit(1);
}

void compare(const char* name, int view, const Scene& s, const Matrix& m, uint32_t mask) {
    Output want;
    want.fill(guard);
    int count = 0;
    for (size_t i = 0; i < s.size; ++i) {
        if (!(mask & s.sections[3*i+2])) continue;
        if (!intersects(s.boxes.data()+6*i, m)) continue;
        want[1+2*count] = s.sections[3*i];
        want[2+2*count] = s.sections[3*i+1];
        ++count;
    }
    verify(name, view, s, m, mask, 3*s.size, 6*s.size, 16, 2*count, count, want);
}

void contacts() {
    Scene s;
    for (int axis = 0; axis < 3; ++axis) {
        Box lower{-.25f,-.25f,.25f, .25f,.25f,.75f};
        lower[axis+3] = axis == 2 ? 0.f : -1.f;
        lower[axis] = lower[axis+3] - .5f;
        s.add(lower);
        Box upper{-.25f,-.25f,.25f, .25f,.25f,.75f};
        upper[axis] = 1;
        upper[axis+3] = 1.5f;
        s.add(upper);
    }
    s.add({-3,-3,-3, 3,3,3});
    s.add({-.5f,-.5f,-.75f, .5f,.5f,-.25f});
    compare("plane contact", -1, s, identity, 1);
    compare("empty mask", -1, s, identity, 0);

    // A single float step past the boundary is within the conservative
    // rounding margin. The next section is clearly outside.
    Scene rounded;
    rounded.add({std::nextafter(1.f, 2.f),0,.25f, 2,1,.5f});
    rounded.add({1.001f,0,.25f, 2,1,.5f});
    Output keepFirst;
    keepFirst.fill(guard);
    keepFirst[1] = 0;
    keepFirst[2] = 3;
    verify("float guard", -1, rounded, identity, 1, 6,12,16,2, 1, keepFirst);

    Scene caster;
    caster.add({2,-.5f,.25f, 3,.5f,.75f}, 3);
    Matrix light = identity;
    light[12] = -2.5f;
    compare("off-camera caster", -1, caster, identity, 1);
    compare("caster in light", -1, caster, light, 2);
}

void malformed() {
    Scene s;
    for (int i = 0; i < 3; ++i) s.add({-.5f,-.5f,.25f, .5f,.5f,.75f});
    Output untouched;
    untouched.fill(guard);
    auto reject = [&](const char* name, size_t words, size_t coords, size_t floats, size_t room) {
        verify(name, -1, s, identity, 1, words, coords, floats, room, -1, untouched);
    };
    reject("one pair short", 9,18,16,4);
    reject("partial section", 8,18,16,6);
    reject("partial box", 9,17,16,6);
    reject("missing box", 9,12,16,6);
    reject("short matrix", 9,18,15,6);
    reject("odd capacity", 9,18,16,7);
    Matrix bad = identity;
    bad[12] = std::numeric_limits<float>::infinity();
    verify("nonfinite matrix", -1, s, bad, 1, 9,18,16,6, -1, untouched);
    const Scene valid = s;
    s.sections[6] = s.sections[3];
    reject("late overlap", 9,18,16,6);
    s = valid;
    s.sections[6] = s.elements;
    reject("past end", 9,18,16,6);
    s = valid;
    s.sections[7] = UINT32_MAX;
    reject("wrapped range", 9,18,16,6);
    s = valid;
    s.boxes[12] = 1;
    s.sections[8] = 2;
    reject("inverted bounds behind mask", 9,18,16,6);
    s = valid;
    s.boxes[17] = std::numeric_limits<float>::quiet_NaN();
    reject("late nonfinite bounds", 9,18,16,6);
}

void views() {
    Scene s;
    uint32_t state = seed;
    auto sample = [&]() {
        state = 1664525u * state + 1013904223u;
        return float(state >> 8) / 16777216.f;
    };
    for (size_t i = 0; i < capacity; ++i) {
        Box b{};
        for (int axis = 0; axis < 3; ++axis) {
            const float center = (sample()-.5f) * (axis == 1 ? 10.f : 26.f);
            const float half = .05f + 1.4f*sample();
            b[axis] = center-half;
            b[axis+3] = center+half;
        }
        s.add(b, 1 + uint32_t(i % 3));
    }

    constexpr int views = 64;
    for (int i = 0; i < views; ++i) {
        const float c = std::cos(.17f*i), t = std::sin(.17f*i);
        const float flip = i%2 ? -1.f : 1.f;
        // Perspective depth runs from 1 to 21. W varies across each box.
        const Matrix camera{
            flip*c, 0, -1.05f*t, -t,
            0, 1.6f, 0, 0,
            flip*t, 0, 1.05f*c, c,
            .3f, -.7f, 7.35f, 8
        };
        const Matrix light{
            -.14f*c, .04f*t, -.05f*t, 0,
            0, .24f*flip, .02f, 0,
            -.14f*t, -.04f*c, .05f*c, 0,
            .4f*t, -.2f, .5f, 1
        };
        compare("camera", i, s, camera, 1);
        compare("light", i, s, light, 2);
    }
    std::printf("lookout seed=%08x boxes=%zu cameras=%d lights=%d\n",
                unsigned(seed), s.size, views, views);
}

} // namespace

int main() {
    contacts();
    malformed();
    views();
    return 0;
}
