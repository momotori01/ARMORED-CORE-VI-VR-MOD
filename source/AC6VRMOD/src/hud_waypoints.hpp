#pragma once
// The game's waypoints ("GenericMarker" of the HUD: where to go, what to destroy, the warning at an
// enemy that is about to strike hard): where each one is in the world, and a way to take it off the
// flat HUD while the add-on draws it there. Layout and evidence: docs/marker_world.md.
//
// AC6 1.09.0.0. An entry of the list at HUD data +0xC90 (hud_marker_lists.hpp):
//   +0x18  reference, 16 bytes: handle, byte kind at +8 (0 character, 1 map object, 2 another), int +0xC
//          the point on it, -1 = none
//   +0x28  int icon, the frame of the HUD's own drawing (kStrikeIcon and the rest below). 0, and any other number: the game draws nothing
//   +0x70  float4 place in the world; not a number when the reference says where
//   +0x80  byte: show the range. +0x81 byte: keep it on the screen's edge with an arrow. +0x82 byte: no range after all
//   +0x88  pointer to +0x130, +0x90 to +0x13C, +0x98 to +0x140: what the display reads
//   +0xA0  byte, +0xA4..+0xAF padding: the constructor leaves it as the heap had it (recorded, 3 kinds of leftovers)
//   +0x130 float x, y on the screen, +0x138 the arrow's angle, 2 pi = no arrow
//
// Off the flat HUD: the pointer at +0x88 leads to that padding, which holds "no place" and "no arrow".
// The display then puts the marker at (999999, 999999), as it does by itself for one without a place
// (0x140FBF8B0). Given back by leading the pointer to +0x130 again. Nothing else in the entry changes.
//
// An arrow at the lower edge (BACKLOG 180): the game has it at y = 930 of 1080, 16 degrees below the aim. That is behind the instruments,
// and the pilot saw nothing of it but what their gauges copy of that part of the picture, a piece of "1895M" over the EN. In 42o and 42p a
// sixth of the arrows were there. The same padding then holds a place that is higher, under the circle, and the game's own angle.
//
// The place on a character or an object is asked of the game's own function (0x140C9FAB0), which only
// reads: game thread only, like targets::character().
#include "hud_aim.hpp"
#include "hud_sight_hide.hpp"
#include <bit>

namespace ac6::waypoints {
namespace rva {
    constexpr uint32_t EntryVtable = 0x3955520;
    constexpr uint32_t PlaceOf     = 0x0C9FAB0;  // float4*(const reference*, float4* out)
    constexpr uint32_t Construct   = 0x0E5B803;  // lea rdi,[rsi+0x130] ; mov [rsi+0x88],rdi ; ...
    constexpr uint32_t ReadScreen  = 0x0FCF0F4;  // the display: mov rdx,[rdx+0x88] ; lea rcx,[r11-0x20] ; call
    constexpr uint32_t Nowhere     = 0x39AA950;  // where the display puts a marker without a place: float 999999, 999999
}
namespace off {
    constexpr uint32_t Reference = 0x18, Kind = 0x20, Icon = 0x28, Place = 0x70;
    constexpr uint32_t WantsRange = 0x80, OnEdge = 0x81, NoRange = 0x82;
    constexpr uint32_t ToScreen = 0x88, ToScale = 0x90, ToRange = 0x98;
    constexpr uint32_t Spare = 0xA4, Screen = 0x130, Arrow = 0x138, Scale = 0x13C, Range = 0x140;
    static_assert(Arrow == Screen + 8 && Scale == Screen + 12);  // read as one
}
constexpr std::array<mem::Signature, 3> kSignatures{{
    {rva::PlaceOf, 16, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xDA, 0xE8, 0xA2, 0x0F, 0x00, 0x00, 0x48, 0x8B}},
    {rva::Construct, 16, {0x48, 0x8D, 0xBE, 0x30, 0x01, 0x00, 0x00, 0x48, 0x89, 0xBE, 0x88, 0x00, 0x00, 0x00, 0x48, 0x8D}},
    {rva::ReadScreen, 12, {0x48, 0x8B, 0x92, 0x88, 0x00, 0x00, 0x00, 0x49, 0x8D, 0x4B, 0xE0, 0xE8}},
}};
// Reads code bytes: call it once and keep the answer.
[[nodiscard]] inline bool supported(const mem::Memory& m) noexcept {
    if (!hudlist::supported(m)) return false;
    for (const auto& s : kSignatures)
        if (!mem::matches(m, s)) return false;
    float nowhere[2]{};
    return mem::get(m, m.base() + rva::Nowhere, nowhere) && nowhere[0] == 999999.f && nowhere[1] == 999999.f;
}

