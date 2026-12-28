#pragma once
// A shut-down AC plays the game's own shot-down motions (ac6_downed.hpp), and these carry a mark: "destroyed from here
// on" (event of type 0, number 12). It stands at 2.17 s of 10000 and 10010, at .43 s of the landing 10103, and at the very start
// of the loops. There the game writes AP 0 itself (exe+0x738AA0, exe+0x74BE10) and does not ask for the NoDead bit, so
// that a pilot could not be brought back 2 s after the shutdown.
// Every AC hands its marks to an object of its own ([[module table+0x18]+0x18], [+0x10] = the AC). As Puppet does with
// the controller, that object gets a copy of its table here. Both entries need a filter: the first would discard
// the hand weapons on the first frame of a wreck, the second would destroy the AC. The game's code stays as it is. AC6 1.09.0.0; docs/coop_game_link.md chapter 6.
//
// The same place hides the AC from the enemies. They leave out who is destroyed, which a shut-down AC here is not, and
// who carries the game's own "no target" bit (state+0x18 bit 11, exe+0x73FF30). That one is set by a mark, too (type 0,
// number 49), and it is taken back at the start of every motion update, before the marks: written from anywhere else it
// is gone before an enemy looks. So our entry hands the game its own mark 49 with every mark that comes. All motions of an
// AC have one of some kind from their begin to their end.
// It does so for a quarter of a second after each hold() that asked for it. Nobody has to take it back: whatever ends the
// updates (the sortie, a load, the room, the line, this add-on), the enemies see the AC again from its next motion on.
// "No target" that the game has set by itself, for an event, is not touched: it comes past here as it is.
#include "ac6_mem.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace ac6::coopdown {
class DeathMark {
public:
    static constexpr uint32_t kTable = 0x37ED7F0;              // the table of that object
    static constexpr uint32_t Mod_TimeAct = 0x18, TimeAct_Marks = 0x18, Marks_Owner = 0x10;
    struct Mark {                                              // what the game hands over: exe+0x7832B0
        int32_t type;
        int32_t unused;
        const int32_t* data;                                   // type 0: its number first
        uint64_t unused2{};
        uint8_t flag{}, unused3{};
        uint16_t version{};                                    // below 0x19 type 0 has no condition behind its number
        const float* span{};
    };
    using Take = void (*)(void* self, const Mark* mark);
    static constexpr int kGeneral = 3;                         // the entry that takes marks of type 0
    static constexpr int kSpecial = 2;                         // the one before it gets the same marks: exe+0x7832E0
    static constexpr int32_t kNoTarget = 49;                   // taken there
    static constexpr uint64_t kHidden = 250;                   // ms, by one hold(). It comes before the marks of the same update
    static uint64_t ticks() noexcept { return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }
    static inline std::atomic<uint64_t (*)()> clock{&ticks};   // the tests have another one
    static constexpr int32_t kDestroyed = 12, kDestroyedToo = 47;  // both end in exe+0x74BE10

    // a00.tae (all four leg families): both hands get this event in the destruction motions, including the
    // loops and the airborne set. It is independent of AP. The ordinary pilot's purge takes a different route.
    static constexpr int32_t kDropOnDestruction = 728;

