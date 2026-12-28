#pragma once
// The VR controllers as a gamepad in a sortie seen in the game's own view (docs/view_mode.md). MenuPad (controllers.hpp) already
// puts every control where a gamepad has it. In the cabin the levers and switches do what a controller has no button for;
// here that is left:
//   Quest, Index   no D-pad: while the left hand holds its menu control (the menu button, the trackpad pressed) the right stick is
//                  the D-pad. A short press alone is still the button itself, given when it is let go.
//                  Quest: X and Y together are the menu button, too. SteamVR keeps that button for itself.
//   Vive           no sticks: a thumb that rests on a pad is the stick, a press in the middle the press of the stick. Its left
//                  pad is a D-pad already.
// D-pad left and then a weapon drops that weapon, on all of them. A weapon that was firing before the left is not dropped.
#include "controllers.hpp"

namespace ac6::controllers {
class PlayPad {
    static constexpr uint64_t tap = 500, tapped = 100;   // ms: longer is no tap; how long the game sees one
    static constexpr float on = .6f, off = .4f;
    bool armed{}, held{}, used{}, resting{}, chord{}, leftwards{};
    uint64_t since{}, until{};
    WORD dir{};
    unsigned before{};                                   // the weapons that were held when the left came
public:
    void reset() { *this = PlayPad{}; }
    // `p` = MenuPad::read(hands, true) of the same sample.
    XINPUT_GAMEPAD step(XINPUT_GAMEPAD p, const Raw (&hands)[2], uint64_t now) {
        for (int i = 0; i < 2; ++i) {
            const auto& h = hands[i];
            if (h.stickValid || !h.pad.present) continue;
            const bool there = std::abs(h.pad.at.x) <= 1 && std::abs(h.pad.at.y) <= 1;
            if (h.pad.pressed) {
                if (!there || PadZone::of(h.pad.at, false) != PadZone::Centre) continue;
                if (i && !(h.primary)) p.wButtons &= WORD(~XINPUT_GAMEPAD_A);   // in the menus the middle is A, too
                p.wButtons |= i ? XINPUT_GAMEPAD_RIGHT_THUMB : XINPUT_GAMEPAD_LEFT_THUMB;
            } else if (there) {
                (i ? p.sThumbRX : p.sThumbLX) = SHORT(std::lround(h.pad.at.x * 32767));
                (i ? p.sThumbRY : p.sThumbLY) = SHORT(std::lround(h.pad.at.y * 32767));
            }
        }
        expansion(p);
        if (hands[0].pad.present) return left(p, (p.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) != 0);   // it has its own D-pad
        const WORD own = hands[1].pad.hasMenu ? XINPUT_GAMEPAD_BACK : XINPUT_GAMEPAD_START;
        // Neither of the two alone until both have been let go.
        const auto& l = hands[0];
        chord = !hands[1].pad.hasMenu && ((l.primary && l.secondary) || (chord && (l.primary || l.secondary)));
        if (chord) p.wButtons &= WORD(~(XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y));
        const bool down = l.pad.menu || chord;
        const auto s = hands[1].stickValid ? hands[1].stick : XrVector2f{};
        const float x = std::abs(s.x) <= 1 ? s.x : 0.f, y = std::abs(s.y) <= 1 ? s.y : 0.f, far_ = std::max(std::abs(x), std::abs(y));
        armed |= !down;                                  // held since before: not until it was let go once
        if (armed && down && !held) held = true, used = false, since = now;
        if (!down && held) {
            held = false;
            if (!used && now - since <= tap) until = now + tapped;
            dir = 0;
            resting = far_ > .35f;                       // the stick turns nothing before it has come back
        }
        p.wButtons &= WORD(~own);
        if (now < until) p.wButtons |= own;
        if (far_ <= .35f) resting = false;
        if (held) {
            if (far_ < off) dir = 0;
            else if (!dir && far_ > on) {
                dir = WORD(std::abs(y) >= std::abs(x) ? (y > 0 ? XINPUT_GAMEPAD_DPAD_UP : XINPUT_GAMEPAD_DPAD_DOWN)
                                                      : (x > 0 ? XINPUT_GAMEPAD_DPAD_RIGHT : XINPUT_GAMEPAD_DPAD_LEFT));
                used = true;
            }
            p.wButtons |= dir;
        }
        if (held || resting) p.sThumbRX = p.sThumbRY = 0;
        return left(p, held && dir == XINPUT_GAMEPAD_DPAD_LEFT);
    }
private:
    static unsigned weapons(const XINPUT_GAMEPAD& p) {
        return unsigned(p.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) | unsigned(p.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) << 1 |
               unsigned((p.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0) << 2 | unsigned((p.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0) << 3;
    }
    XINPUT_GAMEPAD left(XINPUT_GAMEPAD p, bool on_) {
        const unsigned now_ = weapons(p);
        before = !on_ ? 0 : leftwards ? before & now_ : now_;
        leftwards = on_;
        if (!on_) return p;
        if (!before) return purge(p);
        p.wButtons &= WORD(~XINPUT_GAMEPAD_DPAD_LEFT);   // it goes on firing, and the left waits for it
        return p;
    }
    // D-pad left drops the weapon that is pressed with it: one weapon, and nothing else, as the switches of the cabin send it.
    static XINPUT_GAMEPAD purge(const XINPUT_GAMEPAD& p) {
        XINPUT_GAMEPAD out{};
        out.wButtons = XINPUT_GAMEPAD_DPAD_LEFT;
        if (p.bLeftTrigger > 127) out.bLeftTrigger = 255;
        else if (p.bRightTrigger > 127) out.bRightTrigger = 255;
        else if (p.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) out.wButtons |= XINPUT_GAMEPAD_LEFT_SHOULDER;
        else if (p.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) out.wButtons |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
        return out;
    }
};
}  // namespace ac6::controllers
