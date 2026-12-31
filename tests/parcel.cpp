#include <alpine/blood.hpp>
#include <parcel_rt.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <type_traits>

using Slot = parcel_ParcelSlot;
using Parcel = parcel_Parcel;

// Use declared types. Passing an array as a function argument would
// discard its extent and a pointer-sized field could pass by accident.
static_assert(std::is_same_v<decltype(Parcel::slots), Slot[3]>);
static_assert(std::is_same_v<decltype(Parcel::bins), std::int32_t[4]>);
static_assert(std::is_same_v<decltype(Slot::label), std::uint32_t>);
static_assert(std::is_same_v<decltype(Slot::count), std::int32_t>);
static_assert(std::is_same_v<decltype(Parcel::batch), std::uint64_t>);
static_assert(sizeof(Slot) == 8 && alignof(Slot) == 4);
static_assert(offsetof(Slot,label) == 0 && offsetof(Slot,count) == 4);
static_assert(sizeof(Parcel) == 48 && alignof(Parcel) == 8);
static_assert(offsetof(Parcel,batch) == 0 && offsetof(Parcel,slots) == 8);
static_assert(offsetof(Parcel,bins) == 32);
static_assert(std::is_same_v<decltype(&alpine_parcel_rotate), Parcel(*)(Parcel)>);
static_assert(std::is_same_v<decltype(&alpine_parcel_shift), void(*)(Parcel*)>);

// A host that wraps names can retain raw bindings before applying its policy.
constexpr auto raw_shift = &alpine_parcel_shift;

static bool check(const Parcel& p, const Parcel& original, unsigned steps) {
    if (p.batch != original.batch) return false;
    for (unsigned i = 0; i < 3; ++i) {
        const auto& expected = original.slots[(i + steps) % 3];
        if (p.slots[i].label != expected.label || p.slots[i].count != expected.count)
            return false;
    }
    for (unsigned i = 0; i < 4; ++i)
        if (p.bins[i] != original.bins[(i + 4 - steps % 4) % 4]) return false;
    return true;
}

int main() {
    const Parcel original{UINT64_C(0xfedcba9876543210),
        {{3,-17},{0x80000001U,23},{8,91}}, {INT32_MIN,0,-5,INT32_MAX}};
    auto value = original;
    auto pointer = original;
    const auto bad = alpine::try_blood<parcel_rt_last_trap_code>(raw_shift, nullptr);
    if (bad) {
        std::fputs("expected a null record entry trap\n", stderr);
        return 1;
    }
    for (unsigned n = 1; n <= 12; ++n) {
        const auto next = alpine::try_blood<parcel_rt_last_trap_code>(alpine_parcel_rotate, value);
        const auto shifted = alpine::try_blood<parcel_rt_last_trap_code>(raw_shift, &pointer);
        if (!next || !shifted || !check(next.value, original, n) || !check(pointer, original, n)) {
            std::fprintf(stderr, "parcel rotation %u failed, traps %d and %d\n", n,
                         int(next.trap), int(shifted.trap));
            return 1;
        }
        value = next.value;
    }
    std::printf("{\"rotations\":12,\"size\":%zu,\"align\":%zu,"
                "\"batch_offset\":%zu,\"slots_offset\":%zu,\"slot_stride\":%zu,"
                "\"bins_offset\":%zu,\"bin_stride\":%zu}\n",
                sizeof(Parcel), alignof(Parcel), offsetof(Parcel,batch), offsetof(Parcel,slots),
                sizeof(Parcel::slots[0]), offsetof(Parcel,bins), sizeof(Parcel::bins[0]));
}
