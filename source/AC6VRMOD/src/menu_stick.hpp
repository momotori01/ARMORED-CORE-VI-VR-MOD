#pragma once
// The right stick of the VR controllers in the game's menus (110). The left one is the cursor, as on a gamepad; whoever takes the
// other hand found that nothing moved. The right stick turns the AC in the garage, moves the map and rolls a text, and keeps that:
//   a flick, there and back within a quarter of a second, is one step of the cursor on every screen;
//   with the pause menu up there is nothing to turn, and the stick held is the cursor as well.
// The step is given as the left stick, all the way for a tenth of a second: that is what the menus are known to take.
// On top of MenuPad (controllers.hpp), which lets no stick through that was held while the menu opened.
#include "controllers.hpp"
#include <algorithm>
#include <cmath>

namespace ac6::controllers {
class MenuStick {
    static constexpr float out = .6f, in = .35f;
    static constexpr uint64_t quick = 250, shown = 100, between = 60;   // ms
    XrVector2f way{}, step_{};
    uint64_t since{}, until{};
    bool away{}, held{};
    static XrVector2f along(XrVector2f s) {     // one way at a time
        return std::abs(s.y) >= std::abs(s.x) ? XrVector2f{0, s.y > 0 ? 1.f : -1.f} : XrVector2f{s.x > 0 ? 1.f : -1.f, 0};
    }
public:
    void reset() { *this = MenuStick{}; }
    // `p` = MenuPad::read of the same sample. `paused`: the pause menu of the game is up.
    XINPUT_GAMEPAD step(XINPUT_GAMEPAD p, bool paused, uint64_t now) {
        const XrVector2f s{p.sThumbRX / 32767.f, p.sThumbRY / 32767.f};
        const float far_ = std::max(std::abs(s.x), std::abs(s.y));
        if (far_ > in && !away) { away = true; since = now; way = {}; }
        if (away && far_ > out && !way.x && !way.y) way = along(s);
        if (far_ <= in && away) {
            away = false;
            if (!held && (way.x || way.y) && now - since <= quick && now >= until + between) { step_ = way; until = now + shown; }
            held = false;
        }
        const auto free = std::max(std::abs(int(p.sThumbLX)), std::abs(int(p.sThumbLY))) <= int(in * 32767);
        XrVector2f give{};
        if (now < until) give = step_;
        else if (paused && away && (way.x || way.y)) { give = way; held = true; }
        if (free && (give.x || give.y)) {       // the left hand goes first
            p.sThumbLX = SHORT(std::lround(give.x * 32767));
            p.sThumbLY = SHORT(std::lround(give.y * 32767));
        }
        return p;
    }
};
} // namespace ac6::controllers
