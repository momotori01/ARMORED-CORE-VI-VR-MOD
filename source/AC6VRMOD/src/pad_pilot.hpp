#pragma once
// Does the player use the gamepad and not the VR controllers. Nearly everybody plays with one of the two (BACKLOG 110), but a controller
// is often seen for a moment, when the headset is put on, and then lies there. So it goes by what was used last: something new on the
// gamepad while the hands do not have the game (pad_turn.hpp). How the gamepad lies there is nothing new: a stick that does not come
// back to its middle, a trigger under a cushion. Without a gamepad nobody plays with one; Steam Input names none for a moment as well,
// when the game goes from the fight to its menus, so only one that stays away is gone.
#include <Windows.h>
#include <Xinput.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>

namespace ac6 {
class PadPilot {
    std::atomic<bool> pad{};
    XINPUT_GAMEPAD rest{};      // as it lies there; what is let go since is out of it
    XINPUT_GAMEPAD mine{};      // as it is now
    bool known{};
    ULONGLONG there{};
    static constexpr int far_ = 8000;
    static bool pulled(BYTE v) noexcept { return v > XINPUT_GAMEPAD_TRIGGER_THRESHOLD; }
    // A stick that comes back is no push, and from there it can be pushed again.
    static bool pushed(SHORT& from, SHORT v) noexcept {
        from = from > 0 ? std::clamp<SHORT>(v, 0, from) : std::clamp<SHORT>(v, from, 0);
        return std::abs(int(v) - int(from)) > far_;
    }
public:
    static constexpr ULONGLONG gone = 2000;     // ms
    // Once per poll of the game. `p`: the gamepad itself, nothing of the hands in it. `hands`: the controllers have the game.
    void step(bool connected, const XINPUT_GAMEPAD& p, bool hands, ULONGLONG now) noexcept {
        if (hands) pad = false;
        if (!connected) {
            if (now - there >= gone) pad = false, known = false;
            return;
        }
        there = now;
        mine = p;
        if (hands || !known) { rest = p; known = true; return; }
        const bool button = p.wButtons & ~rest.wButtons;
        const bool trigger = (pulled(p.bLeftTrigger) && !pulled(rest.bLeftTrigger)) || (pulled(p.bRightTrigger) && !pulled(rest.bRightTrigger));
        const bool lx = pushed(rest.sThumbLX, p.sThumbLX), ly = pushed(rest.sThumbLY, p.sThumbLY);
        const bool rx = pushed(rest.sThumbRX, p.sThumbRX), ry = pushed(rest.sThumbRY, p.sThumbRY);
        rest.wButtons &= p.wButtons;
        if (!pulled(p.bLeftTrigger)) rest.bLeftTrigger = 0;
        if (!pulled(p.bRightTrigger)) rest.bRightTrigger = 0;
        if (button || trigger || lx || ly || rx || ry) pad = true;
    }
    [[nodiscard]] bool plays() const noexcept { return pad; }
    // The gamepad itself, nothing of the hands in it: nullptr without one, or while the game does not read. Under the lock of step().
    [[nodiscard]] const XINPUT_GAMEPAD* own(ULONGLONG now) const noexcept { return known && now - there < 200 ? &mine : nullptr; }
};
}  // namespace ac6
