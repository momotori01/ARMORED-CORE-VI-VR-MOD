#pragma once
// The sun's shadow maps reach only as far to the sides as the lenses show.
//
// From the seat the game draws a picture of 16:9 that is tall enough for both
// lenses, and so much wider than they are. A shadow map is a square around its
// part of that view: the sides that nobody sees take away from how fine it is.
// With the simulated Index the maps come out 1.38 times as fine and cover about
// half the ground (docs/shadow_fit.md). Nothing is given up in the distance.
//
// AC6 1.09: 0x1423F81F0(shadow part, camera, index) sets the near and the far end
// of one part of the view in a camera made for that shadow map alone. Every path
// to a shadow map of the sun goes through it. The hook at its entry sets the
// shape of that same camera: +0x50 the vertical angle, +0x5C and +0x60 the size
// of the picture, +0x6C the shape, 0 = from the size (0x1423B4250).
//
// AC6VR_SHADOW_FIT=0 off (default), 1 on, 1a three seconds on, three seconds off.
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ac6::shadowfit {
inline constexpr uintptr_t kSite=0x23f81f0;
inline constexpr unsigned char kBytes[]={0xf3,0x0f,0x10,0x15,0x70,0x93,0xe4,0x01,
    0xf3,0x0f,0x10,0x1d,0xd8,0x44,0x32,0x01,0x45,0x85,0xc0,0x74,0x60};
inline constexpr size_t kVertical=0x50,kWidth=0x5c,kHeight=0x60,kShape=0x6c;
// The right eye stands beside the camera, and the game softens the edges of shadows.
inline constexpr float kMargin=1.03f;

inline int requested() {
    static const int level=[]{
        wchar_t v[4]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_SHADOW_FIT",v,4);
        return (n==1 || (n==2 && v[1]==L'a')) && v[0]==L'1'?int(n):0;
    }();
    return level;
}
// 1a: whether this moment belongs to the seconds without it.
inline bool resting(int level,uint64_t milliseconds) { return level==2 && milliseconds/3000%2; }

struct View { float vertical{},shape{}; };   // vertical 0: leave every camera alone
inline std::atomic<View> wanted{};
inline std::atomic<uint32_t> narrowed{};     // cameras since the start
static_assert(std::atomic<View>::is_always_lock_free);

// How much of the picture's half width the lenses reach, 1 at most. The corners
// of each lens in the picture come from the same table that the headset image is
// taken with (Eye::warp). 1 when they do not read like corners.
template<class Pair> [[nodiscard]] float share(const Pair& p) noexcept {
    float most=0;
    for(const auto& e:p.eye) for(int k=0;k<4;++k){
        const float a=float(k&1),b=float(k>>1);
        const float x=e.warp[0]+a*e.warp[4]+b*e.warp[8],z=e.warp[2]+a*e.warp[6]+b*e.warp[10];
        if(!(z>.02f) || !std::isfinite(x)) return 1;
        most=std::max(most,std::abs(2*x/z-1));
    }
    return most>.2f && most<1?most:1;
}
template<class Pair> [[nodiscard]] View view(const Pair& p,float shape) noexcept {
    const float s=share(p)*kMargin;
    if(!(shape>.4f && shape<5.f) || !(s<1)) return {};
    return {p.verticalFov(),shape*s};
}

// One camera of a shadow map. Only the view from the seat, told by its angle, and
// only ever narrower. The game makes this camera anew for every map.
inline bool narrow(unsigned char* camera,View v) noexcept {
    if(!camera || !(v.vertical>0)) return false;
    float vertical,shape;
    uint32_t w,h;
    std::memcpy(&vertical,camera+kVertical,4);
    if(!(std::abs(vertical-v.vertical)<1e-4f)) return false;
    std::memcpy(&shape,camera+kShape,4);
    if(shape==0){
        std::memcpy(&w,camera+kWidth,4);
        std::memcpy(&h,camera+kHeight,4);
        if(!w || !h || w>32768 || h>32768) return false;
        shape=float(w)/float(h);
    }
    if(!(shape>v.shape+1e-4f && shape<5.f)) return false;
    std::memcpy(camera+kShape,&v.shape,4);
    return true;
}
template<class Registers> void enter(Registers* r,void*) {
    if(narrow(reinterpret_cast<unsigned char*>(r->rdx),wanted.load(std::memory_order_relaxed)))
        narrowed.fetch_add(1,std::memory_order_relaxed);
}
} // namespace ac6::shadowfit
