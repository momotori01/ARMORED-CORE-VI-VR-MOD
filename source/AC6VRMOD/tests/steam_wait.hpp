#pragma once
// How SteamVR lets a program wait that does not finish a frame in time, for the headset of the tests (paced_runtime.cpp,
// AC6VR_HEADSET_STEAM). Pure arithmetic: tests/steam_wait.cpp.
//
// Measured in the headset check of 42p (2026-12-25 22:30 to 22:41, SteamVR, 75 Hz, no motion smoothing, the direct frame loop, 478 s):
// in 46 % of the tenths of a second there was a frame of two refreshes, those tenths held 40.0 pictures a second, and after one of them the
// next was one too in 89 %. xrWaitFrame told a period of 26.7 ms in many of them. Frames that only wait for the next refresh hold 51 pictures
// in such a tenth, and the next is late too in 73 %. So the program is held at half rate for a while. "Half rate after 1 late frame, back
// after 8 in time" gives 41 to 43 pictures and 85 to 91 %, "after 2, back after 20" 42 to 44 and 84 to 90 %: SteamVR's own rule is not known.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace steamwait {
struct Turn { int64_t slot{}, period{}; };
class Gate {
    unsigned enter_{}, leave_{}, late_{}, good_{};
    bool on_{}, half_{}, always_{};
public:
    // "1:8" = half rate after 1 late frame, back after 8 in time. "half" = always, as with motion smoothing. Anything else: off.
    void set(const char* text) {
        *this = {};
        if (!std::strcmp(text, "half")) { on_ = half_ = always_ = true; return; }
        char rest{};
        on_ = sscanf_s(text, "%u:%u%c", &enter_, &leave_, &rest, 1u) == 2 && enter_ && leave_;
    }
    [[nodiscard]] explicit operator bool() const noexcept { return on_; }
    [[nodiscard]] bool half() const noexcept { return half_; }
    void reset() noexcept { late_ = good_ = 0; half_ = always_; }
    // The program asks at `in` for its next frame. Slot n opens at n * period on the same clock; the last frame had `last`.
    [[nodiscard]] Turn next(int64_t in, int64_t period, int64_t last) noexcept {
        constexpr int64_t slack = 300'000;                                          // the sleep before it may have ended late
        const bool late = in > (last + 1) * period + slack;
        const int64_t open = late ? (in + period - 1) / period : last + 1;          // the first one that is still to open
        const Turn t{std::max(last + (half_ ? 2 : 1), open), half_ ? 2 * period : period};
        if (late) { ++late_; good_ = 0; } else { ++good_; late_ = 0; }
        if (!always_) {
            if (!half_ && late_ >= enter_) { half_ = true; good_ = 0; }
            else if (half_ && good_ >= leave_) { half_ = false; late_ = 0; }
        }
        return t;
    }
};
}