    // The game's thread, every update in which the AC must not be destroyed. False: this AC has no such object, or
    // another one than expected; nothing was changed then, and its shot-down motions would destroy it.
    // `unseen`: the enemies do not choose it, and who has chosen it lets go, from its next motion update on.
    bool hold(const mem::Memory& m, uintptr_t chr, bool unseen = false) noexcept {
        const auto to = marks(m, chr);
        uint64_t type{};
        at = 0;
        if (!to || !mem::get(m, to, type)) return false;
        const auto stock = uint64_t(m.base() + kTable), ours = uint64_t(reinterpret_cast<uintptr_t>(table().data() + 1));
        if (type != ours) {
            if (type != stock) return false;
            if (!game().load(std::memory_order_acquire)) {
                auto& t = table();
                if (!m.read(uintptr_t(stock) - 8, t.data(), sizeof(Table))) return false;
                const auto was = reinterpret_cast<Take>(uintptr_t(t[1 + kGeneral])), first = reinterpret_cast<Take>(uintptr_t(t[1 + kSpecial]));
                if (!was || !first) return false;
                special().store(first, std::memory_order_relaxed);
                t[1 + kSpecial] = uint64_t(reinterpret_cast<uintptr_t>(&takeSpecial));
                t[1 + kGeneral] = uint64_t(reinterpret_cast<uintptr_t>(&take));
                game().store(was, std::memory_order_release);
            }
            if (!mem::put(m, to, ours)) return false;
        }
        at = to;
        hide(to, unseen ? clock.load(std::memory_order_relaxed)() + kHidden : 0);
        return true;
    }
    // While the AC exists: the game's own table again, so that it can be destroyed.
    void release(const mem::Memory& m) noexcept {
        uint64_t type{};
        if (at) hide(at, 0);
        if (at && mem::get(m, at, type) && type == uint64_t(reinterpret_cast<uintptr_t>(table().data() + 1)))
            (void)mem::put(m, at, uint64_t(m.base() + kTable));
        at = 0;
    }
private:
    // One for all ACs, and never freed: an AC that goes with its map is taken down through it.
    using Table = std::array<uint64_t, 8>;
    static Table& table() noexcept { alignas(16) static Table t{}; return t; }
    static std::atomic<Take>& game() noexcept { static std::atomic<Take> f{}; return f; }
    static std::atomic<Take>& special() noexcept { static std::atomic<Take> f{}; return f; }
    // Who is hidden, and until when. Four pilots at most. The marks may come on another thread than hold(). Two of them that
    // take the same free place in the same moment: one is hidden an update later.
    struct Hidden { std::atomic<uintptr_t> who{}; std::atomic<uint64_t> until{}; };
    static std::array<Hidden, 8>& hiding() noexcept { static std::array<Hidden, 8> h{}; return h; }
    static void hide(uintptr_t who, uint64_t until) noexcept {
        for (auto& h : hiding()) if (h.who.load(std::memory_order_acquire) == who) { h.until.store(until, std::memory_order_release); return; }
        if (!until) return;
        const auto now = clock.load(std::memory_order_relaxed)();
        for (auto& h : hiding()) {
            if (h.until.load(std::memory_order_acquire) > now) continue;
            h.until.store(0, std::memory_order_release);
            h.who.store(who, std::memory_order_release);
            h.until.store(until, std::memory_order_release);
            return;
        }
    }
    static bool hidden(uintptr_t who) noexcept {
        for (const auto& h : hiding())
            if (h.who.load(std::memory_order_acquire) == who) return clock.load(std::memory_order_relaxed)() < h.until.load(std::memory_order_acquire);
        return false;
    }
    static uintptr_t marks(const mem::Memory& m, uintptr_t chr) noexcept {
        const auto player = mem::module(m, chr, Mod_TimeAct);
        const auto to = player ? mem::ptr(m, player + TimeAct_Marks) : 0;
        return to && mem::ptr(m, to + Marks_Owner) == chr ? to : 0;
    }
    // Only the co-op ACs held by DeathMark use this table. Suppress the original drop, never recreate
    // equipment on restart: ammo, bay selection and anything the pilot already purged must stay as they were.
    static void takeSpecial(void* self, const Mark* mark) {
        if (mark->type == kDropOnDestruction) return;
        special().load(std::memory_order_acquire)(self, mark);
    }
    static void take(void* self, const Mark* mark) {
        if (hidden(reinterpret_cast<uintptr_t>(self))) {
            static constexpr int32_t number[4]{kNoTarget};
            const Mark none{0, 0, number};
            special().load(std::memory_order_relaxed)(self, &none);
        }
        if (mark->type == 0 && mark->data && (*mark->data == kDestroyed || *mark->data == kDestroyedToo)) return;
        game().load(std::memory_order_acquire)(self, mark);
    }
    uintptr_t at{};
};
}  // namespace ac6::coopdown
