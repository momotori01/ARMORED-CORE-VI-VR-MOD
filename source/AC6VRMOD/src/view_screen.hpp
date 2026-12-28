#pragma once
// Where the HUD of the game's own view hangs (docs/view_mode.md): a screen that covers exactly the angle the game's own
// picture has. Then everything the game puts beside a thing in the world (the lock, the gauge over an enemy, a waypoint,
// the FCS circle) lies in front of that thing, as on the monitor, with the game's own drawing.
//
// The distance decides how far apart the two eyes see such a sign and its thing: 64 mm * (1/screen - 1/thing). The game's
// camera is 27 m behind the AC (records of four sorties and nine AC TESTs, 12-23), so an enemy is hardly ever nearer than that:
//   screen at 50 m: 0.05 degrees for an enemy at 192 m, 0.07 for the sky, 0.06 the other way for the own AC, 0.17 at 15 m
//   screen at  2 m: 1.8 degrees, two pictures of every sign
#include "stereo.hpp"

namespace ac6::viewscreen {
inline constexpr float kFar = 50.f;                       // metres
inline constexpr float kNarrow = .52f, kWide = 1.23f;     // 30 to 70 degrees: what the game uses while its HUD is up is 39 to 60
struct Place { XrPosef pose{}; float width{}; };
// `shape` = width / height of the HUD's picture. `pair.panel` is two metres ahead of the recentred head.
[[nodiscard]] inline Place place(const Pair& pair, float metres = kFar, float shape = 16.f / 9) noexcept {
    const float fov = pair.gameFov > 0 && pair.gameFov < 3.1f ? std::clamp(pair.gameFov, kNarrow, kWide) : .7853982f;
    Place out{pair.panel, 2 * metres * std::tan(.5f * fov) * shape};
    out.pose.position = plus(pair.panel.position, rotate(pair.panel.orientation, {0, 0, 2 - metres}));
    return out;
}
}  // namespace ac6::viewscreen
