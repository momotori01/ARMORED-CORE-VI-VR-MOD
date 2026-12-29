#pragma once
// Hits between the pilots of a squad, and the lock on one of them (BACKLOG 55), on the running game (AC6 1.09.0.0).
// docs/coop_game_link.md chapter 4. No code of the game is changed.
//
//   Teams     the friends' ACs get three team numbers of their own, which the game has room for and never uses. The game
//             asks two tables: one for "does an attack of A hurt B", one for "is B an opponent of A" (the lock, the
//             seekers, the AI). Against everybody else a friend counts as the own pilot does. An attack always hurts a
//             friend; an opponent is one only while the switch of that shooter is on.
//   Shell     what the AC of a friend does with a hit in this world: the sparks, as the game shows a hit that another PC
//             has to judge, and a local sound for a kick. Its owner's PC decides, from what that pilot sees there.
//   Seekers   missiles under way stop to follow, the way the game itself ends it, once their shooter may not lock that AC.
//
// All of it on the game's thread. Values are looked at before they are changed; what does not fit is left alone, and the
// friends are then simply the own team, as before.
//
// The two tables are data of the program itself (.data, which it may write). mem::ProcessMemory writes nothing there, for
// good reasons, so Teams gets a memory of its own that writes the cells of these tables and nothing else (GameTables).
#include "coop_foes_native.hpp"
#include "coop_hit_entry.hpp"
#include <atomic>
#include <cstring>

