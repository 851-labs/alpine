// Independent negative control for the call boundary. Never link or call it.
// An extra pair of integers hides a missing slot from sizeof alone.
#include <cstdint>
struct Slot { std::uint32_t label; std::int32_t count; };
struct Changed { std::uint64_t batch; Slot slots[2]; std::int32_t bins[6]; };
static_assert(sizeof(Changed) == 48);

#ifndef CHECK_POINTEE
extern "C" Changed alpine_parcel_rotate(Changed);
Changed witness(Changed value) { return alpine_parcel_rotate(value); }

// A generic pointer carries no record type in lowered LLVM signatures.
extern "C" void alpine_parcel_shift(Changed*);
void pointer_witness(Changed* value) { alpine_parcel_shift(value); }

#else
#include <parcel_rt.h>
#include <cstddef>
#include <type_traits>
static_assert(std::extent_v<decltype(Changed::slots)> ==
              std::extent_v<decltype(parcel_Parcel::slots)>, "wrong slot extent");
static_assert(offsetof(Changed, bins) == offsetof(parcel_Parcel, bins), "wrong bins offset");
#endif
