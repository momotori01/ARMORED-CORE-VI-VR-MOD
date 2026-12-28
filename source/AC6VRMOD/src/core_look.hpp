#pragma once
#include "stereo.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <windows.h>

namespace ac6::corelook {
// Test option only (AC6VR_TEST_SEAT_LOOK). Nobody wears the headset: the seat
// looks in fixed directions, so the inside and the cut edges of the remaining
// parts can be photographed with the core hidden. Off, nothing here is reached.
//   garage mock  any value: all 12 directions
//   AC TEST      one direction per preview, about 6 a run: 1 and 2 = the two
//                halves, 3 = always straight ahead, 4 = the booster's two
//                halves, straight behind and up at the head in turn. The view
//                is moved from the training seat (2.15 m too low, at the waist)
//                to the seat read from game memory, the one a headset gets.
struct Look { float yaw,pitch; };        // degrees, right and up positive
inline constexpr std::array<Look,12> kLooks{{
    {0,0},{-70,10},{70,10},{0,75},{0,-55},{-115,10},
    {115,10},{-40,45},{40,45},{-60,-40},{60,-40},{180,15}}};
inline constexpr std::array<Look,4> kRear{{{140,-5},{-140,-5},{180,-10},{0,75}}};
inline std::atomic<unsigned> mode{};     // 0 = off
inline std::atomic<unsigned> image{};    // AC TEST: the last preview queued

[[nodiscard]] inline constexpr Look at(unsigned n) noexcept { return kLooks[n%kLooks.size()]; }
// AC6VR_TEST_SEAT_STANDS=1, garage only: the 12 pictures are both arm roots and the
// neck, each from four places of the eyes, to see that their covers stay on them.
struct Place { Look look; Vec eyes; const char* name; }; // eyes: OpenXR, +x right, -z forward
[[nodiscard]] inline constexpr Place stand(unsigned n) noexcept {
    constexpr std::array<Look,3> sockets{{{-70,-5},{70,-5},{0,75}}};
    constexpr std::array<Place,4> places{{{{},{},"seated"},{{},{0,0,-.22f},"22 cm forward"},
        {{},{.16f,0,0},"16 cm right"},{{},{-.16f,0,0},"16 cm left"}}};
    const auto& p=places[n/sockets.size()%places.size()];
    return {sockets[n%sockets.size()],p.eyes,p.name};
}
[[nodiscard]] inline Place garage(unsigned n) noexcept {
    static const bool stands=[]{
        wchar_t v[2]{};
        return GetEnvironmentVariableW(L"AC6VR_TEST_SEAT_STANDS",v,2)==1 && v[0]==L'1';
    }();
    return stands?stand(n):Place{at(n),{},"seated"};
}
// Garage: every direction is held for the same number of frames, and is
// photographed once near the end, when temporal filters have settled.
struct Hold {
    unsigned first{},last{};             // frames [first,last)
    [[nodiscard]] constexpr unsigned length() const noexcept { return unsigned((last-first)/kLooks.size()); }
    [[nodiscard]] constexpr unsigned index(unsigned frame) const noexcept {
        const unsigned n=frame<first?0:(frame-first)/length();
        return n<kLooks.size()?n:unsigned(kLooks.size())-1;
    }
    [[nodiscard]] constexpr bool photograph(unsigned frame) const noexcept {
        return frame>=first && frame<last && (frame-first)/length()<kLooks.size() &&
               (frame-first)%length()==length()-3;
    }
};
// OpenXR head orientation: +y up, -z forward.
[[nodiscard]] inline Rot head(Look l) noexcept {
    constexpr float half=.00872664626f;
    const float sy=std::sin(-l.yaw*half),cy=std::cos(-l.yaw*half);
    const float sp=std::sin(l.pitch*half),cp=std::cos(l.pitch*half);
    return {cy*sp,sy*cp,-sy*sp,cy*cp};
}
[[nodiscard]] inline Camera turned(Camera c,Look l) noexcept {
    const Rot q=head(l);
    const Camera seat=c;
    c.right=seat.fromXR(rotate(q,{1,0,0}));
    c.up=seat.fromXR(rotate(q,{0,1,0}));
    c.forward=seat.fromXR(rotate(q,{0,0,-1}));
    return c;
}
// AC TEST: the direction of the preview that follows preview n.
[[nodiscard]] inline constexpr Look after(unsigned m,unsigned n) noexcept {
    return m==4?kRear[n%kRear.size()]:m==3?Look{}:at(n+(m==2?6u:0u));
}
[[nodiscard]] inline Look current() noexcept {
    return after(mode.load(std::memory_order_relaxed),image.load(std::memory_order_relaxed));
}
// The training trial closes itself when the camera it reads back is not the
// seat it asked for. It is shown that seat for exactly the view written here.
struct Substitute {
    Camera asked{},written{};
    bool on{};
    [[nodiscard]] Camera put(const Camera& seat,const Camera& view) noexcept {
        asked=seat;written=view;on=true;
        return view;
    }
    [[nodiscard]] Camera seen(const Camera& read) const noexcept {
        const auto close=[](Vec a,Vec b,float limit){ const Vec d=minus(a,b); return dot(d,d)<limit*limit; };
        return on && close(read.position,written.position,.001f) && close(read.forward,written.forward,.0002f) &&
               close(read.up,written.up,.0002f) ? asked : read;
    }
};
} // namespace ac6::corelook
