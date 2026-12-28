#pragma once
// Every enemy the game's fire control considers right now, not only the locked one. Read only.
//
// AC6 1.09.0.0, from reading LockTgtMan's update (0x140C33CC0; build/tmp/ws-markers/memory-notes.md,
// chapter 25). Every frame the game goes through all lock points of the map ([0x144E146F8]), keeps those
// that are switched on, belong to an enemy of the player (0x140993150) and are within reach, and strings
// them together from LockTgtMan +0x10:
//   entry +0x00 float4 the lock point's place, +0x60 float metres from the player's AC,
//         +0x98 next entry, +0xA0 the lock point object, +0xB0 flags: 0x80 outside what the FCS can
//         lock now (measured: more than 21 degrees off the sight, or 450 m and more with the AC TEST's
//         parts). Such an enemy is still in the headset's wide view, so the flag is not looked at here;
//         walls are the business of the scene's depth (scene_depth.hpp)
//   lock point object +0x00 float4 place, +0x75 byte, bit 0 switched on, +0x80 handle of its owner
// The HUD's own gauge list holds the locked enemy only (8 recordings, 2026-12-22), so the enemies that
// are not locked come from here.
#include "ac6_targets.hpp"
#include <algorithm>
#include <span>

namespace ac6::targets {
namespace rva {
    constexpr uint32_t CandidateNext  = 0x0C3543B;  // mov rbx,[rbx+0x98]
    constexpr uint32_t CandidateFirst = 0x0C353E7;  // mov rbx,[rsi+0x10]
    constexpr uint32_t CandidatePoint = 0x0C35507;  // mov rdx,[r14+0xA0] ; test byte [rdx+0x75],1
}
namespace off {
    constexpr uint32_t Man_First = 0x10, Entry_Next = 0x98, Point_On = 0x75;
}
constexpr std::array<mem::Signature, 3> kCandidateSignatures{{
    {rva::CandidateNext, 7, {0x48, 0x8B, 0x9B, 0x98, 0x00, 0x00, 0x00}},
    {rva::CandidateFirst, 12, {0x48, 0x8B, 0x5E, 0x10, 0x48, 0x89, 0x5C, 0x24, 0x38, 0x48, 0x85, 0xDB}},
    {rva::CandidatePoint, 11, {0x49, 0x8B, 0x96, 0xA0, 0x00, 0x00, 0x00, 0xF6, 0x42, 0x75, 0x01}},
}};
// Reads code bytes: call it once and keep the answer.
[[nodiscard]] inline bool candidatesSupported(const mem::Memory& m) noexcept {
    if (!targets::supported(m)) return false;  // named in full: ac6::mem has one too
    for (const auto& s : kCandidateSignatures)
        if (!mem::matches(m, s)) return false;
    return true;
}

struct Candidate {
    uintptr_t object{};              // lock point object: identity only, never dereference later
    uint64_t owner{mem::kNoHandle};  // the character
    mem::Vec3 point{};
    float range{};                   // the game's own distance from the player's AC, metres
};
inline constexpr float candidateReach = 600.f;  // metres: beyond it an enemy is a speck under its own gauge
// The nearest enemies, nearest first, one lock point for each. `except`: the owner that is left out (the
// locked one). A list that does not hold together gives none at all. `kept`: the lock points of the last frame. They count as
// a tenth nearer, so that the gauge does not jump between two ends of a big machine that are equally far.
[[nodiscard]] inline size_t candidates(const mem::Memory& m, uint64_t except, std::span<Candidate> out, std::span<const uintptr_t> kept = {}) noexcept {
    const auto rank = [&](const Candidate& c) { return std::find(kept.begin(), kept.end(), c.object) == kept.end() ? c.range : c.range * .9f; };
    constexpr size_t most = 256;  // links to follow: a big machine has a dozen points
    const uintptr_t man = mem::ptr(m, m.base() + rva::LockTgtMan);
    uint64_t at{};
    size_t used = 0;
    if (!man || out.empty() || !mem::get(m, man + off::Man_First, at)) return 0;
    for (size_t i = 0; at; ++i) {
        if (i == most || !mem::plausible(uintptr_t(at))) return 0;
        const uintptr_t entry = uintptr_t(at);
        Candidate one{};
        float p[4]{};
        uint8_t on{};
        if (!mem::get(m, entry + off::Entry_Next, at) || !mem::get(m, entry + off::Entry_Range, one.range)) return 0;
        one.object = mem::ptr(m, entry + off::Entry_Point);
        if (!(one.range > 0 && one.range <= candidateReach)) continue;
        // Not worth a look when there is no room for it.
        if (used == out.size() && !(rank(one) < rank(out[used - 1]))) continue;
        if (!one.object || !mem::get(m, one.object + off::Point_Position, p) || !mem::get(m, one.object + off::Point_On, on) ||
            !mem::get(m, one.object + off::Point_Owner, one.owner)) return 0;
        if (!(on & 1) || !characterHandle(one.owner) || one.owner == except || !plausiblePoint(p)) continue;
        one.point = {p[0], p[1], p[2]};
        const auto end = out.begin() + used;
        if (const auto twin = std::find_if(out.begin(), end, [&](const Candidate& c) { return c.owner == one.owner; }); twin != end) {
            if (!(rank(one) < rank(*twin))) continue;
            std::move(twin + 1, end, twin);
            --used;
        }
        const auto place = std::upper_bound(out.begin(), out.begin() + used, one, [&](const Candidate& a, const Candidate& b) { return rank(a) < rank(b); });
        if (used < out.size()) ++used;
        std::move_backward(place, out.begin() + used - 1, out.begin() + used);
        *place = one;
    }
    return used;
}
}  // namespace ac6::targets
