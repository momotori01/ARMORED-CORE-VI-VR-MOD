#pragma once
// The sticks of the cabin for a player with keyboard and mouse: the keys as the pad they stand for, and the turning of the
// AC as the right stick. Only for the picture: nothing of it reaches the game (AUTO SCAN: desktop_scan.hpp).
//
// The game's own table of keys, CSPcKeyConfig: [game+0x4E03728]+0x0C, 84 actions of five numbers: pad, key, -, mouse, -
// (docs/ac6_memory_map.md). A key is its place in the game's list of DirectInput codes + 0x45 (keyCode() below), a mouse button
// 1 right, 2 left, 8 middle: the right one fires the right arm, and goes back in the menus. Read once a second, so a new
// assignment counts; what cannot be read or makes no sense is no key.
#include <windows.h>
#include <Xinput.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include "controls.hpp"
#include "menu_input.hpp"

namespace ac6::desktop {
struct KeyAction { int action; WORD button; int8_t x, y; };      // a button of the pad, or the left stick
inline constexpr std::array<KeyAction, 14> keyActions{{
    {0, 0, 0, 1}, {1, 0, 0, -1}, {2, 0, -1, 0}, {3, 0, 1, 0},
    {4, XINPUT_GAMEPAD_A, 0, 0}, {15, XINPUT_GAMEPAD_X, 0, 0}, {17, XINPUT_GAMEPAD_B, 0, 0}, {80, XINPUT_GAMEPAD_LEFT_THUMB, 0, 0},
    {9, XINPUT_GAMEPAD_RIGHT_THUMB, 0, 0}, {18, XINPUT_GAMEPAD_DPAD_UP, 0, 0}, {79, XINPUT_GAMEPAD_DPAD_DOWN, 0, 0},
    {76, XINPUT_GAMEPAD_LEFT_SHOULDER, 0, 0}, {77, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0}, {83, XINPUT_GAMEPAD_DPAD_LEFT, 0, 0}}};
inline constexpr int keyTableActions = 84, rightTrigger = 14, leftTrigger = 16, scanAction = 79;
using KeyTable = std::array<std::array<int32_t, 5>, keyTableActions>;

// The DirectInput code of a key in that table, 0 when it is none. The game counts through its own list of the codes (1.09,
// 0x4D8641C in the file of the program): up to 0x53 without a gap, then only those that keyboards have. An arrow is not its code.
[[nodiscard]] constexpr int keyCode(int number) {
    constexpr uint8_t rest[]{0x56, 0x57, 0x58, 0x64, 0x65, 0x66, 0x70, 0x73, 0x79, 0x7B, 0x7D, 0x7E, 0x8D, 0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96,
                             0x97, 0x99, 0x9C, 0x9D, 0xA0, 0xA1, 0xA2, 0xA4, 0xAE, 0xB0, 0xB2, 0xB3, 0xB5, 0xB7, 0xB8, 0xC5, 0xC7, 0xC8, 0xC9, 0xCB,
                             0xCD, 0xCF, 0xD0, 0xD1, 0xD2, 0xD3, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0xE3, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED};
    const int place = number > 0x45 && number < 0x145 ? number - 0x45 : 0;
    return place <= 0x53 ? place : place - 0x54 < int(std::size(rest)) ? rest[place - 0x54] : 0;
}

// `down(key, mouse)`: whether the key with this DirectInput code (0: none) or this mouse button is down.
template <class Down> [[nodiscard]] XINPUT_GAMEPAD keyPad(const KeyTable& table, Down down) {
    XINPUT_GAMEPAD p{};
    const auto on = [&](int action) {
        const auto& e = table[size_t(action)];
        const int key = keyCode(e[1]), mouse = e[3] == 1 || e[3] == 2 || e[3] == 8 ? e[3] : 0;
        return (key || mouse) && down(key, mouse);
    };
    int x = 0, y = 0;
    for (const auto& a : keyActions) {
        if (a.action < 0 || !on(a.action)) continue;
        x += a.x;
        y += a.y;
        p.wButtons |= a.button;
    }
    const float n = x && y ? .70710678f : 1.f;
    p.sThumbLX = SHORT(std::clamp(x, -1, 1) * n * 32767.f);
    p.sThumbLY = SHORT(std::clamp(y, -1, 1) * n * 32767.f);
    p.bLeftTrigger = on(leftTrigger) ? 255 : 0;
    p.bRightTrigger = on(rightTrigger) ? 255 : 0;
    return p;
}

// The way the aim turns as a stick: full at 100 degrees a second (what the game's own stick does), smoothed over 0.08 s.
class TurnStick {
public:
    [[nodiscard]] XrVector2f step(Vec aim, float dt) {
        const float n = std::sqrt(dot(aim, aim));
        if (!(n > .5f) || !(dt > 0 && dt < .2f)) { *this = {}; return {}; }
        const float yaw = std::atan2(aim.x, aim.z), pitch = std::asin(std::clamp(aim.y / n, -1.f, 1.f));
        if (known) {
            constexpr float full = 1.745f;
            const XrVector2f to{std::clamp(std::remainder(yaw - last.x, 6.2831853f) / dt / full, -1.f, 1.f),
                                std::clamp((pitch - last.y) / dt / full, -1.f, 1.f)};
            const float part = 1 - std::exp(-dt / .08f);
            now.x += (to.x - now.x) * part;
            now.y += (to.y - now.y) * part;
        }
        last = {yaw, pitch};
        known = true;
        const float size = std::sqrt(now.x * now.x + now.y * now.y);
        return size < .04f ? XrVector2f{} : size > 1 ? XrVector2f{now.x / size, now.y / size} : now;
    }
private:
    XrVector2f last{}, now{};
    bool known{};
};

// The table of the running game. Present only.
[[nodiscard]] inline const KeyTable& keyTable() {
    static KeyTable table{};
    static ULONGLONG next = 0;
    if (const auto t = GetTickCount64(); t >= next) {
        next = t + 1000;
        const auto game = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
        uintptr_t at = 0;
        SIZE_T got = 0;
        KeyTable fresh{};
        const auto self = GetCurrentProcess();
        if (ReadProcessMemory(self, game + 0x4E03728, &at, sizeof(at), &got) && got == sizeof(at) && at &&
            ReadProcessMemory(self, reinterpret_cast<const void*>(at + 0x0C), &fresh, sizeof(fresh), &got) && got == sizeof(fresh)) table = fresh;
        else table = {};
    }
    return table;
}
// The key (DirectInput) that scans, -1 when none does.
[[nodiscard]] constexpr int scanKey(const KeyTable& table) {
    const int key = keyCode(table[scanAction][1]);
    return key ? key : -1;
}

// D-pad down is what is added to a pad (scan_pad.hpp): not for a player who has something else on it.
[[nodiscard]] constexpr bool scanPad(const KeyTable& table) { return !table[scanAction][0] || table[scanAction][0] == 2001; }

// As the game itself reads them (menu_keys.hpp), so a key is the same key in the hand and in the game. While another window is in
// front the game reads none.
[[nodiscard]] inline XINPUT_GAMEPAD keysSeen() {
    const auto now = GetTickCount64();
    return keyPad(keyTable(), [now, buttons = menuinput::mouse(now)](int key, int mouse) {
        return menuinput::key(key, now) || (buttons & (mouse == 1 ? 2u : mouse == 2 ? 1u : mouse == 8 ? 4u : 0u));
    });
}
}  // namespace ac6::desktop