namespace ac6::coopfire {
namespace rva {
    constexpr uint32_t Attack     = 0x4CB0DA0;       // {relation*}[34][34], [attacker][target]
    constexpr uint32_t Opponent   = 0x4CB31C0;       // the same shape
    constexpr uint32_t Friend     = 0x4CB0D80;       // the four relations
    constexpr uint32_t Enemy      = 0x4CB0D88;
    constexpr uint32_t Both       = 0x4CB0D90;
    constexpr uint32_t Nothing    = 0x4CB0D98;
    constexpr uint32_t DamageVt   = 0x3816528;       // the module that takes the hits of an AC (CSChr..., Mod_Damage)
    constexpr uint32_t Receive    = 0x08889C0;       // its entry 7: (module*, attacker*, hit*)
    constexpr uint32_t Glance     = 0x0872BD0;       // (module*, attacker*, hit*): what is shown of a hit that is judged elsewhere
    constexpr uint32_t BulletMan  = 0x4E09A00;       // -> the bullets
    constexpr uint32_t Homes      = 0x0699AE0;       // does a bullet still steer: byte +0x22C bit 3
}
namespace off {
    constexpr uint32_t Mod_Damage    = 0x0A0;        // slot of the module table; strain and stagger are in it, too
    constexpr uint32_t Shoot_Target  = 0xC80;        // handle, inside mem::off::Mod_Shoot: what the next shots seek
    constexpr uint32_t Man_First     = 0x008;        // the bullets under way
    constexpr uint32_t Bullet_Next   = 0x128;
    constexpr uint32_t Bullet_Flags  = 0x22C;        // bit 0 in use, bit 3 steers
    constexpr uint32_t Bullet_Owner  = 0xCE0;        // handle
    constexpr uint32_t Bullet_Target = 0x1558;       // handle
    constexpr uint32_t Hit_Attack  = 0x068;        // AtkParam row, int32
    constexpr uint32_t Hit_Kind      = 0x17D;        // inside a hit; bit 3: not for the tables of the teams
    constexpr uint32_t Hit_Direct    = 0x288;        // byte; not 0: straight to the damage
}
using coopfoes::Team;

class Teams {
public:
    static constexpr size_t kSide = 34, kGame = 15, kMates = 3;  // the game uses the first 15
    [[nodiscard]] static constexpr Team of(size_t mate) noexcept { return Team(kGame + mate); }
    // One cell of the two tables, and one of the four relations in it: all that is ever written there.
    [[nodiscard]] static bool cell(uintptr_t base, uintptr_t address, const void* in, size_t size) noexcept {
        constexpr size_t bytes = kSide * kSide * 8;
        const auto of = [&](uint32_t table) { return address >= base + table && address - base - table < bytes && !((address - base - table) & 7); };
        uint64_t v{};
        if (!base || size != 8 || !(of(rva::Attack) || of(rva::Opponent))) return false;
        std::memcpy(&v, in, 8);
        return v == base + rva::Friend || v == base + rva::Enemy || v == base + rva::Both || v == base + rva::Nothing;
    }
    // Once per run of the game. False: this copy does not look like the one this was made for. `m` here and in open():
    // GameTables, or its like in a test.
    bool install(const mem::Memory& m) {
        if (state != State::New) return state == State::In;
        state = State::Refused;
        for (auto* t : {&attack, &opponent}) if (!look(m, *t)) return false;
        const auto same = [&](Grid& g) {                         // as the own pilot, against everybody of the game
            for (size_t i = 0; i < kMates; ++i) for (size_t k = 0; k < kGame; ++k) {
                g.cell[at(kGame + i, k)] = g.cell[at(1, k)];
                g.cell[at(k, kGame + i)] = g.cell[at(k, 1)];
            }
        };
        same(attack);
        same(opponent);
        const auto foe = uint64_t(m.base() + rva::Enemy), ally = uint64_t(m.base() + rva::Friend);
        for (size_t i = 0; i < kMates; ++i) {
            const auto t = kGame + i;
            for (const size_t pilot : {1, 2}) {
                attack.cell[at(t, pilot)] = attack.cell[at(pilot, t)] = foe;
                opponent.cell[at(t, pilot)] = opponent.cell[at(pilot, t)] = ally;
            }
            for (size_t k = kGame; k < kGame + kMates; ++k) {
                attack.cell[at(t, k)] = k == t ? ally : foe;
                opponent.cell[at(t, k)] = ally;
            }
        }
        if (!write(m, attack) || !write(m, opponent)) { undo(m); return false; }
        state = State::In;
        return true;
    }
    [[nodiscard]] bool installed() const noexcept { return state == State::In; }
    // Who may lock whom from now on: `mine` the own pilot that friend, `theirs` that friend the own pilot and the others.
    void open(const mem::Memory& m, size_t mate, bool mine, bool theirs) noexcept {
        if (!installed() || mate >= kMates) return;
        const auto t = kGame + mate;
        for (const size_t pilot : {1, 2}) {
            set(m, at(pilot, t), mine);
            set(m, at(t, pilot), theirs);
        }
        for (size_t k = kGame; k < kGame + kMates; ++k) if (k != t) set(m, at(t, k), theirs);
    }
private:
    struct Grid { uint32_t rva; std::vector<uint64_t> cell{}, was{}; };
    enum class State { New, In, Refused } state{State::New};
    Grid attack{rva::Attack}, opponent{rva::Opponent};

