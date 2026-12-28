#pragma once
// The presses of the two sticks where no AC is flown: the garage, a film, a load, the title, the page of a result (BACKLOG 173, 12-25). The
// right one is START, the left one SELECT (BACK, the View button): who has nothing but the VR controllers had neither under the thumbs. A
// film is skipped by START, not by SELECT: the first press of any button opens the window of the skip, a new press of START within five
// seconds takes it (action 20 of the game's table is pad 2013, "Start"). Before (140) the left one opened the system menu and the right one
// took the view anew; the view has F1 and the headset put on again.
//   Right: the game's own R3 goes with START. No screen has both of them, the view mode and the photo mode have their reset on R3, and a
//          START alone reaches the game for a moment only (SwitchPulse): beside R3 it is as long as the press.
//   Left:  SELECT alone. The SHOP and the parts have the help on it and the sorting on L3, and one press is not both.
// In the pause menu of a sortie both are what they were, L3 and R3, but for a film.
// On top of MenuPad (controllers.hpp), which lets no press through that was held while the menu opened.
#include "controllers.hpp"
#include <cstdint>

namespace ac6::controllers {
class MenuPress {
    enum class Is : uint8_t { Up, Game, Ours };
    Is is[2]{};                         // what a press is it stays until the release, whatever the game does under it
    static constexpr WORD own[2]{XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB};
public:
    struct Out { XINPUT_GAMEPAD pad{}; bool select{}, start{}; };    // the two once a press, for the log
    void reset() { *this = MenuPress{}; }
    Out step(XINPUT_GAMEPAD p, bool ashore) {
        Out o{p};
        for (int i = 0; i < 2; ++i) {
            if (!(p.wButtons & own[i])) { is[i] = Is::Up; continue; }
            if (is[i] == Is::Up) { is[i] = ashore ? Is::Ours : Is::Game; (i ? o.start : o.select) = ashore; }
            if (is[i] != Is::Ours) continue;
            if (!i) o.pad.wButtons &= WORD(~own[0]);
            o.pad.wButtons |= i ? XINPUT_GAMEPAD_START : XINPUT_GAMEPAD_BACK;
        }
        return o;
    }
    // The AC is flown again, in the game's own view: there the controllers go on being the gamepad they were. A thumb that is still down
    // from the film was SELECT or START, and is no assault boost and no target assist before it has been let go. The other way round a
    // press of the flight stays the game's, and skips nothing. (In the cabin the hands have both from MenuPad and armtrace::HandGate.)
    XINPUT_GAMEPAD flying(XINPUT_GAMEPAD p) {
        for (int i = 0; i < 2; ++i) {
            if (!(p.wButtons & own[i])) is[i] = Is::Up;
            else if (is[i] == Is::Up) is[i] = Is::Game;
            else if (is[i] == Is::Ours) p.wButtons &= WORD(~own[i]);
        }
        return p;
    }
};
} // namespace ac6::controllers
