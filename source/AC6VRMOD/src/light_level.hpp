#pragma once
// How far the picture is made lighter (AC6仕様.txt 55; docs/performance.md). What no eye sees is always left out: that is no choice.
// The player chooses one thing, in the launcher and in the pause menu: whether the edge of the view is drawn coarsely, level 1 or 2.
// What belongs to a level is decided by those who draw (unseen_rate.hpp, lens_mask.hpp, shadow_keep.hpp). Each of them also has a
// variable of its own for measurements; where that is set, it goes before the level.
//
// AC6VR_LIGHT, from the line LIGHT= of AC6VR.cockpit.ini:
//   0 off        for measurements only: everything is drawn as if nobody had tried to save anything. No menu offers it
//   1 standard   left out or drawn coarsely is only what no eye sees
//   2 light      also what is hard to see: the edge of the view is drawn in blocks of 2x2 pixels
//   a            the three of them in turn, three seconds each, to compare in one run
#include <windows.h>
#include <atomic>
#include <cstdint>

namespace ac6::light {
enum Level : int { Off, Standard, Light, Count };
inline constexpr const char* kName = "LIGHT";
// For a player who has not chosen. The launcher's CabinSettings.First is the same.
inline constexpr int kFirst = Standard;

struct Wish { int level{kFirst}; bool turns{}; };
[[nodiscard]] constexpr Wish parse(const wchar_t* v, size_t n) noexcept {
    if (n == 1 && v[0] >= L'0' && v[0] < L'0' + Count) return {int(v[0] - L'0'), false};
    if (n == 1 && v[0] == L'a') return {Light, true};
    return {};
}
[[nodiscard]] inline const Wish& atStart() {
    static const Wish wish = [] {
        wchar_t v[3]{};
        const auto n = GetEnvironmentVariableW(L"AC6VR_LIGHT", v, 3);
        return parse(v, n);
    }();
    return wish;
}
inline std::atomic<int>& chosen() {
    static std::atomic<int> level{atStart().level};
    return level;
}
[[nodiscard]] inline int level() { return chosen().load(std::memory_order_relaxed); }
// The pause menu. Out of range changes nothing.
inline void choose(int v) {
    if (v >= 0 && v < Count) chosen().store(v, std::memory_order_relaxed);
}
[[nodiscard]] constexpr int next(int v) { return (v + 1) % Count; }
// Once a present, before anyone asks for the level of the coming frame.
inline void step(uint64_t milliseconds) {
    if (atStart().turns) choose(int(milliseconds / 3000 % Count));
}
// A variable for measurements: its number, or -1 when it is not there. With "a" behind it the length is 2.
struct Own { int value{-1}; bool turns{}; };
[[nodiscard]] inline Own own(const wchar_t* name, int most) {
    wchar_t v[4]{};
    const auto n = GetEnvironmentVariableW(name, v, 4);
    if (!n) return {};
    if ((n == 1 || (n == 2 && v[1] == L'a')) && v[0] >= L'0' && v[0] <= L'0' + most) return {int(v[0] - L'0'), n == 2 && v[0] != L'0'};
    return {0, false};
}
} // namespace ac6::light