    [[nodiscard]] static constexpr size_t at(size_t a, size_t b) noexcept { return a * kSide + b; }
    [[nodiscard]] static bool ours(size_t cell) noexcept {
        const auto a = cell / kSide, b = cell % kSide;
        const auto in = [](size_t t) { return t >= kGame && t < kGame + kMates; };
        return in(a) || in(b);
    }
    [[nodiscard]] static bool look(const mem::Memory& m, Grid& g) {
        const uint64_t base = m.base(), none = base + rva::Nothing;
        g.was.assign(kSide * kSide, 0);
        if (!m.read(base + g.rva, g.was.data(), g.was.size() * 8)) return false;
        for (size_t c = 0; c < g.was.size(); ++c) {
            const auto v = g.was[c];
            if (v != base + rva::Friend && v != base + rva::Enemy && v != base + rva::Both && v != none) return false;
            if ((c / kSide >= kGame || c % kSide >= kGame) && v != none) return false;   // somebody uses them after all
        }
        if (g.was[at(1, 1)] != base + rva::Friend || g.was[at(1, 5)] != base + rva::Enemy || g.was[at(5, 1)] != base + rva::Enemy) return false;
        g.cell = g.was;
        return true;
    }
    [[nodiscard]] static bool write(const mem::Memory& m, const Grid& g) {
        for (size_t c = 0; c < g.cell.size(); ++c) {
            uint64_t now{};
            if (ours(c) && g.cell[c] != g.was[c] &&
                (!mem::put(m, m.base() + g.rva + c * 8, g.cell[c]) || !mem::get(m, m.base() + g.rva + c * 8, now) || now != g.cell[c])) return false;
        }
        return true;
    }
    void undo(const mem::Memory& m) noexcept {
        for (const auto* g : {&attack, &opponent}) for (size_t c = 0; c < g->was.size(); ++c)
            if (ours(c)) (void)mem::put(m, m.base() + g->rva + c * 8, g->was[c]);
    }
    void set(const mem::Memory& m, size_t c, bool foe) noexcept {
        const uint64_t want = m.base() + (foe ? rva::Enemy : rva::Friend);
        if (opponent.cell[c] != want && mem::put(m, m.base() + rva::Opponent + c * 8, want)) opponent.cell[c] = want;
    }
};

#ifndef AC6_MEM_NO_WINDOWS
// The running game for Teams: reads everything, writes the cells of the two tables.
struct GameTables final : mem::Memory {
    bool read(uintptr_t address, void* out, size_t size) const noexcept override { return mem::process().read(address, out, size); }
    bool write(uintptr_t address, const void* in, size_t size) const noexcept override {
        return Teams::cell(base(), address, in, size) && mem::detail::guardedCopy(reinterpret_cast<void*>(address), in, size);
    }
    uintptr_t base() const noexcept override { return mem::process().base(); }
};
[[nodiscard]] inline const GameTables& gameTables() noexcept { static const GameTables t; return t; }
#endif

// Only the local pilot hitting a friend's shell. Do not infer contact from the leg
// animation or from an AP change: a missile can land during the very same kick.
class KickCue {
    std::atomic<uint64_t> at{};
    uint64_t seen{};  // the presentation thread alone
public:
    // The four damaging rows of motion 26830. The companion rows 716/736/756/776
    // do no damage and must not give an impact sound on their own.
    void observe(const mem::Memory& m, uintptr_t attacker, uintptr_t hit, uint64_t nowMs) noexcept {
        int32_t row{};
        if (!attacker || !hit || !mem::get(m, hit + off::Hit_Attack, row)) return;
        if (row != 712 && row != 732 && row != 752 && row != 772) return;
        if (attacker == mem::localPlayer(m)) at.store(nowMs, std::memory_order_relaxed);
    }
    // Consume once for both eyes, including during transitions. Group contacts of
    // one sweep (multiple colliders or friends). Never replay a hit after loading.
    [[nodiscard]] bool take(uint64_t nowMs, bool active) noexcept {
        const auto stamp = at.load(std::memory_order_relaxed);
        if (stamp <= seen || stamp > nowMs) return false;
        const bool fresh = !seen || stamp - seen >= 350;
        seen = stamp;
        return active && fresh && nowMs - stamp <= 200;
    }
};

class Shell {
public:
    using Hit = void (*)(void* module, void* attacker, void* hit);
    // The hits the game itself may only show: those of a character (entry 2 of its table says 1), and none of the two
    // kinds that go another way (0x1408889CF, 0x14086FAB0, 0x14086FB1B). Whatever else comes is not shown at all.
    [[nodiscard]] static bool shows(void* attacker, const void* hit) noexcept {
        if (!attacker || !hit) return false;
        const auto* h = static_cast<const uint8_t*>(hit);
        if ((h[off::Hit_Kind] & 8) || h[off::Hit_Direct]) return false;
        return reinterpret_cast<int (*)(void*)>((*static_cast<void***>(attacker))[2])(attacker) == 1;
    }
    // The game's own function for a hit that is only shown, in the running game of this version only.
    [[nodiscard]] static Hit gameGlance(const mem::Memory& m) noexcept {
        constexpr mem::Signature code{rva::Glance, 16, {0x48, 0x8B, 0xC4, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x60, 0x48, 0xC7, 0x40, 0xB8}};
        if (!mem::supported(m) || !mem::matches(m, code)) return nullptr;
        static const Hit game = reinterpret_cast<Hit>(m.base() + rva::Glance);
        return [](void* unit, void* attacker, void* hit) { if (shows(attacker, hit)) game(unit, attacker, hit); };
    }
    Shell() = default;
    Shell(const Shell&) = delete;
    Shell& operator=(const Shell&) = delete;
    // From now on no hit in this world changes AP, strain or stagger of this AC.
    [[nodiscard]] bool attach(const mem::Memory& m, uintptr_t chr, Hit glance) noexcept {
        const auto stock = m.base() + rva::DamageVt;
        const auto unit = mem::module(m, chr, off::Mod_Damage);
        uint64_t type{};
        if (module || !unit || !mem::get(m, unit, type) || type != stock || !m.read(stock - 8, table.data(), sizeof table) ||
            (table[1 + kEntry] != m.base() + rva::Receive && table[1 + kEntry] != ourHitEntry.load())) return false;
        shown().store(glance, std::memory_order_release);
        table[1 + kEntry] = reinterpret_cast<uint64_t>(&receive);
        if (!mem::put(m, unit, uint64_t(reinterpret_cast<uintptr_t>(table.data() + 1)))) return false;
        module = unit;
        return true;
    }
    // While the character exists.
    void release(const mem::Memory& m) noexcept {
        uint64_t type{};
        if (module && mem::get(m, module, type) && type == reinterpret_cast<uintptr_t>(table.data() + 1))
            (void)mem::put(m, module, uint64_t(m.base() + rva::DamageVt));
        module = 0;
    }
    // The character is gone with its map, or left to it. It keeps the shell: the table is never freed (declare it static).
    void forget() noexcept { module = 0; }
    [[nodiscard]] bool attached() const noexcept { return module != 0; }
    [[nodiscard]] static uint64_t hits() noexcept { return count().load(std::memory_order_relaxed); }
private:
    static constexpr size_t kEntry = 7, kEntries = 31;
    alignas(16) std::array<uint64_t, 1 + kEntries> table{};      // the entry before a table belongs to it
    uintptr_t module{};
    static std::atomic<Hit>& shown() noexcept { static std::atomic<Hit> f{}; return f; }
    static std::atomic<uint64_t>& count() noexcept { static std::atomic<uint64_t> n{}; return n; }
    static void receive(void* unit, void* attacker, void* hit) noexcept {
        count().fetch_add(1, std::memory_order_relaxed);
        if (const auto f = shown().load(std::memory_order_acquire); f && attacker) f(unit, attacker, hit);
    }
};

// Every missile that `lets(owner, target)` does not let go on (both handles) flies straight from here. How many.
template<class Lets> unsigned cutSeekers(const mem::Memory& m, Lets lets) {
    const auto man = mem::ptr(m, m.base() + rva::BulletMan);
    unsigned cut = 0;
    auto b = man ? mem::ptr(m, man + off::Man_First) : 0;
    for (unsigned n = 0; b && n < 4096; ++n, b = mem::ptr(m, b + off::Bullet_Next)) {
        uint8_t flags{};
        uint64_t owner{}, target{};
        if (!mem::get(m, b + off::Bullet_Flags, flags)) break;
        if ((flags & 9) != 9 || !mem::get(m, b + off::Bullet_Target, target) || !target || target == mem::kNoHandle ||
            !mem::get(m, b + off::Bullet_Owner, owner) || lets(owner, target)) continue;
        cut += mem::put(m, b + off::Bullet_Flags, uint8_t(flags & ~8));
    }
    return cut;
}
// The own AC lets go of `target` at once: the lock, and what its next shots would seek.
inline bool unlock(const mem::Memory& m, uintptr_t chr, uint64_t target) noexcept {
    if (!chr || !target || target == mem::kNoHandle) return false;
    bool was = false;
    uint64_t now{};
    if (mem::get(m, chr + mem::off::Chr_LockTarget, now) && now == target) was = mem::put(m, chr + mem::off::Chr_LockTarget, mem::kNoHandle);
    const auto shoot = mem::module(m, chr, mem::off::Mod_Shoot);
    if (shoot && mem::get(m, shoot + off::Shoot_Target, now) && now == target) was |= mem::put(m, shoot + off::Shoot_Target, mem::kNoHandle);
    return was;
}
}  // namespace ac6::coopfire
