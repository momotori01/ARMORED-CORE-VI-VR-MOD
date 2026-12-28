#pragma once
// The pause menu of a mission, and a window in which the game explains itself, without the pause, while friends are in the same
// mission (AC6 1.09.0.0).
// Evidence: docs/coop_game_link.md chapter 6b.
//
// CSMenuMan holds one byte per kind of window from +0x30 on. The game stops the world while exe+0xCD22E0 says so, and
// that function says "no" at once while the window 0x52 is there. So its bit is set here for as long as the pause
// menu (0x40) stands, and only by us. The menu itself stays as it is. Nothing of the executable is changed.
// The windows that explain (0x53, 0x61) do not open then (coop_guide_windows.hpp). One that was open before is treated like the menu.
//
// START closes that menu only while 0x52 is not there (exe+0xD82590 asks exe+0xCD0920; the button for "back" does not
// ask). So the bit goes for a moment whenever START goes down, see startDown().
#include "ac6_scene.hpp"
#include <atomic>
#include <chrono>
#include <intrin.h>

namespace ac6::cooppause {
namespace off {
    constexpr uint32_t Menu_Windows = 0x30;
    constexpr uint32_t Pause = Menu_Windows + 0x40, Runs = Menu_Windows + 0x52;
    constexpr uint32_t Guide = Menu_Windows + 0x53, Guide2 = Menu_Windows + 0x61;
}
// One instruction in the running game, which may change the other bits of this byte at any moment. Without C++ objects,
// so that MSVC accepts __try.
inline bool guardedBit(volatile char* at, bool on) noexcept {
    __try {
        if (on) _InterlockedOr8(at, 1); else _InterlockedAnd8(at, char(~1));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool mark(const mem::Memory& m, uintptr_t at, uint8_t was, bool on) noexcept {
    if (&m == &mem::process()) return guardedBit(reinterpret_cast<volatile char*>(at), on);
    return mem::put(m, at, uint8_t(on ? was | 1 : was & ~1));
}
[[nodiscard]] inline uint64_t ticks() noexcept {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
[[nodiscard]] inline uintptr_t menuOf(const mem::Memory& m) noexcept {
    const auto menu = mem::ptr(m, m.base() + scene::rva::Menu);
    uintptr_t vtable{};
    return menu && mem::get(m, menu, vtable) && vtable == m.base() + scene::rva::MenuVtable ? menu : 0;
}
// The bit that is ours now, 0 = none, and until when it stays away.
struct Yield { std::atomic<uintptr_t> bit{}; std::atomic<uint64_t> until{}; };
inline Yield& yielding() noexcept { static Yield y; return y; }
inline constexpr uint64_t kYieldMs = 100;
// The game's thread, when it reads a START that was not down in its poll before. Its menus have their turn after that, in
// the same frame. Where START closes nothing (a page further in) the world stands for these few frames. Takes no lock.
inline void startDown(const mem::Memory& m, uint64_t now) noexcept {
    auto& y = yielding();
    const auto at = y.bit.load(std::memory_order_acquire);
    if (!at || at != menuOf(m) + off::Runs) return;
    y.until.store(now + kYieldMs, std::memory_order_release);     // first: step() must not put it back in between
    uint8_t was{};
    if (mem::get(m, at, was)) (void)mark(m, at, was, false);
}
// Present thread, once per frame.
class WorldRuns {
public:
    // `friends`: somebody else is in this mission. True while the menu stands and the world goes on.
    bool step(const mem::Memory& m, bool friends, uint64_t now = ticks()) noexcept {
        const auto menu = menuOf(m);
        uint8_t pause{}, runs{}, guide{}, guide2{};
        const bool known = menu && mem::get(m, menu + off::Pause, pause) && mem::get(m, menu + off::Runs, runs) &&
                           mem::get(m, menu + off::Guide, guide) && mem::get(m, menu + off::Guide2, guide2);
        if (menu != held && held) { held = 0; ours = false; yielding().bit.store(0, std::memory_order_release); }   // another menu: the old one is gone with its byte
        if (!known) return false;
        if (!friends || !((pause | guide | guide2) & 1)) {
            yielding().bit.store(0, std::memory_order_release);
            if (ours) (void)mark(m, menu + off::Runs, runs, false);
            ours = foreign = false;
            held = 0;
            return false;
        }
        if (!ours) {
            foreign = foreign || (runs & 1);                          // the game's own window: not ours to touch
            if (foreign) return false;
        }
        // `until` is read after `runs`: a bit that startDown() has just taken away is not put back at once.
        if (!(runs & 1) && (!ours || now >= yielding().until.load(std::memory_order_acquire)) && !mark(m, menu + off::Runs, runs, true)) return false;
        ours = true;
        held = menu;
        yielding().bit.store(menu + off::Runs, std::memory_order_release);
        return true;
    }
    [[nodiscard]] bool holding() const noexcept { return ours; }
private:
    uintptr_t held{};
    bool ours{}, foreign{};
};
}  // namespace ac6::cooppause
