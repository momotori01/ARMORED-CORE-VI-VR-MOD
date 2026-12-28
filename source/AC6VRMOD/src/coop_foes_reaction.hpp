#pragma once
// An enemy staggers here because it has done so on the PC of a friend: the game's own reaction to a hit, without the hit.
//
// How the game does it (1.09.0.0, read in its code; docs/coop_game_link.md chapter 5): a hit is an object of 0x2B0 bytes. One
// function finds the number of its reaction (3 = stagger), another writes that into the enemy's reaction part, and the
// next update of the enemy's motion looks there. At the end of every update the part is emptied. So it is written right
// after that, by the enemy's own thread: here, behind the last stage of its update (vtable +0xF8).
//
//   Reactions  who is to stagger, from any thread; what came of it. The hit names the enemy itself as the one who gave it, has
//              no damage and no strain, and does not go through the function that takes AP: no AP, reward, count or AI.
//              Way::Last ends it: its AP is 0, and the same hit begins the fall as the last hit of a pilot does.
//   install()  puts stage() into two vtable slots, that of the ACs and that of all other enemies. No code is changed.
#include "coop_strain_part.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>

namespace ac6::coopfoes {
namespace rva {
constexpr uint32_t HitMake = 0x9A8D80, HitNumber = 0x9A8F60, HitTaken = 0x870440, HitReacts = 0x870780;
constexpr uint32_t StageOfFoe = 0x94B330, StageOfAc = 0xB73EC0;  // the last stage of an update, void(chr, time*)
}
namespace off {
constexpr uint32_t Chr_VtLastStage = 0xF8, Mod_React = 0x08;
constexpr uint32_t Hit_Size = 0x2B0, Hit_Number = 0x34, Hit_NumberOwn = 0x35, Hit_X = 0x1C0, Hit_Z = 0x1C8, Hit_By = 0x1E8, Hit_On = 0x1F0, Hit_Result = 0x2AA, Hit_ResultDead = 0x2AB;
constexpr uint32_t React_Number = 0x18, React_Row = 0x1C, React_Marks = 0x80, React_Marks2 = 0x104, React_Kind = 0x108;
constexpr uint32_t React_Way = 0x10C, React_Way2 = 0x114, React_NumberLast = 0x130, React_NumberFall = 0x131, React_FallKind = 0x132;
}

class Reactions {
public:
    static constexpr uint8_t kStagger = 3;
    static constexpr uint64_t kSeen = 500;                     // ms to wait for the stagger before it is tried again, once
    enum class Way : uint8_t { Hit, Values, Last };            // Values: what the game's own entry without a hit writes. For the trial
    enum class State : uint8_t { None, Asked, Given, Down, Refused, Nothing, Ended };  // Ended: the last hit is given
    struct Calls {                                             // the game's, or those of a test
        void* (*make)(void* hit){};
        void (*number)(void* hit){};
        void (*taken)(uintptr_t strain, void* hit){};
    };
    struct Result {
        State state{};
        uint8_t result{}, tries{};
        int8_t number{}, last{};
        int32_t kind{};
        uint32_t thread{};
        uint64_t given{}, down{};
    };

