#pragma once
// Less work on the presenting thread for the second eye, with the same picture (docs/performance.md, "the CPU's side";
// the thread's table). Two things, each with a variable of its own to compare in one run:
//
// AC6VR_SIGNAL_ONCE  The game's fence signals are held back until the second eye is on the queue (replay_stereo.cpp, HkSignal) and
//                    then sent one behind the other, with nothing between them. Of several for the same fence only the last one
//                    says anything then: the fence reaches the earlier values at the same moment. Each one not sent is one call
//                    into the kernel less. A signal with a LOWER value than the one before it for that fence is always sent.
// AC6VR_LIST_MISS    Every call on a command list asks whether the list has a copy for the second eye (ShadowOf). A thread
//                    remembered only the list that has one; for a list without one (the add-on's own lists at the present, the
//                    game's copy and compute lists) each call went to the shared table again, through its lock. Now "this list has
//                    none" is remembered too, for as long as no list at all has been given a copy since.
//
// Each: 0 off, 1 on (also when it is not set), 1a three seconds on and three off, to compare the times in one run.
#include <windows.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>
#include "light_level.hpp"

namespace ac6::lean {

[[nodiscard]] constexpr bool chosen(const light::Own& own, uint64_t milliseconds) noexcept {
    return (own.value < 0 || own.value == 1) && !(own.turns && milliseconds / 3000 % 2);
}
inline const light::Own& signalOwn() { static const light::Own v = light::own(L"AC6VR_SIGNAL_ONCE", 1); return v; }
inline const light::Own& missOwn() { static const light::Own v = light::own(L"AC6VR_LIST_MISS", 1); return v; }
[[nodiscard]] inline bool signalOnce(uint64_t milliseconds) { return chosen(signalOwn(), milliseconds); }

// ---- AC6VR_SIGNAL_ONCE ------------------------------------------------------------------------------------------------
// held: the signals in the order the game gave them, each with .q (queue), .f (fence) and .v (value). skip[i] is set where
// signal i need not be sent: the next signal for the same queue and fence carries a value at least as high. Returns how
// many are left to send. What stays keeps its order.
template <class Held>
inline size_t needless(const std::vector<Held>& held, std::vector<uint8_t>& skip) {
    struct Next { const void* q; const void* f; uint64_t v; };
    Next few[16];   // the fences seen so far, from the back; a frame has a handful
    size_t known = 0, left = held.size();
    skip.assign(held.size(), 0);
    for (size_t i = held.size(); i-- > 0;) {
        const void* const q = static_cast<const void*>(held[i].q);
        const void* const f = static_cast<const void*>(held[i].f);
        const uint64_t v = static_cast<uint64_t>(held[i].v);
        size_t k = 0;
        while (k < known && (few[k].q != q || few[k].f != f)) ++k;
        if (k < known) {
            if (few[k].v >= v) { skip[i] = 1; --left; }
            few[k].v = v;   // for the one before it, this is the next - sent or not
        } else if (known < std::size(few)) {
            few[known++] = {q, f, v};
        }   // else: more fences than fit - this one is sent, and nothing before it is left out on its account
    }
    return left;
}

// ---- AC6VR_LIST_MISS --------------------------------------------------------------------------------------------------
// Goes up each time a list is given a copy, under the table's lock, after the entry is in. Never 0.
inline std::atomic<uint64_t> listEpoch{1};
inline std::atomic<bool> listMissOn{true};
// Once a present.
inline void step(uint64_t milliseconds) { listMissOn.store(chosen(missOwn(), milliseconds), std::memory_order_relaxed); }
// A thread's memory "this list had no copy when the count stood at `seen`" still holds when `now` is the same count: a list
// gets a copy only together with a step of the count. `now` is read BEFORE the table would be asked.
[[nodiscard]] inline bool stillNone(bool sameList, bool hadNone, uint64_t seen, uint64_t now) noexcept {
    return sameList && hadNone && seen == now && listMissOn.load(std::memory_order_relaxed);
}

} // namespace ac6::lean
