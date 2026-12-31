#pragma once
// The settings of BACKLOG 76, 77 and 79 as every part of the add-on reads them: how the seat behaves while the own AC swings itself,
// how far it may leave the bob of the torso, which parts of the own AC the pilot does not see, and what is left of its arms in a blow. Changed by the launcher (the
// environment), VR MENU and the buttons at the right (docs/pause_menu.md); a change counts at once, from any thread.
// kMade: what is not made yet has neither a row nor a button. Whoever finishes one turns its word here to true in the same patch.
#include <windows.h>
#include <array>
#include <atomic>

namespace ac6::viewchoice {
enum Which : int { Steady, HeadBob, HideArms, HideLegs, NearArms, PitchLock, BodySize, AllyTag, StickDetach, SenseLeft, SenseRight, SeeThrough, Count };
inline constexpr bool kSteadyMade = true;       // bodycam, 76, 143: 0 off, 3 low (at most 30 degrees), 1 medium (20, the first), 2 high (locked). The numbers of before mean what they meant
inline constexpr bool kHeadBobMade = true;      // bodycam, 77: 0 off, 1 up to 10 cm, 2 up to 20 cm, 3 up to 40 cm (175; first since 2026-12-26, 186)
inline constexpr bool kHideArmsMade = true;     // corehide, 79: 0 shown, 1 hidden
inline constexpr bool kHideLegsMade = true;
inline constexpr bool kNearArmsMade = true;      // bodycam, 76: in a blade or a kick with STEADY on, the own arms near the eye: 0 stay (first, the choice of the user), 1 left out (arm_clear.hpp)
inline constexpr bool kBodySizeMade = true;      // fit, 102: which of bodysize::kCm (body_size.hpp) the own body and hands are drawn as
// The launcher looks for the whole name in the add-on before it offers a row, so a name is in the program only once it is made.
// bodycam, 114, 177: 0 the view tilts with the cockpit, 1 it stays level (first since 2026-12-26, the word of the user, 186). The lever in the cockpit changes it (pitch_lock.hpp), and the row of VR MENU.
inline constexpr bool kPitchLockMade = true;
// markers and cabin, 220: 0 off (first), 1 the names and AP of the friends above their ACs, in the cockpit. The key ALLY TAG on the right panel is this value. (LEVER SWAP, 144, was here until 42w.)
inline constexpr bool kAllyTagMade = true;
// strafe, 160: 0 off (first), 1 the control sticks come off their mounts and go with the gloves (lever_detach.hpp). The key LEVER DETACH on the right panel is this value.
inline constexpr bool kStickDetachMade = true;
// stick, 234, 246: how each control stick answers (leverfeel::stages), four stages. The four switches before each stick are these two values (sense_switches.hpp). The numbers of
// before, when there were three, mean what they meant: 3 is stage 1, 0 stage 2, 1 stage 3, 2 stage 4 (stageOf). The first ones, 4 for the left and 3 for the right, are what the sticks were before.
inline constexpr bool kSenseMade = true;
// cabin, 247: 0 the centre display as ever (first), 1 the outside shows through behind its writing. The button DISPLAY below that display is this value (display_switch.hpp).
inline constexpr bool kSeeThroughMade = true;
struct One { const char* name; const wchar_t* env; int first, most; };   // name: in AC6VR.cockpit.ini
[[nodiscard]] consteval std::array<One, Count> all() {
    std::array<One, Count> a{{{nullptr, nullptr, 1, 3}, {nullptr, nullptr, 3, 3}, {nullptr, nullptr, 0, 1}, {nullptr, nullptr, 0, 1}, {nullptr, nullptr, 0, 1}, {nullptr, nullptr, 1, 1}, {nullptr, nullptr, 3, 6}}};
    if (kSteadyMade) a[Steady].name = "STEADY", a[Steady].env = L"AC6VR_STEADY";
    if (kHeadBobMade) a[HeadBob].name = "HEAD_BOB", a[HeadBob].env = L"AC6VR_HEAD_BOB";
    if (kHideArmsMade) a[HideArms].name = "HIDE_ARMS", a[HideArms].env = L"AC6VR_HIDE_ARMS";
    if (kHideLegsMade) a[HideLegs].name = "HIDE_LEGS", a[HideLegs].env = L"AC6VR_HIDE_LEGS";
    if (kNearArmsMade) a[NearArms].name = "NEAR_ARMS", a[NearArms].env = L"AC6VR_NEAR_ARMS";
    if (kPitchLockMade) a[PitchLock].name = "PITCH_LOCK", a[PitchLock].env = L"AC6VR_PITCH_LOCK";
    a[AllyTag].most = 1;
    if (kAllyTagMade) a[AllyTag].name = "ALLY_TAG", a[AllyTag].env = L"AC6VR_ALLY_TAG";
    a[StickDetach].most = 1;
    if (kStickDetachMade) a[StickDetach].name = "STICK_DETACH", a[StickDetach].env = L"AC6VR_STICK_DETACH";
    a[SenseLeft].first = 2, a[SenseRight].first = 1, a[SenseLeft].most = a[SenseRight].most = 3;
    if (kSenseMade) a[SenseLeft].name = "SENSE_LEFT", a[SenseLeft].env = L"AC6VR_SENSE_LEFT", a[SenseRight].name = "SENSE_RIGHT", a[SenseRight].env = L"AC6VR_SENSE_RIGHT";
    a[SeeThrough].most = 1;
    if (kSeeThroughMade) a[SeeThrough].name = "SEE_THROUGH", a[SeeThrough].env = L"AC6VR_SEE_THROUGH";
    if (kBodySizeMade) a[BodySize].name = "BODY_SIZE", a[BodySize].env = L"AC6VR_BODY_SIZE";
    return a;
}
inline constexpr std::array<One, Count> kAll = all();
// Of SenseLeft and SenseRight: the stage 0..3, from the one that answers least, and back.
[[nodiscard]] constexpr int stageOf(int value) noexcept { return (value + 1) % 4; }
[[nodiscard]] constexpr int valueOf(int stage) noexcept { return (stage + 3) % 4; }
[[nodiscard]] constexpr bool made(Which w) noexcept { return kAll[size_t(w)].name != nullptr; }
// Anything else than one digit that exists is the first value.
[[nodiscard]] constexpr int parse(Which w, const wchar_t* text, unsigned long size) noexcept {
    const auto& o = kAll[size_t(w)];
    return size == 1 && text[0] >= L'0' && text[0] <= L'0' + o.most ? text[0] - L'0' : o.first;
}
namespace detail {
[[nodiscard]] inline std::array<std::atomic<int>, Count>& values() noexcept {
    static std::array<std::atomic<int>, Count> v;
    [[maybe_unused]] static const bool read = [] {
        for (int w = 0; w < Count; ++w) {
            wchar_t text[4]{};
            const auto env = kAll[size_t(w)].env;
            v[size_t(w)] = env ? parse(Which(w), text, GetEnvironmentVariableW(env, text, 4)) : 0;   // not made: everything as it was
        }
        return true;
    }();
    return v;
}
}  // namespace detail
[[nodiscard]] inline int get(Which w) noexcept { return detail::values()[size_t(w)].load(std::memory_order_relaxed); }
[[nodiscard]] inline bool hidden(Which w) noexcept { return get(w) != 0; }
inline void choose(Which w, int value) noexcept {
    if (made(w) && value >= 0 && value <= kAll[size_t(w)].most) detail::values()[size_t(w)].store(value, std::memory_order_relaxed);
}
}  // namespace ac6::viewchoice
