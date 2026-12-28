#pragma once
// Test option only. AC6VR_TEST_VIEW=<seconds, 1 to 60>: from the cockpit to the game's own view and back every so many
// seconds, for a run without hands on the menu (docs/view_mode.md). Without it nothing here does anything.
#include "view_mode.hpp"
#include <cstdlib>

namespace ac6::viewmode {
// Pure: which view at `ms` since the first question.
[[nodiscard]] constexpr View turnAt(uint64_t ms, unsigned seconds) noexcept {
    return seconds && ms / (1000ull * seconds) % 2 ? View::normal : View::cockpit;
}
inline void trial(uint64_t now) noexcept {   // the Present thread, before present()
    static const unsigned seconds = [] {
        char text[8]{};
        size_t size{};
        if (getenv_s(&size, text, "AC6VR_TEST_VIEW") || !size) return 0u;
        const long n = std::strtol(text, nullptr, 10);
        return n >= 1 && n <= 60 ? unsigned(n) : 0u;
    }();
    static const uint64_t from = now;
    if (seconds) want(turnAt(now - from, seconds));
}
}  // namespace ac6::viewmode
