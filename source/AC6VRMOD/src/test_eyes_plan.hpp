#pragma once
// Where the made-up head of an unattended AC TEST looks (test_eyes.hpp). Numbers only.
#include "core_look.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ac6::testeyes {
enum class Mode : uint8_t { off, still, sweep, look, arm };
// AC6VR_TEST_EYES: 1 straight ahead, 2 turns and leans slowly, 3 one fixed direction after another, 4 the left arm all the time.
[[nodiscard]] constexpr Mode mode(const wchar_t* text, size_t length) noexcept {
    return length == 1 && text[0] >= L'1' && text[0] <= L'4' ? Mode(text[0] - L'0') : Mode::off;
}

struct Look { float yaw, pitch; const char* name; };  // degrees, right and up
inline constexpr std::array<Look, 8> looks{{
    {0, 0, "ahead"}, {-40, 0, "left"}, {40, 0, "right"}, {0, -35, "down"},
    {0, 30, "up"}, {-70, -20, "left-arm"}, {70, -20, "right-arm"}, {0, 0, "ahead"},
}};
inline constexpr int64_t hold = 2000;  // ms in one direction: the recorder takes a pair a second
[[nodiscard]] constexpr size_t at(int64_t ms) noexcept { return size_t(std::max<int64_t>(ms, 0) / hold) % looks.size(); }

struct Head { Rot rotation; Vec position; };
// `ms` since the eyes came on.
[[nodiscard]] inline Head head(Mode m, int64_t ms) noexcept {
    if (m == Mode::look) {
        const Look& l = looks[at(ms)];
        return {corelook::head({l.yaw, l.pitch}), {}};
    }
    if (m == Mode::arm) return {corelook::head({-55, -10}), {}};
    if (m != Mode::sweep) return {{0, 0, 0, 1}, {}};
    const float phase = float(ms % 6000) / 6000.f * 6.283185307f;  // the garage mock's path, in 6 s
    return {corelook::head({38.f * std::sin(phase), 0}), {.105f * std::sin(phase), .045f * std::sin(phase * 2), .075f * std::sin(phase * 3)}};
}

// One pair of eyes as the headset hands them over: 64 mm apart, the measured field of view of an Index.
[[nodiscard]] inline std::array<XrView, 2> eyes(const Head& h) noexcept {
    std::array<XrView, 2> out{{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}};
    for (int i = 0; i < 2; ++i) {
        out[i].pose.orientation = h.rotation;
        out[i].pose.position = plus(h.position, rotate(h.rotation, {i ? .032f : -.032f, 0, 0}));
        out[i].fov = i ? XrFovf{-.742f, .950f, .759f, -.933f} : XrFovf{-.959f, .735f, .769f, -.925f};
    }
    return out;
}

// AC6VR_TEST_EYES_SAME=1: does drawing the right eye change anything it should not? The right eye stands in the
// left one for the middle 7 s of every 14, while the left one never changes. Then
//   left == right while they are the same camera, or some work of the frame does not bear a second run;
//   left == left before and after,                or the right eye's picture leaks into the next left one.
// Each phase holds one unscaled pair (2.5, 9.5, 16.5 s: test_eyes.hpp).
inline constexpr int64_t samePhase = 7000;
[[nodiscard]] constexpr bool same(int64_t ms) noexcept { return std::max<int64_t>(ms, 0) / samePhase % 2 == 1; }
static_assert(!same(-1) && !same(2500) && !same(6999) && same(7000) && same(9500) && !same(16500));
}  // namespace ac6::testeyes
