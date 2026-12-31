// Independent negative control for the call boundary. Never link or call it.
// An extra pair of integers hides a missing slot from sizeof alone.
#include <cstdint>
struct Slot { std::uint32_t label; std::int32_t count; };
struct Changed { std::uint64_t batch; Slot slots[2]; std::int32_t bins[6]; };
static_assert(sizeof(Changed) == 48);

extern "C" Changed alpine_parcel_rotate(Changed);
Changed witness(Changed value) { return alpine_parcel_rotate(value); }
