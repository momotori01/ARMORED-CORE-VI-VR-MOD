#pragma once
// "Disband the squad?" with the game's own window (the user's wish, 2026-12-27): NO is selected first, and the pad, the
// controllers in VR and the keyboard work in it as in every other question of the game.
//
// The game has menu functions that ask before they do something. "util/returnToGarage?msgID=n" (0x140D4FC90) shows text n
// with YES and NO, and on YES calls a function object of its own. When such a row is pressed the game builds a chain of
// jobs in fresh memory and hands it to the menu: { { window, call of YES }, a wait of 99 s for the way home }. Before the
// menu gets it, the function object of YES is exchanged for one of our own and the wait is set to 0. Nothing else is
// touched: no code of the game, no table of it. A chain that does not look exactly so is not used at all.
//
// Offsets from the constructors: chain 0x140D5B580, its push 0x140D5C9A0, call 0x140A610D0, what it holds 0x140A5DE50,
// wait 0x140D5A5E0 (all by reading, 1.09.0.0).
#include "ac6_mem.hpp"
#include <cstdint>

namespace ac6::coopask {
inline constexpr uint32_t kText = 120015;                      // a number of the question texts that every language has empty
inline constexpr uint32_t kStockText = 120050;                 // the game's own question of that function: the table is the right one
inline constexpr uint32_t kTexts = 204;                        // category
inline constexpr float kStockWait = 99.f;
namespace rva {
    constexpr uint32_t Chain = 0x390CF78;                      // vtables of the jobs
    constexpr uint32_t Call  = 0x3871858;
    constexpr uint32_t Wait  = 0x390CB60;
    constexpr uint32_t Holder = 0x3871AA8;                     // of the function object inside a Call
    constexpr uint32_t Yes   = 0x390C070;                      // of the one that leads home
}
namespace off {
    constexpr uint32_t Chain_Jobs = 0x18, Chain_Count = 0x60;  // job*[8], uint64
    constexpr uint32_t Call_Function = 0x48;                   // -> Holder
    constexpr uint32_t Holder_Function = 0x40;                 // -> the function object, which lies in the holder itself
    constexpr uint32_t Holder_Own = 0x08;
    constexpr uint32_t Wait_Seconds = 0x14;                    // float
}
struct Parts { uintptr_t yes{}, wait{}; unsigned calls{}, waits{}, strange{}; };
inline void look(const mem::Memory& m, uintptr_t job, Parts& p, int depth = 0) noexcept {
    uint64_t type{}, count{};
    if (!job) return;                                          // nothing is asked for before or after the window
    if (depth > 4 || !mem::get(m, job, type)) { ++p.strange; return; }
    if (type == m.base() + rva::Chain) {
        if (!mem::get(m, job + off::Chain_Count, count) || count > 8) { ++p.strange; return; }
        for (uint64_t i = 0; i < count; ++i) look(m, mem::ptr(m, job + off::Chain_Jobs + i * 8), p, depth + 1);
    } else if (type == m.base() + rva::Call) {
        const auto holder = mem::ptr(m, job + off::Call_Function), at = holder ? mem::ptr(m, holder + off::Holder_Function) : 0;
        uint64_t held{}, yes{};
        if (!at || at != holder + off::Holder_Own || !mem::get(m, holder, held) || held != m.base() + rva::Holder || !mem::get(m, at, yes)) { ++p.strange; return; }
        if (yes == m.base() + rva::Yes) { p.yes = at; ++p.calls; }
    } else if (type == m.base() + rva::Wait) {
        float s{};
        if (mem::get(m, job + off::Wait_Seconds, s) && s == kStockWait) { p.wait = job + off::Wait_Seconds; ++p.waits; }
    }
}
// Makes YES of the chain `job` call `ours`, the table of a function object without a state. False: nothing was changed.
[[nodiscard]] inline bool take(const mem::Memory& m, uintptr_t job, const void* ours) noexcept {
    Parts p;
    look(m, job, p);
    if (p.strange || p.calls != 1 || p.waits != 1) return false;
    if (!mem::put(m, p.wait, 0.f)) return false;
    if (mem::put(m, p.yes, reinterpret_cast<uint64_t>(ours))) return true;
    (void)mem::put(m, p.wait, kStockWait);
    return false;
}
}  // namespace ac6::coopask
