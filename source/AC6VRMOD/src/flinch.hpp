#pragma once
// A light hit on the player's AC (BACKLOG 143). It does not break what the AC is doing: neither the state of the whole body nor its motion (ac6_action.hpp) changes, the
// jerk is laid over it, on a layer of its own. There the game asks for motion 54xx, in the air 1054xx, and counts what it is asked for: the count goes on with every hit,
// also when the same motion is asked for again (0x1403A5165, 0x1403A51F4), and is never 0. The number of the motion stays there when it is long over. Reads only.
#include "ac6_action.hpp"
#include "stereo.hpp"

namespace ac6::flinch {

constexpr uintptr_t kLayer = 15;       // seen in every hit of lock-0 to -2 and tug-5, 2026-12-25
constexpr uint32_t kCount = 0xA4;      // in one request
constexpr float kLasts = .8f;          // seconds: the longest of these motions; .5 in the air
constexpr float kGap = .5f;            // seconds without a frame: whatever came in them is over

struct Asked {
    int32_t motion{}, count{};
    bool operator==(const Asked&) const = default;
};
[[nodiscard]] constexpr bool isOne(int motion) noexcept {
    const int n = motion >= 100000 && motion < 200000 ? motion - 100000 : motion;
    return n >= 5400 && n < 5500;
}
// `chr`: the player's own AC. Game thread.
[[nodiscard]] inline std::optional<Asked> read(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto ctrl = chr ? mem::ptr(m, chr + mem::off::Chr_ChrCtrl) : 0;
    const auto anim = ctrl ? mem::ptr(m, ctrl + action::off::Ctrl_Anim) : 0;
    const auto at = anim + kLayer*action::off::Anim_Step;
    Asked a;
    if (!anim || !mem::get(m, at, a.motion) || !mem::get(m, at + kCount, a.count)) return {};
    return a;
}

class Watch {
    std::optional<Asked> was;
    float left{};
    XrTime last{};
    uint64_t generation{};
public:
    void reset() noexcept { *this = {}; }
    // Once for every frame: whether one is running.
    [[nodiscard]] bool apply(XrTime time, const std::optional<Asked>& now, uint64_t source) noexcept {
        const float dt = time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : kGap + 1;
        const bool follows = was && source == generation && dt <= kGap;
        last = time;
        generation = source;
        left = follows ? std::max(0.f, left - dt) : 0;
        if (now) {
            if (follows && *now != *was && isOne(now->motion)) left = kLasts;     // not the one that stood there when we came
            was = now;
        } else if (!follows) {
            was.reset();
        }
        return left > 0;
    }
};
}  // namespace ac6::flinch
