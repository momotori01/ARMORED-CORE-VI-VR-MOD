#pragma once
// While a page of this MOD stands over the pause menu, the pad, the keyboard and the mouse belong to the page: what the game reads is
// at rest. Without that the menu below would move, or close, with every key. pad.cpp asks for the pad, the hook in menu_keys.hpp for the rest.
// The game reads them on its own threads, the pages are worked at Present.
#include <Windows.h>
#include <Xinput.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include "input_rest.hpp"
#include <array>
#include <atomic>
#include <cstdint>

namespace ac6::menuinput {
enum Key : unsigned { Up = 1, Down = 2, Left = 4, Right = 8, Accept = 16, Back = 32 };
[[nodiscard]] constexpr unsigned of(const XINPUT_GAMEPAD& p) noexcept {
    constexpr SHORT kFar = 18000;
    const auto b = p.wButtons;
    const bool x = (p.sThumbLX < 0 ? -int(p.sThumbLX) : int(p.sThumbLX)) > (p.sThumbLY < 0 ? -int(p.sThumbLY) : int(p.sThumbLY));  // one way at a time
    return (b & XINPUT_GAMEPAD_DPAD_UP || (!x && p.sThumbLY > kFar) ? unsigned(Up) : 0u) | (b & XINPUT_GAMEPAD_DPAD_DOWN || (!x && p.sThumbLY < -kFar) ? unsigned(Down) : 0u) |
           (b & XINPUT_GAMEPAD_DPAD_LEFT || (x && p.sThumbLX < -kFar) ? unsigned(Left) : 0u) | (b & XINPUT_GAMEPAD_DPAD_RIGHT || (x && p.sThumbLX > kFar) ? unsigned(Right) : 0u) |
           (b & XINPUT_GAMEPAD_A ? unsigned(Accept) : 0u) | (b & XINPUT_GAMEPAD_B ? unsigned(Back) : 0u);
}
[[nodiscard]] inline unsigned of(const BYTE (&k)[256]) noexcept {
    const auto on = [&](int a, int b) { return ((k[a] | k[b]) & 0x80) != 0; };
    return (on(DIK_UP, DIK_W) ? unsigned(Up) : 0u) | (on(DIK_DOWN, DIK_S) ? unsigned(Down) : 0u) | (on(DIK_LEFT, DIK_A) ? unsigned(Left) : 0u) |
           (on(DIK_RIGHT, DIK_D) ? unsigned(Right) : 0u) | (on(DIK_RETURN, DIK_NUMPADENTER) ? unsigned(Accept) : 0u) | (on(DIK_ESCAPE, DIK_BACK) ? unsigned(Back) : 0u);
}

struct State {
    std::atomic<uint64_t> takenAt{};  // 0: the game has its input
    std::atomic<uint64_t> restAt{};   // the cabin has no power (input_rest.hpp)
    std::atomic<bool> restAll{}, menuAsked{};  // START and Escape rest as well, and one of them was pressed
    PadRest padRest;                  // under the lock of pad.cpp
    KeyRest keyRest;                  // these two where the game reads them
    MouseRest mouseRest;
    std::atomic<unsigned> pad{}, keys{};
    std::atomic<uint64_t> padAt{}, keysAt{};
    std::atomic<void (*)(BYTE*)> add{};   // one more key for the game, of its 256 (desktop_scan.hpp)
    std::atomic<void (*)(DWORD, void*)> hands{};  // the player of an unattended run (test_drive.hpp): the keys or the mouse, before all else
    std::array<std::atomic<uint64_t>, 4> down{};  // the 256 keys as the game read them last, at keysAt
    std::atomic<unsigned> mouse{};        // its buttons: 1 left, 2 right, 4 middle
    std::atomic<uint64_t> mouseAt{};
};
inline State& state() noexcept { static State s; return s; }
// Said again at every Present. When Present stops saying it, the game gets its input back.
inline void take(bool on) noexcept { state().takenAt.store(on ? GetTickCount64() : 0, std::memory_order_release); }
[[nodiscard]] inline bool taken() noexcept {
    const auto at = state().takenAt.load(std::memory_order_acquire);
    return at && GetTickCount64() < at + 1000;
}
// The AC gets nothing, but the menu can be opened. Said again at every Present, as take(). `all`: nor can the menu.
inline void rest(bool on, bool all = false) noexcept {
    auto& s = state();
    s.restAll.store(on && all, std::memory_order_relaxed);
    if (!(on && all)) s.menuAsked.store(false, std::memory_order_relaxed);
    s.restAt.store(on ? GetTickCount64() : 0, std::memory_order_release);
}
// Once for a press of START or Escape that the game was not given.
[[nodiscard]] inline bool menuAsked() noexcept { return state().menuAsked.exchange(false, std::memory_order_relaxed); }
[[nodiscard]] inline bool resting() noexcept {
    const auto at = state().restAt.load(std::memory_order_acquire);
    return at && GetTickCount64() < at + 1000;
}
// What the player holds now, whichever device it is on. A device the game does not read any more holds nothing.
[[nodiscard]] inline unsigned held(uint64_t now) noexcept {
    constexpr uint64_t fresh = 200;
    auto& s = state();
    const auto pad = s.padAt.load(), keys = s.keysAt.load();
    return (pad && now < pad + fresh ? s.pad.load() : 0u) | (keys && now < keys + fresh ? s.keys.load() : 0u);
}
// One key by its DirectInput code, or the buttons of the mouse, as the game itself has them now.
[[nodiscard]] inline bool key(int code, uint64_t now) noexcept {
    const auto& s = state();
    const auto at = s.keysAt.load();
    return code > 0 && code < 256 && at && now < at + 200 && (s.down[size_t(code) / 64].load(std::memory_order_relaxed) >> (code % 64) & 1);
}
[[nodiscard]] inline unsigned mouse(uint64_t now) noexcept {
    const auto at = state().mouseAt.load();
    return at && now < at + 200 ? state().mouse.load() : 0u;
}
// What the game has just read of the keyboard (256 bytes) or the mouse (12 bytes of ways, then the buttons).
inline void seen(DWORD size, const void* data, uint64_t now) noexcept {
    auto& s = state();
    const auto* b = static_cast<const BYTE*>(data);
    if (size == 256) {
        for (size_t w = 0; w < 4; ++w) {
            uint64_t bits = 0;
            for (size_t i = 0; i < 64; ++i) bits |= uint64_t(b[w * 64 + i] >> 7) << i;
            s.down[w].store(bits, std::memory_order_relaxed);
        }
        s.keys.store(of(*static_cast<const BYTE(*)[256]>(data)), std::memory_order_relaxed);
        s.keysAt.store(now, std::memory_order_relaxed);
    } else if (size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2)) {
        s.mouse.store(unsigned(b[12] >> 7) | unsigned(b[13] >> 7) << 1 | unsigned(b[14] >> 7) << 2, std::memory_order_relaxed);
        s.mouseAt.store(now, std::memory_order_relaxed);
    }
}
// The hook of menu_keys.hpp, with what the game is about to get of the keyboard or the mouse.
inline void calm(DWORD size, void* data) noexcept {
    auto& s = state();
    const bool rests = resting(), all = s.restAll.load(std::memory_order_relaxed);
    if (size == 256) {
        s.keyRest.step(*static_cast<BYTE(*)[256]>(data), rests, all);
        if (s.keyRest.asked()) s.menuAsked.store(true, std::memory_order_relaxed);
    }
    else if (size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2)) s.mouseRest.step(static_cast<BYTE*>(data), int(size) - 12, rests);
}
// pad.cpp, with what the game is about to get. True: `p` is not what the player holds.
inline bool pad(XINPUT_GAMEPAD& p) noexcept {
    auto& s = state();
    s.pad.store(of(p), std::memory_order_relaxed);
    s.padAt.store(GetTickCount64(), std::memory_order_relaxed);
    const bool rested = s.padRest.step(p, resting(), s.restAll.load(std::memory_order_relaxed));
    if (s.padRest.asked()) s.menuAsked.store(true, std::memory_order_relaxed);
    if (!taken()) return rested;
    p = {};
    return true;
}
}  // namespace ac6::menuinput
