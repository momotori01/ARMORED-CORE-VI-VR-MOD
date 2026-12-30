#pragma once
#include "ac6_mem.hpp"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace ac6::nearplane {
// The mission camera clips everything nearer than 1 m. The seat is 0.77 m from
// the neck, so a look up cut the AC's own head to a few loose pieces
// (live 2026-12-22 21:08, docs/core_hide.md).
//
// AC6 1.09 keeps the distance in the camera at +0x98 the way it keeps the field
// of view at +0x50: a kind byte, then the value at +8 while the kind is 1
// (0x1406F0350). 0x1406BFE50 copies it from the game's camera on every write,
// just before the add-on's hook in the same function, so a value set there
// lasts for that one write and nothing has to be put back.
inline constexpr size_t kField=0x98;
inline constexpr float kSeat=.10f;       // metres
// The same layout, with the value at +8 as well (live, rides/near-1 and near-2).
inline constexpr size_t kAspect=0x74,kFar=0xbc;

#pragma pack(push,1)
struct Field { unsigned char kind; unsigned char pad[7]; float value; };
#pragma pack(pop)
static_assert(sizeof(Field)==12 && offsetof(Field,value)==8);

// The game finds the eight corners of the view as the meeting points of three
// planes and skips a corner whose determinant is below 2^-23 (0x1429A30D0). The
// box around the corners is then garbage, and enemies and lamps inside the view
// are not drawn (two eyes, live 2026-12-23 00:46). At the far corners the
// determinant is near/(far-near)/(aspect*tan^2(vertical/2)): a wide view of a far
// world needs a plane further out. 1.87 rad and 500 km need .19 m.
inline constexpr float kLeast=0x1p-23f,kMargin=1.25f;

// The distance to ask for: `wanted`, or further out where this view needs it.
// 0, which pull() refuses, when switched off or when the view does not read like one.
[[nodiscard]] inline float safe(float wanted,float vertical,float aspect,float farthest,float output=0) noexcept {
    if(!(wanted>0) || !(vertical>.1f && vertical<3.f) || !(aspect>.4f && aspect<5.f) || !(farthest>=100 && farthest<=1e7f)) return 0;
    // The camera field can still say 16:9 when the view is built from a 32:9
    // output. Cover the full width, including frames before narrowing takes effect.
    if(output>aspect && output<5.f) aspect=output;
    const float t=std::tan(vertical*.5f),least=kMargin*kLeast*farthest*aspect*t*t;
    return least>wanted?least:wanted;
}

// The main view's culling lens, sampled read-only from the last picture on
// supported 1.09 builds. It can differ from both the camera and the window.
struct Lens {
    float vertical{},nearest{},farthest{},aspect{};
    [[nodiscard]] float margin() const noexcept {
        if(!(nearest>=.01f && nearest<=10.f && vertical>.1f && vertical<3.f &&
             aspect>.4f && aspect<5.f && farthest>=100 && farthest<=1e7f)) return 0;
        const float t=std::tan(vertical*.5f);
        return nearest/((farthest-nearest)*aspect*t*t*kLeast);
    }
};
static_assert(sizeof(Lens)==16);
[[nodiscard]] inline Lens culling(const mem::Memory& m) noexcept {
    const auto owner=mem::ptr(m,m.base()+0x4E23028);
    const auto view=owner?mem::ptr(m,owner+0x10):0;
    return view?mem::getOr(m,view+0x80+0x140,Lens{}):Lens{};
}

// If the renderer uses a wider view even for a 16:9 window, keep that
// width until the next resize or seat change. Never switch back and forth
// with the measured margin. Require two matching samples of our lens.
struct Width {
    float output{},extra{},candidate{};
    void begin(float window) noexcept {
        if(window!=output) { output=window; extra=candidate=0; }
    }
    [[nodiscard]] float aspect() const noexcept {return extra>output?extra:output;}
    void sample(const Lens& l,float vertical,float distance,float farthest) noexcept {
        if(!(l.margin()>0 && l.aspect>aspect() && std::abs(l.vertical-vertical)<.002f &&
             std::abs(l.nearest-distance)<.001f && l.farthest==farthest)){
            candidate=0;
            return;
        }
        if(std::abs(l.aspect-candidate)<.001f) extra=l.aspect;
        candidate=l.aspect;
    }
};

// What the game had, when it was replaced. Never moves the plane away from the
// eye, and leaves a field alone that does not read like a near distance.
[[nodiscard]] inline std::optional<float> pull(Field& f,float wanted) noexcept {
    if(f.kind!=1 || !std::isfinite(f.value) || !(wanted>=.02f && wanted<=1.f) ||
       !(f.value>wanted && f.value<=10.f)) return {};
    const float game=f.value;
    f.value=wanted;
    return game;
}
} // namespace ac6::nearplane
