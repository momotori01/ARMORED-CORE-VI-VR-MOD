#pragma once
// Moves and turns a character of this world: another pilot's AC, an enemy that another PC has somewhere else.
//
// Where a character is stands twice in its physics part. +0x60 is the present place: every step of the physics puts its
// result there (0x1408D6B70). +0x70 is the place before, written over with +0x60 at the start of every step. Where the
// result comes from are the bodies of the physics, so a plain write to either is gone at once (fit-foes-1 and -2,
// 2026-12-23). The two marks at +0x80 make the game hand +0x60 to those bodies (0x140705B20 -> 0x1408C61C0). This is what
// the game's own "put it here" writes (0x1408CA490), by plain values. That one also has the ground looked for anew
// (+0x27F, 0x1408D3180), and an enemy that is put anew in every update stops walking (fit-foes-2): only for a jump.
//
// On the game's thread, best in the update of a controller: that comes before the step. docs/coop_game_link.md chapter 4.
#include "ac6_mem.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

namespace ac6::coopplace {
namespace off {
    constexpr uint32_t Now = 0x60, Marks = 0x80, Jumped = 0x27F, Fresh = 0x284;  // in the physics part. Marks: two bytes
}
constexpr float kMap = 1e6f;                                   // m from the origin: further is not a place on any map (Place::sane)
constexpr float kTurnSpeed = 540, kNoTurn = 1;                 // degrees per second: ours; a row under this cannot turn

// Fraction of position error for an AC which is still being flown
// locally. Retain the gentle correction close up. During a boost,
// shorten the time constant before a speed difference can build up.
[[nodiscard]] inline float flightCorrection(float distance, float ms) noexcept {
    if (!(distance > 0 && ms > 0)) return 0;
    const float urgent = std::clamp((distance - 2.f) / 5.f, 0.f, 1.f);
    const float rate = (1.f - urgent) / 300.f + urgent / 42.f;
    return std::min(1.f - std::exp(-ms * rate), std::min(5.f, .21f * ms) / distance);
}

// A walker still has its own AI and ground contact. Spread the former
// three-metre step over its 300 ms interval, without replanting its feet.
[[nodiscard]] inline float groundCorrection(float distance, float ms) noexcept {
    if (!(distance > 0 && ms > 0)) return 0;
    const float speed = .010f + .055f * std::clamp((distance - 5.f) / 15.f, 0.f, 1.f);
    return std::min(1.f - std::exp(-ms / 120.f), speed * std::min(ms, 33.f) / distance);
}

[[nodiscard]] inline std::optional<mem::Vec3> now(const mem::Memory& m, uintptr_t chr) noexcept {
    mem::Vec3 p{};
    const auto body = mem::module(m, chr, mem::off::Mod_Physics);
    if (!body || !mem::get(m, body + off::Now, p) || !std::isfinite(p.x + p.y + p.z)) return {};
    return p;
}
// Has the game taken the last write?
[[nodiscard]] inline bool taken(const mem::Memory& m, uintptr_t chr) noexcept {
    uint16_t marks{};
    const auto body = mem::module(m, chr, mem::off::Mod_Physics);
    return body && mem::get(m, body + off::Marks, marks) && !marks;
}
// From where it is now, so that it does not matter how old the place is that `by` was worked out from. `jump`: further
// than it could go by itself; without it the ground under it stays the one it stands on. However far: a film in the middle of a
// mission may take everybody to another part of the map (8.9 km in 2010; with a limit of 5 km the friends stayed behind for good,
// BACKLOG 200).
[[nodiscard]] inline bool shift(const mem::Memory& m, uintptr_t chr, const mem::Vec3& by, bool jump) noexcept {
    const auto is = now(m, chr);
    if (!is) return false;
    const auto body = mem::module(m, chr, mem::off::Mod_Physics);
    const mem::Vec3 to{is->x + by.x, is->y + by.y, is->z + by.z};
    for (const float v : {to.x, to.y, to.z}) if (!std::isfinite(v) || std::fabs(v) > kMap) return false;
    if (!mem::put(m, body + off::Now, to) || !mem::put(m, body + mem::off::Phys_Position, to)) return false;
    if (jump && (!mem::put<uint8_t>(m, body + off::Jumped, 1) || !mem::put<uint8_t>(m, body + off::Fresh, 1))) return false;
    return mem::put<uint16_t>(m, body + off::Marks, 0x0101);   // last: it says that the rest is there
}
[[nodiscard]] inline bool putAt(const mem::Memory& m, uintptr_t chr, const mem::Vec3& to) noexcept {
    const auto is = now(m, chr);
    return is && shift(m, chr, {to.x - is->x, to.y - is->y, to.z - is->z}, true);
}

// Radians, the way the game counts: forward is (-sin, 0, -cos).
[[nodiscard]] inline std::optional<float> heading(const mem::Memory& m, uintptr_t chr) noexcept {
    std::array<float, 4> q{};
    const auto body = mem::module(m, chr, mem::off::Mod_Physics);
    if (!body || !mem::get(m, body + mem::off::Phys_Orientation, q) || !std::isfinite(q[1] + q[3])) return {};
    return 2 * std::atan2(q[1], q[3]);
}
// The game's own request to face somewhere, used and cleared by the turn module later in the same update (the way of
// ac6_strafe.hpp, seen to work on the own AC). For every update in which the heading is somebody else's: left out for one,
// the AC begins to turn to where it walks. False also when a request of the game is waiting: that one goes first.
[[nodiscard]] inline bool face(const mem::Memory& m, uintptr_t chr, float yaw) noexcept {
    uintptr_t type{};
    uint8_t asked{}, once{};
    float speed{};
    const auto turn = mem::module(m, chr, mem::off::Mod_Turn);
    const auto is = heading(m, chr);
    if (!turn || !is || !std::isfinite(yaw) || !mem::get(m, turn, type) || type != m.base() + mem::rva::TurnVtable ||
        !mem::get(m, turn + mem::off::Turn_RequestOn, asked) || asked || !mem::get(m, turn + mem::off::Turn_OneShotOn, once) ||
        !mem::get(m, turn + mem::off::Turn_BaseSpeed, speed)) return false;
    const float to = std::remainder(yaw, 6.2831853f);
    const std::array<float, 3> angles{0, std::fabs(to) < 1e-6f ? 1e-6f : to, 0};  // (0, 0, 0) is "no request"
    if (!mem::put(m, turn + mem::off::Turn_Request, angles) || !mem::put<uint8_t>(m, turn + mem::off::Turn_RequestOn, 1)) return false;
    // Standing in a mission it cannot turn at all, boosting and in the air it is slow to begin.
    if (!once && (speed < kNoTurn || std::fabs(std::remainder(to - *is, 6.2831853f)) > .02f))
        return mem::put(m, turn + mem::off::Turn_OneShotSpeed, std::max(speed, kTurnSpeed)) &&
               mem::put(m, turn + mem::off::Turn_OneShotAccel, 0.f) && mem::put<uint8_t>(m, turn + mem::off::Turn_OneShotOn, 1);
    return true;
}
}  // namespace ac6::coopplace
