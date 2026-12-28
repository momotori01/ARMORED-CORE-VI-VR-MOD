#pragma once
// Takes the lock-on sight off the game's flat HUD, part by part, while the
// add-on draws its own at the target. hud_lock_hide.hpp does the range box; this
// adds the red ring, the red arcs, the red look of the cross and the target's
// AP and stagger arcs. Layout and evidence: docs/marker_world.md.
//
// AC6 1.09.0.0. All writes go to display data in the game's heap:
//   ring, arcs  the "current frame" float of the two clips Decoration1 and 2 in
//               the Reticle view. The game moves it by 30*dt a frame, between 1
//               (shown) and the last frame (hidden). At 2^25 that step is lost in
//               rounding, or in a slow frame moves it by a few, so the clip stays on
//               its last frame. Written again when it moved. Given back as the last
//               frame, from where the game fades the clip in by itself.
//   cross       the pointer from the reticle's data to its lock state, led to
//               four padding bytes that hold 2, a state with the free, white look.
//               The cross itself stays: it is the FCS sight.
//   gauge       the pointer of the locked target's gauge entry to "may be shown",
//               led to a padding byte that holds 0. Takes the stagger bar too.
//               The gauge of an enemy that was locked a moment ago can go the same way.
//
// Every part is checked on its own right before each write. One that is not as
// the game builds it is left alone, and the others go on.
#include "hud_marker_lists.hpp"

