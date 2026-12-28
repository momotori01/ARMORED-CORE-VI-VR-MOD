#pragma once
// The question in the middle of a mission (2020, 2025, 2170; docs/choice_window.md): a window with an answer on the left
// and one on the right. The game takes the D-pad for it, left or right, at once: no confirming press follows, and jump,
// boost and quick boost are no keys of that window. In the cabin the D-pad is the thumbstick of a hand on its lever only,
// so while the game asks, the stick of either hand answers, wherever the hand is.
#include "ac6_mem.hpp"
#include "controllers.hpp"

namespace ac6::choice {
namespace rva {
    constexpr uint32_t Menus       = 0x4E15530;  // CSMenuMan* (static)
    constexpr uint32_t MenusVtable = 0x38F2E88;
}
namespace off {
    constexpr uint32_t Windows = 0x18;           // what the windows share with the scripts
    constexpr uint32_t Kind    = 0xF4;           // int32: the box in sight, 0 none, 1 and 11 a common one, 13 the question
    constexpr uint32_t Answer  = 0x1B4;          // int32 in Windows: -1 as long as nobody has answered, 1 left, 2 right
}
constexpr int32_t kQuestion = 13;

// Present thread, a racy snapshot: three reads. False whenever something does not fit.
[[nodiscard]] inline bool asked(const mem::Memory& m) noexcept {
    const auto menus = m.base() ? mem::ptr(m, m.base() + rva::Menus) : 0;
    uintptr_t vtable{};
    int32_t kind{}, answer{};
    if (!menus || !mem::get(m, menus, vtable) || vtable != m.base() + rva::MenusVtable ||
        !mem::get(m, menus + off::Kind, kind) || kind != kQuestion) return false;
    const auto windows = mem::ptr(m, menus + off::Windows);
    return windows && mem::get(m, windows + off::Answer, answer) && answer == -1;
}

// Whether the window counts. Nobody has seen that its mark goes when the mission ends under it (shot down, a retry, given
// up). Left standing, it would keep the D-pad's sides and the purge from everything after it.
class Stands {
    bool dead{};
public:
    [[nodiscard]] bool step(bool up, const scene::Reading& r) noexcept {
        dead = up && (dead || (r.known && (r.loading || r.mission.value_or(0) == scene::garage)));
        return up && !dead && !(r.known && (r.paused || !r.ap));    // under the pause menu the sticks are the menu's
    }
};

// A thumb as it is, before the levers, ARM TRACE or a gate have their say.
struct Thumb {
    XrVector2f at{};
    bool valid{};
};
// A Vive wand has no stick: a press on the left or the right side of its pad.
[[nodiscard]] inline Thumb thumb(XrVector2f stick, bool stickValid, controllers::PadZone& zone, const controllers::Pad& pad) {
    if (stickValid) return {stick, true};
    zone.update(pad, false);
    using Z = controllers::PadZone;
    return {{zone.at() == Z::Right ? 1.f : zone.at() == Z::Left ? -1.f : 0.f, 0.f}, pad.present};
}

// Which way the thumbs answer. An answer decides a story, so nothing that was on its way when the window came may give it:
// both thumbs have to rest first. Under ARM TRACE, and in the game's own view, the sticks fly the AC. There they have to rest longer, and the stroke to
// the side has to be one movement.
// The D-pad's left is also the first half of a purge. So an answer goes out in three parts: the weapons let go and the
// game has seen that, then the D-pad alone, then a moment without either. A weapon that was held stays off until its
// button has been let go, as after every other command of the cabin.
class Gate {
    bool open{}, ready{};
    bool stale[2]{true, true};   // not seen at rest since the window came, since its last answer, or since it was lost
    bool parked[2]{};            // has answered: does nothing else until it has been at rest
    int way{};
    bool sent{};                 // `way` is on the pad; before that only the weapons are off it
    bool spent{};                // a gamepad's D-pad was held to a side under the window, and still is
    uint64_t since{}, rested{}, left{}, chosen{}, tail{};
    static bool sideways(XrVector2f v) {return std::abs(v.x) > std::abs(v.y);}
    bool out() const noexcept {return way && sent;}
    static void disarm(XINPUT_GAMEPAD& pad) noexcept {
        pad.bLeftTrigger = pad.bRightTrigger = 0;
        pad.wButtons &= WORD(~(XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER));
    }
    void stop(uint64_t ms) {
        if (way) tail = ms + kLead;
        way = 0;
    }
public:
    static constexpr float kRest = .35f, kFar = .7f;
    // ms. kRead: a window that has only just come is not answered yet. kPress: the game takes the answer in one frame and
    // closes the window, which ends the press; without that it ends by itself.
    static constexpr uint64_t kRead = 500, kStill = 200, kStillFlying = 500, kStroke = 300, kLead = 50, kPress = 600;
    [[nodiscard]] bool asking() const noexcept {return open;}
    // No window, and nothing left of the last one: step() has nothing to do.
    [[nodiscard]] bool idle() const noexcept {return !open && !parked[0] && !parked[1] && !quiet() && !spent;}
    [[nodiscard]] int pressing() const noexcept {return out() ? way : 0;}     // -1 left, 1 right
    // The weapons of both hands have to be still.
    [[nodiscard]] bool quiet() const noexcept {return way || tail;}
    // Once per Present, with or without a window. `flying`: the sticks fly the AC.
    void step(bool asks, const Thumb (&thumbs)[2], bool flying, uint64_t ms) {
        bool ok[2], rest[2];
        for (int i = 0; i < 2; ++i) {
            const auto v = thumbs[i].at;
            ok[i] = thumbs[i].valid && std::abs(v.x) <= 1 && std::abs(v.y) <= 1;
            rest[i] = ok[i] && std::abs(v.x) <= kRest && std::abs(v.y) <= kRest;
            if (rest[i]) parked[i] = false;
        }
        if (ms >= tail) tail = 0;
        if (!asks) {
            // The left stick of a hand on its lever is the D-pad again: not with the stroke that is still held.
            if (open && !flying) for (int i = 0; i < 2; ++i) parked[i] = parked[i] || (ok[i] && !rest[i] && sideways(thumbs[i].at));
            stop(ms);
            open = ready = false;
            return;
        }
        if (!open) {
            open = true;
            since = ms;
            rested = left = 0;
            stale[0] = stale[1] = true;
        }
        for (int i = 0; i < 2; ++i) stale[i] = !rest[i] && (stale[i] || !ok[i]);
        if (way) {
            // The game sees every answer once, even when a picture hung for longer than the whole press.
            if (sent && ms - chosen >= kPress) stop(ms);
            else sent = sent || ms - chosen >= kLead;
        }
        // A controller that is switched off or out of sight does not hold the other one back.
        const bool still = (rest[0] || !ok[0]) && (rest[1] || !ok[1]);
        if (still) {
            left = 0;
            if (!rested) rested = ms;
            if (!way && ms - since >= kRead && ms - rested >= (flying ? kStillFlying : kStill)) ready = true;
            return;
        }
        rested = 0;
        if (!left) left = ms;
        if (flying && ms - left > kStroke) ready = false;
        int pick = 0, votes = 0;
        for (int i = 0; i < 2; ++i) {
            if (!ok[i]) continue;
            const auto v = thumbs[i].at;
            if (std::abs(v.y) >= kFar && !sideways(v)) ready = false;      // repair, scan, boost, or flying ahead
            if (stale[i] || std::abs(v.x) < kFar || !sideways(v)) continue;
            pick += v.x > 0 ? 1 : -1;
            ++votes;
        }
        if (!ready || !votes) return;
        ready = false;
        if (!pick) return;                                                 // one says left, the other right
        way = pick > 0 ? 1 : -1;
        sent = false;
        chosen = since = ms;
        for (int i = 0; i < 2; ++i) if (ok[i] && !rest[i]) parked[i] = stale[i] = true;
    }
    // What is left of the sticks for everything else. Without a window, before and after, nothing is taken away.
    void mask(Buttons (&b)[2], bool flying) const {
        for (int i = 0; i < 2; ++i) {
            const auto v = b[i].stick;
            if (parked[i] || (open && !flying && std::abs(v.x) > std::abs(v.y))) b[i].stick = {};
        }
    }
    // The same where the controllers are a gamepad: the menus, and a sortie seen in the game's own view. A side of its D-pad
    // that was held under the window does nothing after it: with a weapon the left would be a purge.
    void mask(XINPUT_GAMEPAD& pad) noexcept {
        constexpr WORD sides = XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT;
        spent = (pad.wButtons & sides) && (open || spent || parked[0] || parked[1]);
        if (spent && !open) {
            if (pad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) disarm(pad);
            pad.wButtons &= WORD(~sides);
        }
        if (parked[0]) pad.sThumbLX = pad.sThumbLY = 0;
        if (parked[1]) pad.sThumbRX = pad.sThumbRY = 0;
    }
    void noPad() noexcept {spent = false;}                                 // the levers have it: no such D-pad
    // The purge switches of the cabin hold the D-pad's left: under the window they would answer it.
    [[nodiscard]] AuxSwitches::Slot allowed(AuxSwitches::Slot event) const noexcept {
        return open && event >= AuxSwitches::LeftArm ? AuxSwitches::None : event;
    }
    // The answer, on the pad as it goes to the game. As long as the window stands the D-pad's sides are nobody else's.
    void put(XINPUT_GAMEPAD& pad) const noexcept {
        // A weapon that came with the left was a purge, not a shot.
        const bool purge = open && (pad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT);
        if (open) pad.wButtons &= WORD(~(XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT));
        if (purge || quiet()) disarm(pad);
        if (out()) pad.wButtons = WORD((pad.wButtons & ~(XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN)) |
                                       (way < 0 ? XINPUT_GAMEPAD_DPAD_LEFT : XINPUT_GAMEPAD_DPAD_RIGHT));
    }
};
} // namespace ac6::choice
