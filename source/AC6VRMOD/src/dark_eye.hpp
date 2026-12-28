#pragma once
// Before the start the monitor is black in every pixel, and the cabin around it is shut: nothing of the game's picture is seen,
// by either eye. Its picture for the right eye is the whole frame over again (4 of 11 ms on an RTX 4080). As long as the monitor
// of the left eye has just been drawn black, the right one is given the cabin without that work behind it.
//
// It is asked for every pair of pictures, after the left eye and before the right one, of what was really drawn: a scene of
// the game that comes up on the monitor has both eyes from its first picture. The power is on for a second before anything of
// the outside shows (boot_picture.hpp), and from its first frame the right eye is drawn again: what the game keeps from one
// picture to the next has settled by then.
//
// For measurements: AC6VR_DARK_EYE=0 always both, 1 this, 1a in turns of three seconds.
#include "light_level.hpp"

namespace ac6::darkeye {
inline const light::Own& own() {
    static const light::Own v = light::own(L"AC6VR_DARK_EYE", 1);
    return v;
}
[[nodiscard]] inline bool wanted(uint64_t milliseconds) {
    if (own().value >= 0) return own().value && !(own().turns && milliseconds / 3000 % 2);
    return light::level() >= light::Standard;
}
// view: what Cockpit::draw() gives the shader. [11] the state of the AC (-1 a film, 2 down), [48] the light of the cabin, [50] the
// outside in a scene before the start, [51] the outside as the power comes up.
[[nodiscard]] inline bool black(const float* view, bool powered) {
    return !powered && view[11] >= 0 && view[11] < 1.5f && view[48] == 0 && view[50] == 0 && view[51] == 0;
}
} // namespace ac6::darkeye
