#pragma once
// When the pair of pictures that is being drawn reaches the eyes. What a push is felt and heard by goes by it: xr.cpp says it, haptics.hpp
// and click_sound.hpp wait for it.
#include <atomic>
#include <chrono>
#include <cstdint>

namespace ac6::picture {
// Nanoseconds, the clock of haptics.hpp and of xr_pace.hpp (QueryPerformanceCounter).
[[nodiscard]] inline int64_t clock() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline std::atomic<int64_t> seen{};  // 0: nobody knows, as on a monitor. Then at once
}  // namespace ac6::picture
