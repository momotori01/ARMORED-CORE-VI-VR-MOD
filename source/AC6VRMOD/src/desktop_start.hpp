#pragma once
// The start-up of the cabin without VR hands: the pilot's own hands go to the eight switches and the starter and push them,
// both at once. Nothing is switched from outside: Ignition sees the same fingertips as in VR, so the lamps, the sounds and
// the start itself are the same. One press of A or Z asks for all of it (start_press.hpp, ask()). Or as long as the player
// holds the button below: let go of it and the hands go back to the sticks; what was pushed stays pushed, and the next hold
// goes on from there.
// The same button after a shutdown (docs/reboot_panel.md): the fallen switches as they get their current back, and the
// starter once a friend has the restart ready.
//
// In a cabin that runs there is nothing to start. Held longer there, the same button is the left hand on the square button of
// IFF OVERRIDE (ally_button.hpp), once for every hold. And the button the player scans with, held as long, is the right hand on
// AUTO SCAN (desk_keys.hpp): on, and with the next hold off.
#include "ally_button.hpp"
#include "deck_slide.hpp"
#include "desk_keys.hpp"
#include "desktop_view.hpp"
#include "ignition.hpp"

namespace ac6::desktop {
// The button: View on the pad, Z on the keyboard. The game's own table (CSPcKeyConfig, 1.09) gives neither anything to
// do in a mission: View is only in its menus, Z is nowhere.
inline constexpr WORD startButton = XINPUT_GAMEPAD_BACK;
inline constexpr int startKey = 'Z';
inline constexpr float startAfter = .30f;      // seconds: a touch in passing does nothing
inline constexpr float allyAfter = 1.f;        // it opens the lock on friends: not by mistake
inline constexpr float scanAfter = 1.f;        // the game itself scans with the press and does nothing with the hold

// Switches without current do not stay up. An Ignition from before the shutdown had that has none.
template <class Panel> [[nodiscard]] unsigned asleep(const Panel& panel) {
    if constexpr (requires { panel.asleep; }) return panel.asleep;
    else return 0;
}

class StartHands {
public:
    // Once per pair, before the cockpit is tracked. `wanted`: the button is down. `starter`: it would start something now.
    // `live`: the cabin runs and its switches work. `scan`: the player holds the scan button.
    // A hand that has nothing to do here is nullopt: it belongs on its stick.
    std::array<std::optional<HandInput>, 2> step(const Ignition& panel, bool starter, bool live, bool wanted, float dt, const XrPosef& anchor, bool scan = false,
                                                const DeckSlide& decks = {}) {
        dt = dt > 0 && dt < .2f ? dt : 0;
        held = wanted ? held + dt : 0;
        // Not the hold that has just started the cabin: it has to be let go of in between.
        ally = live && (wanted ? ally : true);
        scanned = live && scan ? scanned + dt : 0;
        automatic = live && (scan ? automatic : true);
        const bool go = held >= startAfter;
        std::array<std::optional<HandInput>, 2> out;
        for (int i = 0; i < 2; ++i) {
            auto& h = hand[i];
            if (h.slot < 0) {
                if (go) h.slot = next(panel, starter, i);
                if (h.slot < 0 && !i && ally && held >= allyAfter) { h.slot = Ally; ally = false; }
                if (h.slot < 0 && i && automatic && scanned >= scanAfter) { h.slot = Auto; automatic = false; }
                if (h.slot < 0 && !h.away) continue;
                if (h.slot >= 0) { h.from = h.away ? h.at : grips[i]; h.t = 0; h.away = true; h.leg = 0; }
                else if (h.leg != 3) { h.from = h.at; h.t = 0; h.leg = 3; }       // all done here: home
            }
            h.t += dt;
            // The way: to the front of the switch, in, out. Then the next one.
            constexpr float seconds[4]{.22f, .20f, .10f, .22f};
            // The square button is seen from 13 mm before and behind its face alone: slowly enough for 30 pictures a second.
            const bool square = h.slot >= Ally;
            const float f = std::min(1.f, h.t / (square && h.leg == 1 ? .34f : seconds[h.leg]));
            const Vec tip = Ignition::fingertip(open(), i);
            const float deep = square ? .024f : .017f;                             // those two are read from where the finger met them
            const Vec face = h.slot < 0 ? Vec{} : h.slot == Ally ? AllyButton::face : h.slot == Auto ? DeskKeys::face(DeskKeys::Auto) : Ignition::buttons[h.slot];
            const auto front = [&](float z) {                                      // where the side deck has it
                return minus(plus(plus(face, {decks.at(face), 0, 0}), scale(h.slot == Ally ? AllyButton::push : h.slot == Auto ? DeskKeys::push : Ignition::push[h.slot], z)), tip);
            };
            const auto glide = [](Vec a, Vec b, float s) { return plus(scale(a, 1 - s), scale(b, s)); };
            if (h.leg == 0) h.at = glide(h.from, front(-.075f), f * f * (3 - 2 * f));
            else if (h.leg == 1) h.at = front(-.075f + (.075f + deep) * f);
            else if (h.leg == 2) h.at = front(deep - (deep + .075f) * f);
            else h.at = glide(h.from, grips[i], f * f * (3 - 2 * f));
            out[i] = input(h.at, anchor);
            if (f < 1) continue;
            h.t = 0;
            if (h.leg == 3) { h = {}; continue; }                                 // at the stick, open: it takes it next
            if (++h.leg == 3) { h.leg = 0; h.slot = -1; }
        }
        return out;
    }
    // Held for longer than in passing: for a view that shows no hands.
    [[nodiscard]] bool holds() const { return held >= startAfter; }
    // Before step(), with `wanted`: asked for by a press, so at once and not after a hold.
    void ask() { held = std::max(held, startAfter); }
    // A hand is on its way, or at a switch.
    [[nodiscard]] bool away() const { return hand[0].away || hand[1].away; }
    void clear() { *this = {}; }

private:
    struct Hand { int slot = -1, leg{}; float t{}; Vec from{}, at{}; bool away{}; } hand[2];
    float held{}, scanned{};
    bool ally{}, automatic{};                     // this hold may still go to that button
    static constexpr int Ally = Ignition::Count, Auto = Ally + 1;

    // The left hand has the front panel, the right one the toggles and then, with all eight on, the starter.
    [[nodiscard]] static int next(const Ignition& panel, bool starter, int side) {
        const int first = side ? Ignition::BattLeft : Ignition::TabLeft, last = side ? Ignition::BattRight : Ignition::Rdy;
        for (int k = first; k <= last; ++k) if (panel.travel[k] < 1 && !(asleep(panel) >> k & 1)) return k;
        return side && starter && panel.ready() ? int(Ignition::Starter) : -1;
    }
    [[nodiscard]] static GlovePose open() { GlovePose g; g.index = .15f; g.visible = true; return g; }
    [[nodiscard]] static HandInput input(Vec at, const XrPosef& anchor) {
        HandInput h;
        h.tracked = h.oriented = true;
        h.rotation = anchor.orientation;
        const Vec seen = minus(at, eyePoint);
        h.position = plus(anchor.position, rotate(anchor.orientation, {seen.x, seen.y, 2 - seen.z}));
        return h;
    }
};
}  // namespace ac6::desktop
