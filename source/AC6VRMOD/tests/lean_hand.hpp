#pragma once
#include "controls.hpp"
#include <cmath>
// The hand of a pilot who wants something of the stick, for tests that say so in metres: `by` from where it took hold, 6 cm for all of it and a
// little over. It leans that way as well, and only that moves the stick (BACKLOG 221). In the axes of the seat, on top of how the hand was turned.
namespace ac6 {
inline Rot leansWith(Vec by,bool twist=false){
    const float n=std::hypot(by.x,by.z);
    if(!(n>1e-6f)) return {0,0,0,1};
    const float part=std::min(1.f,n/.06f),over=n>=.06f?1.04f:1.f;
    const XrVector2f to{twist?0.f:by.x/n*part,by.z/n*part},lean=twist?XrVector2f{0,Handle::twistedBy(to).y}:Handle::leanBy(to);
    const float angle=std::hypot(lean.x,lean.y)*over,k=angle>0?std::sin(angle/2)/(angle/over):0.f;
    return {-lean.y*k,0,-lean.x*k,std::cos(angle/2)};
}
}
