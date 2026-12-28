#pragma once
// Where the head can be inside the cabin (docs/seat_home.md). It moves freely until the eyes come near a face that one could
// run into: the display of the core that is ridden, the console, the walls and the seat's own headrest. No ellipsoid, no
// height or depth of its own. Metres of the cabin: x right, y up, z ahead.
#include "monitor_seams.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace ac6::headroom {
struct At { float x,y,z; };
// The middle of the free space. Everything below is seen from here, and a head that is outside is brought back towards it.
inline constexpr At middle{0,1.05f,-.18f};
inline constexpr float glass=.12f;      // from the middle of the eyes to the display. The covers of the neck and the arms count on it
inline constexpr float headrest=.25f;   // the eyes come this much behind their home, 10 cm before the headrest
inline constexpr float furthest=1.5f;
// How far the eyes go before a ball of 10 cm round them meets a fixed face of the cabin (without the seat, the sticks and the pilot; that is
// behind the display in most ways up). 6 mm a step. Rows: from straight down to straight up. Columns: from ahead to behind.
// Both are 7.5 degrees apart, both sides are alike. From a face to the next one it changes by no more than 1.2 of itself per radian.
inline constexpr int across=25;
inline constexpr float unit=.006f,apart=.1308996939f;
inline constexpr std::array<std::uint8_t,across*across> cabin{
        141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,141,
        138,135,133,131,129,127,125,123,121,120,120,120,120,120,121,122,123,125,127,129,132,135,137,140,143,
        135,129,124,119,115,112,109,109,107,104,103,103,103,103,105,107,111,115,120,125,130,135,141,146,151,
        138,130,123,116,109,103,97,93,92,92,94,96,97,98,100,102,105,108,110,115,122,129,133,140,146,
        132,132,122,113,105,97,93,90,90,90,91,96,97,98,100,102,105,108,110,114,116,116,118,128,138,
        127,127,117,107,100,97,93,90,90,90,91,95,94,94,95,104,110,110,111,113,108,108,109,120,132,
        126,126,115,103,92,82,81,81,86,93,95,87,85,85,87,96,100,107,119,108,103,102,103,113,126,
        122,122,113,100,88,79,78,78,81,92,96,86,84,84,86,94,94,98,107,106,100,99,99,106,121,
        110,110,112,101,88,79,78,78,81,93,98,86,84,84,87,92,93,96,100,102,100,97,97,103,106,
        106,106,107,109,95,82,80,80,84,97,103,94,91,91,91,91,92,95,99,102,100,94,94,94,94,
        106,106,107,111,102,96,94,94,99,105,117,110,102,94,92,92,92,94,98,104,93,88,88,89,90,
        112,112,115,127,116,112,110,110,114,120,130,128,117,110,98,93,93,94,97,103,93,88,88,88,88,
        131,131,135,144,135,132,129,129,132,138,148,146,134,123,115,102,96,96,97,102,94,90,89,88,88,
        153,153,158,164,157,154,151,151,154,161,170,166,153,140,128,120,103,99,99,102,100,95,92,91,91,
        179,179,184,190,183,180,177,177,180,187,196,190,173,159,145,128,121,104,103,103,110,103,101,100,100,
        210,210,214,220,214,210,207,207,210,217,228,215,198,179,160,145,129,118,109,109,111,109,106,105,105,
        246,246,249,250,250,245,242,242,245,250,250,244,220,197,178,159,146,134,119,116,116,116,115,114,114,
        250,250,250,250,250,250,250,250,250,250,250,250,241,216,195,179,162,146,140,126,119,116,115,114,114,
        250,250,250,250,250,250,250,250,250,250,250,250,250,237,214,194,178,167,153,145,139,131,123,121,120,
        250,250,250,250,250,250,250,250,250,250,250,250,250,250,231,214,199,185,174,166,158,149,144,141,141,
        250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,234,220,208,198,188,178,171,168,165,165,
        250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,243,230,219,210,203,199,195,194,193,
        250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,245,239,234,230,227,227,226,
        250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,
        250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250,250};
// The row of the display that is drawn (MonitorSeams::rows). The cockpit says it, the camera asks for it.
inline std::atomic<unsigned> display{};

// `d`: length 1.
[[nodiscard]] inline float walls(At d) noexcept {
    const float up=std::asin(std::clamp(d.y,-1.f,1.f)),round=std::atan2(std::abs(d.x),d.z);
    const float r=std::clamp((up+1.5707963f)/apart,0.f,across-1.001f),c=std::clamp(round/apart,0.f,across-1.001f);
    const int i=int(r),j=int(c);
    const auto at=[&](int y,int x){return unit*float(cabin[std::size_t(y*across+x)]);};
    const float v=r-float(i),h=c-float(j);
    return (1-v)*((1-h)*at(i,j)+h*at(i,j+1))+v*((1-h)*at(i+1,j)+h*at(i+1,j+1));
}
// The whole ball of `glass` round the eyes is on this side of the display.
[[nodiscard]] inline bool clear(unsigned row,At p) noexcept {
    const auto& r=MonitorSeams::rows[row<MonitorSeams::count?row:0];
    constexpr float k=.57735027f*glass;
    for(const At o:{At{glass,0,0},At{-glass,0,0},At{0,glass,0},At{0,-glass,0},At{0,0,glass},At{0,0,-glass},
                    At{k,k,k},At{-k,k,k},At{k,-k,k},At{-k,-k,k},At{k,k,-k},At{-k,k,-k},At{k,-k,-k},At{-k,-k,-k}})
        if(!(MonitorSeams::fill(r,{p.x+o.x,p.y+o.y,p.z+o.z})<1)) return false;
    return true;
}
// Where the middle of the eyes is drawn when it is at `p`, with the home of the seat at `home` ahead of the stock place.
[[nodiscard]] inline At keep(At p,float home,unsigned row) noexcept {
    p.z=std::max(p.z,-.28f+home-headrest);
    const At v{p.x-middle.x,p.y-middle.y,p.z-middle.z};
    const float far_=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);
    if(far_<.05f) return p;
    const At d{v.x/far_,v.y/far_,v.z/far_};
    const auto on=[&](float t){return At{middle.x+d.x*t,middle.y+d.y*t,middle.z+d.z*t};};
    float most=std::min({far_,walls(d),furthest});
    if(!clear(row,on(most))){
        float low=0,high=most;
        for(int k=0;k<20;++k){
            const float mid=.5f*(low+high);
            (clear(row,on(mid))?low:high)=mid;
        }
        most=low;
    }
    return most<far_?on(most):p;
}
} // namespace ac6::headroom
