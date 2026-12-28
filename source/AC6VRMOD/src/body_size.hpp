#pragma once
// How tall the pilot is (docs/seat_home.md). The suit is made for 190 cm; the trunk, the limbs and the hands take one scale from
// here. Seven steps for the settings. The eyes stay where they are: the seat, the pedals and the body fit themselves to them.
#include <algorithm>
#include <array>
#include <atomic>

namespace ac6::bodysize {
inline constexpr std::array<int, 7> kCm{150, 160, 165, 170, 175, 180, 190};
inline constexpr int kFirst = 3;
inline std::atomic<int> step{kFirst};           // BODY_SIZE, brought by body_choice.hpp once a frame
[[nodiscard]] constexpr float of(int which) noexcept {
    return float(kCm[size_t(std::clamp(which, 0, int(kCm.size()) - 1))]) / 190.f;
}
[[nodiscard]] inline float scale() noexcept { return of(step.load(std::memory_order_relaxed)); }
}  // namespace ac6::bodysize
