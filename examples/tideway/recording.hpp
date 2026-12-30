#pragma once
#include "game.hpp"

namespace tideway {
// A fixed controller tape. No feedback from gate locations or collision.
inline Command recorded(std::uint64_t t) {
    int side=0;
    if ((t>=56 && t<84) || (t>=273 && t<301)) side=1;
    if (t>=166 && t<204) side=-1;
    return {side,1,0,t==99 || t==203 || t==315};
}
}
