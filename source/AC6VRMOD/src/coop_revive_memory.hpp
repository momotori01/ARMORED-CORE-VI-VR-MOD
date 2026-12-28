#pragma once
// The local AC after a co-op restart (AC6仕様.txt, 2026-12-22 "復活"):
//  - AP comes back at half of the maximum. Repair kits are not touched: the
//    pilot keeps its own, and no kit is given or taken by the restart.
//  - While a co-op sortie runs, AP 0 has to become our shutdown instead of
//    the game's own destruction. That uses the NoDead bit of the TGA table
//    (1.06). It is not confirmed on 1.09, so it stays off (see kNoDeadVerified
//    and build/tmp/ws-cabin/memory-notes.md) until a live read checks it.
//
// Game thread only: call apply()/hold() from a hook that runs inside the
// game's character update for the local PlayerIns (mem::localPlayer). The
// present thread only queues requests. Unknown state = leave the game alone.
#include "ac6_mem.hpp"
#include <atomic>
#include <cstdint>
#include <optional>

namespace ac6::revive {
namespace off {
    // CSChrDataModule ([[PlayerIns+0x320]+0]). AP and max AP are confirmed on
    // 1.09 (docs/ac6_memory_map.md: 8900 / 8900 / 8900 in the garage).
    constexpr uint32_t Data_Hp        = 0x278;  // int
    constexpr uint32_t Data_BaseMaxHp = 0x27C;  // int
    constexpr uint32_t Data_MaxHp     = 0x280;  // int
    // TGA CT (1.06): "NoDead" = byte Data+0x384, bit 0. Unverified on 1.09.
    constexpr uint32_t Data_Flags     = 0x384;
    constexpr uint8_t  NoDeadBit      = 0x01;
}
// Flip only after a 1.09 live check: the bit stops the AC from being
// destroyed at AP 0 and nothing else in the byte changes meaning.
inline constexpr bool kNoDeadVerified = false;

struct Ap { int32_t now{}, max{}; };
// The data module of `chr`, with a plausible AP pair, else nullopt.
[[nodiscard]] inline std::optional<Ap> read(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto data = mem::module(m, chr, mem::off::Mod_Data);
    Ap a;
    if (!data || !mem::get(m, data + off::Data_Hp, a.now) || !mem::get(m, data + off::Data_MaxHp, a.max) ||
        a.max <= 0 || a.max > 100000000 || a.now > a.max || a.now < -a.max) return {};
    return a;
}
// AP after a restart: half of the maximum, rounded up.
[[nodiscard]] constexpr int32_t halfOf(int32_t max) noexcept { return max > 0 ? max - max / 2 : 0; }

// One AP restore per confirmed restart, keyed by its shutdown number.
class Restore {
public:
    enum class Result { Idle, Written, Kept, Waiting };
    // Present thread: the host confirmed this pilot's restart of `shutdown`.
    void request(uint64_t shutdown) noexcept {
        if (!shutdown) return;
        auto now = wanted.load(std::memory_order_relaxed);
        while (shutdown > now && !wanted.compare_exchange_weak(now, shutdown, std::memory_order_release)) {}
    }
    // Game thread, local player only. Waiting = AP not readable yet; tried
    // again on the next update. Kept = AP already at or above half (the game
    // or a repair kit got there first): never lower it.
    Result apply(const mem::Memory& m, uintptr_t chr) noexcept {
        const auto want = wanted.load(std::memory_order_acquire);
        if (want <= done) return Result::Idle;
        const auto ap = read(m, chr);
        if (!ap) return Result::Waiting;
        const auto target = halfOf(ap->max);
        const auto data = mem::module(m, chr, mem::off::Mod_Data);
        if (ap->now >= target) {
            done = want;
            return Result::Kept;
        }
        int32_t back{};
        if (!data || !mem::put(m, data + off::Data_Hp, target) || !mem::get(m, data + off::Data_Hp, back) ||
            back != target) return Result::Waiting;
        done = want;
        return Result::Written;
    }
    [[nodiscard]] uint64_t pending() const noexcept {
        const auto want = wanted.load(std::memory_order_acquire);
        return want > done ? want : 0;
    }
    // A new sortie: forget earlier shutdown numbers.
    void reset() noexcept { wanted.store(0, std::memory_order_relaxed); done = 0; }
private:
    std::atomic<uint64_t> wanted{0};
    uint64_t done{0};
};

// Keeps NoDead set while a co-op sortie runs, and puts the byte back when it
// ends. Only ever clears the bit it set itself.
class Survive {
public:
    // Game thread, local player. `coop` = a co-op sortie is live.
    // Returns true while the bit is held by us.
    bool hold(const mem::Memory& m, uintptr_t chr, bool coop, bool verified = kNoDeadVerified) noexcept {
        if (!verified) { owner = 0; return false; }
        const auto data = chr ? mem::module(m, chr, mem::off::Mod_Data) : 0;
        if (!coop || !data || (owner && owner != data)) {
            release(m);
            return false;
        }
        uint8_t flags{};
        if (!mem::get(m, data + off::Data_Flags, flags)) return false;
        if (!(flags & off::NoDeadBit)) {
            setBefore = false; // ours from now on, even if the game had it before and cleared it
            const uint8_t next = uint8_t(flags | off::NoDeadBit);
            if (!mem::put(m, data + off::Data_Flags, next)) return false;
        } else if (!owner) {
            setBefore = true; // already set by the game or another tool: never clear it
        }
        owner = data;
        return true;
    }
    void release(const mem::Memory& m) noexcept {
        if (owner && !setBefore) {
            uint8_t flags{};
            if (mem::get(m, owner + off::Data_Flags, flags) && (flags & off::NoDeadBit))
                (void)mem::put(m, owner + off::Data_Flags, uint8_t(flags & ~off::NoDeadBit));
        }
        owner = 0;
        setBefore = false;
    }
    [[nodiscard]] bool held() const noexcept { return owner != 0; }
private:
    uintptr_t owner{};
    bool setBefore{};
};
} // namespace ac6::revive
