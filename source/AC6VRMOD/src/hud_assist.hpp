#pragma once
// Where the game has the FCS circle, and the frame of the target assist: four arcs round the circle and a label, which the game draws as
// a part of it and moves with it. Told by the game's thread (hud_sight_hold.hpp), for the board of the headset (hud_glass.hpp).
#include <algorithm>
#include <atomic>
#include <cstdint>

namespace ac6::hudaim {
// The frame is shown; where the circle is, with the frame or without, from its rest at (960, 517.24): pixels of a 1920x1080 screen to the
// right and down.
struct Assist { bool on{}; float x{}, y{}; };
inline std::atomic<uint64_t> assistTold{};
inline void tell(const Assist& a) noexcept {
    const auto part = [](float px) { return uint64_t(uint16_t(int16_t(std::clamp(px, -4000.f, 4000.f) * 8))); };
    assistTold.store(uint64_t(a.on) << 32 | part(a.y) << 16 | part(a.x), std::memory_order_relaxed);
}
[[nodiscard]] inline Assist assist() noexcept {
    const uint64_t v = assistTold.load(std::memory_order_relaxed);
    return {v >> 32 != 0, float(int16_t(uint16_t(v))) / 8, float(int16_t(uint16_t(v >> 16))) / 8};
}
}  // namespace ac6::hudaim