    // From any one thread. False: too many at once, or it is asked for already.
    bool ask(uintptr_t chr, uint64_t handle, float x, float z, Way way = Way::Hit) noexcept {
        Slot* room{};
        int best = 0;                                          // its own slot, else one that nobody has used, else any that is over
        for (auto& s : slots) {
            const auto state = s.state.load(std::memory_order_acquire);
            const bool over = state != State::Asked && state != State::Given;
            if (!over && s.chr == chr) return false;
            if (const int good = !over ? 0 : s.chr == chr ? 3 : state == State::None ? 2 : 1; good > best) { room = &s; best = good; }
        }
        if (!room) return false;
        room->chr = chr; room->handle = handle; room->x = x; room->z = z; room->way = way; room->out = {}; room->asked = 0;
        room->state.store(State::Asked, std::memory_order_release);
        waiting.fetch_add(1, std::memory_order_release);
        return true;
    }
    // By the same thread as ask(): the last one of this enemy, State::None if there is none.
    [[nodiscard]] Result of(uintptr_t chr) const noexcept {
        for (const auto& s : slots) if (s.chr == chr) {
            const auto state = s.state.load(std::memory_order_acquire);
            if (state == State::None) return {};
            Result r{state};
            if (state != State::Asked && state != State::Given) { r = s.out; r.state = state; }
            return r;
        }
        return {};
    }
    // An enemy that is gone is updated no more. By the same thread as ask().
    void forget(uint64_t now) noexcept {
        for (auto& s : slots) {
            auto state = s.state.load(std::memory_order_acquire);
            if (state == State::Asked || state == State::Given) {
                if (!s.asked) s.asked = now;
                if (now - std::min(now, s.asked) > 4 * kSeen && s.state.compare_exchange_strong(state, State::Nothing)) { s.asked = 0; waiting.fetch_sub(1); }
            } else s.asked = 0;
        }
    }
    // The end of an enemy's update, on its thread.
    void after(const mem::Memory& m, const Calls& calls, uintptr_t chr, uint64_t now, uint32_t thread) noexcept {
        if (!waiting.load(std::memory_order_acquire)) return;
        for (auto& s : slots) {
            auto state = s.state.load(std::memory_order_acquire);
            if ((state != State::Asked && state != State::Given) || s.chr != chr) continue;
            const auto end = [&](State to) { if (s.state.compare_exchange_strong(state, to)) waiting.fetch_sub(1); };
            const bool last = s.way == Way::Last;
            const auto at = partsOf(m, chr, s.handle, last);
            if (!at) return end(State::Refused);
            if (last) {                                        // once, and also while it staggers
                s.out.tries = 1; s.out.given = now; s.out.thread = thread;
                if (!mem::put(m, at->ap, int32_t{0}) || !hit(m, calls, chr, *at, s)) return end(State::Refused);
                (void)mem::get(m, at->react + off::React_Number, s.out.number);
                (void)mem::get(m, at->react + off::React_NumberFall, s.out.last);
                (void)mem::get(m, at->react + off::React_Kind, s.out.kind);
                return end(State::Ended);
            }
            if (at->down) {
                // It staggered by itself before it was given anything, or because of this.
                s.out.down = now;
                return end(State::Down);
            }
            if (state == State::Given && now - s.out.given < kSeen) return;
            if (s.out.tries == 2) return end(State::Nothing);
            ++s.out.tries;
            s.out.given = now;
            s.out.thread = thread;
            if (!(s.way == Way::Hit ? hit(m, calls, chr, *at, s) : values(m, *at))) return end(State::Refused);
            (void)mem::get(m, at->react + off::React_Number, s.out.number);
            (void)mem::get(m, at->react + off::React_NumberLast, s.out.last);
            (void)mem::get(m, at->react + off::React_Kind, s.out.kind);
            if (state == State::Asked) (void)s.state.compare_exchange_strong(state, State::Given);
            return;
        }
    }
    static bool supported(const mem::Memory& m) noexcept {
        static constexpr std::array<mem::Signature, 6> kCode{{
            {rva::HitMake, 10, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x53, 0x48, 0x83, 0xEC, 0x30}},
            {rva::HitNumber, 15, {0x4C, 0x8D, 0x81, 0xAB, 0x02, 0, 0, 0x48, 0x8D, 0x91, 0xAA, 0x02, 0, 0, 0xE9}},
            {rva::HitTaken, 16, {0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x18, 0x48, 0x89, 0x70, 0x20, 0x57, 0x48, 0x81, 0xEC, 0x90}},
            {rva::HitReacts, 16, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x4C}},
            {rva::StageOfFoe, 9, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9}},
            {rva::StageOfAc, 10, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10}}}};
        return mem::supported(m) && std::ranges::all_of(kCode, [&](const auto& s) { return mem::matches(m, s); });
    }
private:
    struct Slot {
        uintptr_t chr{};
        uint64_t handle{}, asked{};
        float x{}, z{};
        Way way{};
        Result out;
        std::atomic<State> state{State::None};
    };
    struct Parts { uintptr_t strain{}, react{}, ap{}; bool down{}; };
    std::array<Slot, 16> slots{};
    std::atomic<int> waiting{};

    // The parts of a living enemy, the same one that was asked for. `last`: its AP may be 0 already.
    [[nodiscard]] static std::optional<Parts> partsOf(const mem::Memory& m, uintptr_t chr, uint64_t handle, bool last) noexcept {
        uint64_t vtable{}, now{}, back{};
        if (!mem::get(m, chr, vtable) || (vtable != m.base() + rva::EnemyVtable && vtable != m.base() + mem::rva::PlayerInsVtable) ||
            !mem::get(m, chr + off::Chr_Handle, now) || now != handle) return {};
        Parts p{mem::module(m, chr, off::Mod_Strain), mem::module(m, chr, off::Mod_React)};
        const auto data = mem::module(m, chr, mem::off::Mod_Data);
        int32_t ap{};
        uint8_t down{};
        const bool shelled = vtable == m.base() + mem::rva::PlayerInsVtable && isShelledStrain(m, p.strain);  // the AC of another pilot
        if ((!isStrain(m, p.strain) && !shelled) || !p.react || !data || !mem::get(m, p.strain + 8, back) || back != chr ||
            !mem::get(m, data + off::Data_Ap, ap) || (ap <= 0 && !last) || !mem::get(m, p.strain + off::Strain_Down, down)) return {};
        p.down = down != 0;
        p.ap = data + off::Data_Ap;
        return p;
    }
    static bool hit(const mem::Memory&, const Calls& calls, uintptr_t chr, const Parts& at, Slot& s) noexcept {
        alignas(16) std::array<uint8_t, off::Hit_Size> h{};
        const auto set = [&](uint32_t to, auto value) { std::memcpy(h.data() + to, &value, sizeof value); };
        calls.make(h.data());                                  // no damage, and -1 = adds nothing to the strain
        set(off::Hit_Number, kStagger); set(off::Hit_NumberOwn, kStagger);
        set(off::Hit_By, uint64_t(chr)); set(off::Hit_On, uint64_t(chr));  // whoever gave it is read without a look whether there is one
        set(off::Hit_X, s.x); set(off::Hit_Z, s.z);
        calls.number(h.data());
        s.out.result = h[off::Hit_Result];
        if (!s.out.result) return false;
        calls.taken(at.strain, h.data());
        return true;
    }
    static bool values(const mem::Memory& m, const Parts& at) noexcept {
        struct Front { int32_t kind{2}; float angle{}; };
        const auto mark = [&](uint32_t to, uint32_t bits) { uint32_t v{}; return mem::get(m, at.react + to, v) && mem::put(m, at.react + to, v | bits); };
        return mark(off::React_Marks, 4) && mark(off::React_Marks2, 1) && mem::put(m, at.react + off::React_Row, 0) && mem::put(m, at.react + off::React_Way, Front{}) &&
               mem::put(m, at.react + off::React_Way2, Front{}) && mem::put(m, at.react + off::React_FallKind, uint8_t{}) &&
               mem::put(m, at.react + off::React_NumberLast, kStagger) && mem::put(m, at.react + off::React_Number, kStagger);
    }
};