namespace ac6::lockhud {
namespace rva {
    constexpr uint32_t DisplayVtable = 0x39B1698;  // the HUD's display side, [CSFeMan + 0x28]
    constexpr uint32_t ClipVtable    = 0x38E0058;  // a clip that fades by frames
    constexpr uint32_t GaugeVtable   = 0x3958998;  // an entry of the enemy gauge list
}
namespace off {
    constexpr uint32_t Fe_Display    = 0x28;
    constexpr uint32_t Display_View  = 0x22A68, Display_Owner = 0x22A78, Owner_Data = 0x3578;
    constexpr uint32_t View_Ring     = 0x4118 + 0x1F8, View_Arcs = 0x4118 + 0x278;
    constexpr uint32_t Clip_Frame    = 0x70, Clip_Total = 0x74, Clip_Now = 0x78;  // u32, u32, float
    constexpr uint32_t Data_Reticle  = 0x5F8;
    constexpr uint32_t Reticle_ToLock = 0x28, Reticle_Lock = 0x80, Reticle_Spare = 0x8C;
    constexpr uint32_t Gauge_ToShown = 0x240, Gauge_Shown = 0x380, Gauge_Spare = 0x383;
}
enum class Part : uint8_t { box, ring, arcs, cross, gauge };
constexpr size_t kParts = 5;
constexpr unsigned kEveryPart = (1u << kParts) - 1;
[[nodiscard]] constexpr unsigned bit(Part p) noexcept { return 1u << unsigned(p); }
using States = std::array<State, kParts>;
constexpr float kFar = 33554432.f;  // 2^25
// Any position above this is this header's own: a clip has 600 frames at most. Not "exactly kFar",
// because in a frame longer than 1/30 s the game's step 30*dt is above 1 and survives the rounding
// (34 ms: 2^25 - 2, 100 ms: 2^25 - 4). The game's function does not limit dt (0x140C70A20).
constexpr float kOurs = 16777216.f;  // 2^24

namespace detail {
[[nodiscard]] inline bool holds(const mem::Memory& m, uintptr_t at, uint64_t want) noexcept {
    uint64_t now{};
    return mem::get(m, at, now) && now == want;
}
// A pointer at `at` that the game leads to `shown`, and this header to `spare` holding `value`.
template <class T>
[[nodiscard]] State lead(const mem::Memory& m, uintptr_t at, uintptr_t shown, uintptr_t spare, T value, bool hide) noexcept {
    uint64_t to{};
    if (!mem::get(m, at, to)) return State::absent;
    if (to != shown && to != spare) return State::foreign;
    if (!hide) {
        if (to == shown) return State::shown;
        return lockhud::replace(m, at, to, uint64_t{shown}) ? State::shown : State::failed;
    }
    // The padding first: the pointer must never lead to anything but `value`.
    T now{};
    if (!mem::get(m, spare, now)) return State::failed;
    if (now != value && !lockhud::replace(m, spare, now, value)) return State::failed;
    if (to == spare) return State::hidden;
    return lockhud::replace(m, at, to, uint64_t{spare}) ? State::hidden : State::failed;
}
[[nodiscard]] inline State clip(const mem::Memory& m, uintptr_t at, bool hide) noexcept {
    uint32_t frame{}, total{};
    float now{};
    if (!holds(m, at, m.base() + rva::ClipVtable) || !mem::get(m, at + off::Clip_Frame, frame) ||
        !mem::get(m, at + off::Clip_Total, total) || !mem::get(m, at + off::Clip_Now, now)) return State::absent;
    if (total < 2 || total > 600) return State::absent;
    // While it is hidden the game's frame number follows the position past the end of the clip:
    // 33554432 of 4 (measured 2026-12-22 17:05). So the number says nothing in this state.
    if (now > kOurs && now <= kFar) {
        if (hide) return now == kFar || lockhud::replace(m, at + off::Clip_Now, now, kFar) ? State::hidden : State::failed;
        return lockhud::replace(m, at + off::Clip_Now, now, float(total)) ? State::shown : State::failed;
    }
    if (!(now >= 1.f && now <= float(total)) || frame < 1) return State::foreign;
    if (!hide) return State::shown;
    return lockhud::replace(m, at + off::Clip_Now, now, kFar) ? State::hidden : State::failed;
}
}

// The Reticle view of the HUD whose data is `data`, or 0. It is rebuilt with every mission: never keep it.
[[nodiscard]] inline uintptr_t view(const mem::Memory& m, uintptr_t data) noexcept {
    const uintptr_t fe = mem::ptr(m, m.base() + rva::CSFeMan);
    const uintptr_t display = fe ? mem::ptr(m, fe + off::Fe_Display) : 0;
    if (!display || !data || !detail::holds(m, display, m.base() + rva::DisplayVtable)) return 0;
    const uintptr_t owner = mem::ptr(m, display + off::Display_Owner);
    if (!owner || !detail::holds(m, owner + off::Owner_Data, data)) return 0;
    return mem::ptr(m, display + off::Display_View);
}

// Hides the parts of `hide` and shows the others. Call it on the game's own
// thread, every frame: the lists and clips change with the target and the mission.
// `drawn`: gauge entries of other enemies that are drawn elsewhere and leave the flat HUD too.
[[nodiscard]] inline States hideParts(const mem::Memory& m, unsigned hide, std::span<const uintptr_t> drawn = {}) noexcept {
    States out{};
    const uintptr_t data = hudlist::data(m);
    // The range box is also the proof that this is the 1.09 HUD data.
    if (!data || lockhud::sight(m) != data + off::Data_Sight) return out;
    const auto wants = [&](Part p) { return (hide & bit(p)) != 0; };
    const auto at = [&](Part p) -> State& { return out[size_t(p)]; };
    at(Part::box) = lockhud::set(m, wants(Part::box));

    if (const uintptr_t v = lockhud::view(m, data)) {
        at(Part::ring) = detail::clip(m, v + off::View_Ring, wants(Part::ring));
        at(Part::arcs) = detail::clip(m, v + off::View_Arcs, wants(Part::arcs));
    }
    const uintptr_t r = data + off::Data_Reticle;
    if (detail::holds(m, r, r + 0x58) && detail::holds(m, r + 0x40, r + 0x87))  // pointers the constructor stores
        at(Part::cross) = detail::lead(m, r + off::Reticle_ToLock, r + off::Reticle_Lock, r + off::Reticle_Spare, uint32_t{2}, wants(Part::cross));

    // Gauges: the locked target's own is hidden and those of `drawn`, every other one is given back.
    const uintptr_t manager = mem::ptr(m, m.base() + targets::rva::LockTgtMan);
    const uintptr_t entry = manager ? mem::ptr(m, manager + targets::off::Man_Target) : 0;
    const uintptr_t point = entry ? mem::ptr(m, entry + targets::off::Entry_Point) : 0;
    std::array<hudlist::Marker, hudlist::kMost> all{};
    const size_t n = hudlist::read(m, hudlist::Kind::gauge, all);
    for (size_t i = 0; i < n; ++i) {
        const uintptr_t g = all[i].entry;
        if (!detail::holds(m, g, m.base() + rva::GaugeVtable) || !detail::holds(m, g + off::Gauge_ToShown + 8, g + off::Gauge_Shown + 1)) continue;
        const bool mine = point && all[i].key == point;
        const bool away = mine ? wants(Part::gauge) : std::find(drawn.begin(), drawn.end(), g) != drawn.end();
        const State now = detail::lead(m, g + off::Gauge_ToShown, g + off::Gauge_Shown, g + off::Gauge_Spare, uint8_t{0}, away);
        if (mine) at(Part::gauge) = now;
    }
    return out;
}

// Gate for all parts: hidden only while the add-on really draws its own.
class SightGate {
    Gate gate;
    int checked{-1};
    bool away{};
    unsigned parts{};
    States last{};
public:
    explicit SightGate(unsigned p = 0) noexcept : parts(p) {}
    void choose(unsigned p) noexcept { parts = p & kEveryPart; }
    void drawing(int64_t now) noexcept { gate.drawing(now); }
    void stopped() noexcept { gate.stopped(); }
    const States& tick(const mem::Memory& m, int64_t now, std::span<const uintptr_t> drawn = {}) noexcept {
        if (checked < 0) checked = lockhud::supported(m) && hudlist::supported(m) ? 1 : 0;
        away = checked == 1 && gate.wants(now);
        return last = checked == 1 ? lockhud::hideParts(m, away ? parts : 0u, away ? drawn : std::span<const uintptr_t>{}) : States{};
    }
    [[nodiscard]] bool hiding() const noexcept { return away; }  // as of the last tick()
    [[nodiscard]] const States& current() const noexcept { return last; }
    [[nodiscard]] bool usable() const noexcept { return checked == 1; }
};
}  // namespace ac6::lockhud
