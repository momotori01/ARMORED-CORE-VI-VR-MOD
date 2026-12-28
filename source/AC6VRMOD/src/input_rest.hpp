#pragma once
// The game's own pad, keyboard and mouse while the power of the cabin is off (REBOOT, PowerCut in cabin_emergency.hpp): the AC does
// nothing. Only what opens the menu of the game gets through, START and Escape: the way home stays open. What is held as the power
// comes on counts as let go of until it has been: a button, a trigger, a key, and a stick until it has been back in the middle.
// `all`: START and Escape rest as well. A tutorial window of the game waits unseen then, and either of them would close it. asked()
// says once that one of them was pressed meanwhile.
// One for each device, on the thread that reads it. menu_input.hpp asks them; nothing here looks at a clock.
#include <Windows.h>
#include <Xinput.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <utility>

namespace ac6::menuinput {
struct PadRest {
    // `p`: what the game is about to get. True: it is not what the player holds.
    bool step(XINPUT_GAMEPAD& p, bool rests, bool all = false) noexcept {
        const auto was = p;
        const bool start = p.wButtons & XINPUT_GAMEPAD_START;
        wants |= rests && all && start && !startWas;
        startWas = start;
        const auto out = [](SHORT v) { return v > 8000 || v < -8000; };
        const bool now[4]{p.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD, p.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD,
                          out(p.sThumbLX) || out(p.sThumbLY), out(p.sThumbRX) || out(p.sThumbRY)};
        if (rests) {
            const bool closed = all || (buttons & XINPUT_GAMEPAD_START);       // held since then: until it has been let go
            buttons = p.wButtons & (closed ? WORD(0xFFFF) : WORD(~XINPUT_GAMEPAD_START));
            for (int i = 0; i < 4; ++i) held[i] = now[i];
            p = {};
            p.wButtons = was.wButtons & XINPUT_GAMEPAD_START & WORD(~buttons);
        } else {
            buttons &= p.wButtons;
            p.wButtons &= WORD(~buttons);
            for (int i = 0; i < 4; ++i) held[i] &= now[i];
            if (held[0]) p.bLeftTrigger = 0;
            if (held[1]) p.bRightTrigger = 0;
            if (held[2]) p.sThumbLX = p.sThumbLY = 0;
            if (held[3]) p.sThumbRX = p.sThumbRY = 0;
        }
        return std::memcmp(&was, &p, sizeof p) != 0;
    }
    [[nodiscard]] bool asked() noexcept { return std::exchange(wants, false); }
private:
    WORD buttons{};
    bool held[4]{}, startWas{}, wants{};
};
struct KeyRest {
    static constexpr int kEscape = 0x01;                       // DIK_ESCAPE
    void step(BYTE (&k)[256], bool rests, bool all = false) noexcept {
        const bool escape = k[kEscape] & 0x80;
        wants |= rests && all && escape && !escapeWas;
        escapeWas = escape;
        for (int i = 0; i < 256; ++i) {
            const bool now = rests && (all || i != kEscape);
            held[i] = (k[i] & 0x80) && (now || held[i]);
            if (now || held[i]) k[i] = 0;
        }
    }
    [[nodiscard]] bool asked() noexcept { return std::exchange(wants, false); }
private:
    std::array<bool, 256> held{};
    bool escapeWas{}, wants{};
};
struct MouseRest {
    // 12 bytes of ways, then `n` buttons.
    void step(BYTE* m, int n, bool rests) noexcept {
        if (rests) std::memset(m, 0, 12);
        for (int i = 0; i < n && i < 8; ++i) {
            held[i] = (m[12 + i] & 0x80) && (rests || held[i]);
            if (rests || held[i]) m[12 + i] = 0;
        }
    }
private:
    bool held[8]{};
};
}  // namespace ac6::menuinput