// The place a reference names, by the game's own function. False when it names nothing that is there.
using Placer = bool (*)(const mem::Memory&, uintptr_t reference, float (&out)[4]) noexcept;
#ifndef AC6_MEM_NO_WINDOWS
namespace detail {
inline bool guardedPlace(uintptr_t function, uintptr_t reference, float* out) noexcept {
    __try {
        return reinterpret_cast<const float* (*)(uintptr_t, float*)>(function)(reference, out) == out;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
}
[[nodiscard]] inline bool placeOf(const mem::Memory& m, uintptr_t reference, float (&out)[4]) noexcept {
    // Only the real process can be called into.
    if (&m != &mem::process() || !mem::matches(m, kSignatures[0])) return false;
    alignas(16) float to[4]{};
    if (!detail::guardedPlace(m.base() + rva::PlaceOf, reference, to)) return false;
    std::copy(std::begin(to), std::end(to), out);
    return true;
}
#endif

// What the game draws for each: a red box TGT (on enemies), the red warning before a heavy attack, a cyan diamond (a place), a
// yellow triangle with "!", a cyan box ALLY, a cyan box OBJ. Seen in recorded missions: 1, 50 and 101. The maps also name 102 and 104.
constexpr int kTargetIcon = 1, kStrikeIcon = 50, kPlaceIcon = 101, kCautionIcon = 102, kAllyIcon = 103, kObjectIcon = 104;
// Whether the game has a picture for the number. One without is left to the game: read() leaves it out, so it is neither drawn nor hidden.
[[nodiscard]] constexpr bool pictured(int icon) noexcept {
    return icon == kTargetIcon || icon == kStrikeIcon || (icon >= kPlaceIcon && icon <= kObjectIcon);
}
struct Waypoint {
    uintptr_t entry{};     // identity only, never dereference later
    mem::Vec3 point{};
    int icon{};
    uint8_t kind{255};     // of the reference; 255 = a place of its own
    bool range{};          // the game shows how far it is
    bool arrow{};          // the game has it on the edge of the screen now, with an arrow
    float x{}, y{}, angle{}, size{1};  // there: its middle, of 1920 by 1080, the arrow's angle and how large it is
    [[nodiscard]] bool strike() const noexcept { return icon == kStrikeIcon; }
};
constexpr size_t kMost = 8;  // more than a mission shows at once; the nearest ones when it does

// The arrows run on an ellipse about the middle of the screen, 847 by 392 (recorded in two missions, to 1 in 1000).
constexpr float kMiddleX = 960, kMiddleY = 540, kTall = 392;
// The circle's part of the picture (hudglass::circle), which goes with the aim: where it ends below, and how far from the middle to the sides.
constexpr float kArrowEnd = 770, kPartSide = 380;
// Of the drawing at its full size: from its middle to the arrow's point (GenericMarker's TargetArrow: 77.4), and half its width with the range.
constexpr float kPoint = 78, kHalf = 48;
// Whether the game has it in the lower half of the screen, with an arrow.
[[nodiscard]] inline bool low(const Waypoint& w) noexcept {
    return w.arrow && std::isfinite(w.angle) && std::abs(w.x - kMiddleX) < 1200 && w.y > kMiddleY && w.y < 1200 && w.size > .2f && w.size < 2;
}
// Where such a one goes: the lower half of the ellipse is pressed flat until the point of an arrow straight down is at `end`. To the sides it
// is in the circle's part or beside it, never cut by its edge. `was`: its x so far, so that it does not go to and fro there; any value.
[[nodiscard]] inline std::array<float, 2> raised(const Waypoint& w, float end, float was) noexcept {
    const float flat = std::clamp((end - kPoint * w.size - kMiddleY) / kTall, 0.f, 1.f), half = kHalf * w.size, out = std::abs(w.x - kMiddleX);
    const float side = out < kPartSide + (std::abs(was - kMiddleX) < kPartSide ? 10 : -10) ? std::min(out, kPartSide - half) : std::max(out, kPartSide + half);
    return {kMiddleX + std::copysign(side, w.x - kMiddleX), kMiddleY + (w.y - kMiddleY) * flat};
}
// `end` for a pilot whose seat stands at `home` (Pair::home), with the circle at `s`: the end of the circle's part, but half a degree over
// the instruments.
[[nodiscard]] inline float arrowEnd(const hudaim::Spot& s, Vec home) noexcept {
    const float free = s.at.up - hudaim::horizon(home, s.at.side) - .5f * hudaim::kDegree;
    return std::min(kArrowEnd, kMiddleY + 1080 / .7875f * std::tan(std::clamp(free, -.5f, .5f)));  // .7875: the height of the board of hud_glass.hpp, at 1
}

namespace detail {
[[nodiscard]] inline bool entry(const mem::Memory& m, uintptr_t at) noexcept {
    return lockhud::detail::holds(m, at, m.base() + rva::EntryVtable) && lockhud::detail::holds(m, at + off::ToScale, at + off::Scale) &&
           lockhud::detail::holds(m, at + off::ToRange, at + off::Range);
}
struct Shown {                                                           // x, y and the angle
    std::array<uint32_t, 3> bits{0x7FC00000u, 0x7FC00000u, 0x40C90FDBu};  // no place: not a number twice, then 2 pi
    bool operator==(const Shown&) const = default;
};
static_assert(off::Spare + sizeof(Shown) == 0xB0);
}

// The waypoints the HUD holds now and where they are. All or nothing, as hudlist::read(). One without a
// place (its enemy is gone, or `placer` is missing) is left out. `from`: the player, for the nearest ones.
[[nodiscard]] inline size_t read(const mem::Memory& m, Placer placer, const std::optional<mem::Vec3>& from, std::span<Waypoint, kMost> out) noexcept {
    const auto gap = [&](const Waypoint& w) {
        const mem::Vec3 o = from.value_or(mem::Vec3{});
        const float x = w.point.x - o.x, y = w.point.y - o.y, z = w.point.z - o.z;
        return x * x + y * y + z * z;
    };
    size_t used = 0;
    const bool whole = hudlist::walk(m, hudlist::Kind::waypoint, [&](uint64_t, uintptr_t at) {
        if (!detail::entry(m, at)) return true;  // not as this build makes them: leave it to the game
        Waypoint one{at};
        float p[4]{}, screen[4]{};
        uint8_t flags[3]{};
        if (!mem::get(m, at + off::Place, p) || !mem::get(m, at + off::Icon, one.icon) || !mem::get(m, at + off::WantsRange, flags) ||
            !mem::get(m, at + off::Screen, screen)) return false;
        if (!pictured(one.icon)) return true;
        if (!targets::plausiblePoint(p)) {
            if (!mem::get(m, at + off::Kind, one.kind) || !placer || !placer(m, at + off::Reference, p) || !targets::plausiblePoint(p)) return true;
        }
        if (p[0] == 0 && p[1] == 0 && p[2] == 0) return true;
        one.point = {p[0], p[1], p[2]};
        one.range = flags[0] != 0 && flags[2] == 0;
        one.x = screen[0]; one.y = screen[1]; one.angle = screen[2]; one.size = screen[3];
        one.arrow = std::isfinite(one.angle) && std::abs(one.angle - 6.2831853f) > .001f;
        if (used < out.size()) { out[used++] = one; return true; }
        auto farthest = std::max_element(out.begin(), out.end(), [&](const Waypoint& a, const Waypoint& b) { return gap(a) < gap(b); });
        if (gap(one) < gap(*farthest)) *farthest = one;
        return true;
    });
    return whole ? used : 0;
}

// Takes the entries of `drawn` out of the flat HUD, has those of `up` (all of them low()) at a higher place, with the arrow's point at `end`,
// and gives every other one back. Game thread, every frame. Returns how many are not as the game has them now; `before`, what it said last,
// when the list cannot be walked this time.
[[nodiscard]] inline size_t hide(const mem::Memory& m, std::span<const uintptr_t> drawn, size_t before, std::span<const Waypoint> up = {}, float end = kArrowEnd) noexcept {
    size_t gone = 0;
    const bool whole = hudlist::walk(m, hudlist::Kind::waypoint, [&](uint64_t, uintptr_t at) {
        if (!detail::entry(m, at)) return true;
        bool away = std::find(drawn.begin(), drawn.end(), at) != drawn.end();
        detail::Shown to{};
        if (const auto w = std::find_if(up.begin(), up.end(), [&](const Waypoint& u) { return u.entry == at; }); !away && w != up.end()) {
            float was{};
            if (!mem::get(m, at + off::Spare, was)) was = 0;
            const auto p = raised(*w, end, was);
            to.bits = {std::bit_cast<uint32_t>(p[0]), std::bit_cast<uint32_t>(p[1]), std::bit_cast<uint32_t>(w->angle)};
            away = true;
        }
        if (lockhud::detail::lead(m, at + off::ToScreen, at + off::Screen, at + off::Spare, to, away) == lockhud::State::hidden) ++gone;
        return true;
    });
    return whole ? gone : hudlist::data(m) ? std::max(gone, before) : 0;  // no HUD data: they went with it
}
}  // namespace ac6::waypoints