#ifndef AC6_MEM_NO_WINDOWS
namespace reactiondetail {
using Stage = void (*)(uintptr_t chr, void* time);
struct Hook { Reactions reactions; Reactions::Calls calls; std::array<Stage, 2> native{}; std::atomic<void (*)()> trial{}; bool on{}; };
inline Hook& hook() noexcept { static Hook h; return h; }
template<size_t Which> inline void stage(uintptr_t chr, void* time) {
    auto& h = hook();
    h.native[Which](chr, time);
    if (const auto trial = h.trial.load(std::memory_order_acquire)) trial();
    h.reactions.after(mem::process(), h.calls, chr, GetTickCount64(), GetCurrentThreadId());
}
inline bool put(uintptr_t slot, Stage to) noexcept {
    DWORD old{}, ignored{};
    if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(to), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(reinterpret_cast<void**>(slot), reinterpret_cast<void*>(to));
    VirtualProtect(reinterpret_cast<void*>(slot), sizeof(to), old, &ignored);
    return true;
}
}
[[nodiscard]] inline Reactions& reactions() noexcept { return reactiondetail::hook().reactions; }
// Once, when the game is unpacked. False: another version of the game, or somebody else has the slots; nothing is changed then.
inline bool installReactions() noexcept {
    auto& h = reactiondetail::hook();
    if (h.on) return true;
    const auto& m = mem::process();
    const std::array<uintptr_t, 2> slots{m.base() + rva::EnemyVtable + off::Chr_VtLastStage, m.base() + mem::rva::PlayerInsVtable + off::Chr_VtLastStage};
    const std::array<uintptr_t, 2> native{m.base() + rva::StageOfFoe, m.base() + rva::StageOfAc};
    const std::array<reactiondetail::Stage, 2> ours{&reactiondetail::stage<0>, &reactiondetail::stage<1>};
    for (size_t i = 0; i < 2; ++i) {
        uintptr_t now{};
        if (!mem::get(m, slots[i], now) || now != native[i]) return false;
        h.native[i] = reinterpret_cast<reactiondetail::Stage>(native[i]);
    }
    if (!Reactions::supported(m)) return false;
    h.calls = {reinterpret_cast<void* (*)(void*)>(m.base() + rva::HitMake), reinterpret_cast<void (*)(void*)>(m.base() + rva::HitNumber),
               reinterpret_cast<void (*)(uintptr_t, void*)>(m.base() + rva::HitTaken)};
    if (!reactiondetail::put(slots[0], ours[0])) return false;
    if (!reactiondetail::put(slots[1], ours[1])) { (void)reactiondetail::put(slots[0], h.native[0]); return false; }
    return h.on = true;
}
// It staggers at a friend's: here, too, as if the own pilot had hit it. False: not possible now.
[[nodiscard]] inline bool staggerHere(const mem::Memory& m, const Foe& f) noexcept {
    const auto me = mem::physicsPose(m, mem::localPlayer(m));
    const float x = me ? f.position.x - me->position.x : 0.f, z = me ? f.position.z - me->position.z : 0.f, apart = std::hypot(x, z);
    return apart > .1f ? reactions().ask(f.chr, f.handle, x / apart, z / apart) : reactions().ask(f.chr, f.handle, 0.f, 1.f);
}
#endif
}  // namespace ac6::coopfoes
