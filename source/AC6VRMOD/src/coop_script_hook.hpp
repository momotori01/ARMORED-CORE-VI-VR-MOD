#pragma once
// ScriptHelp (coop_script_help.hpp) in the running game: two entries of two vtables, no code patch (the technique of
// ac6_arms_hook.hpp). A script's question is an object of its own; the script asks it once per frame over its vtable, on
// the game's thread, and keeps the answer in the object (+0x18 bit 0). Behind the game's own answer this one may put another.
//   3[23]  "has X hit Y"            0x143877968, asked for the own AC (20000) as X. In a question that ends a stage: no, as
//                                   long as the boss does not lie there
//   4[05]  "is the state S on Y"    0x143878E50, only for the state that ends a mission as failed
// Nobody else in the squad: the game's own answer, untouched. Read in the game's code (1.09.0.0), docs/coop_game_link.md.
#include "coop_foes_native.hpp"
#include "coop_script_help.hpp"
#include "mission_progress.hpp"
#include <windows.h>

namespace ac6::coopscript {
namespace rva {
constexpr uint32_t HitTable = 0x3877968, HitAsk = 0xA86190;
constexpr uint32_t StateTable = 0x3878E50, StateAsk = 0xA8A880;
}
namespace off {
constexpr uint32_t Table_Ask = 8;
constexpr uint32_t Ask_Answer = 0x18;                          // bit 0
constexpr uint32_t Hit_Of = 0x2C, Hit_By = 0x38;               // the number on the map; 20000: the own AC
constexpr uint32_t State_Id = 0x38;
constexpr uint32_t Event_Id = 0x28, Event_Flag = 0x30;         // -1: none; the flag that is set when the event is over
}
inline constexpr int32_t kOwnAc = 20000;

[[nodiscard]] inline uint32_t flagOf(const mem::Memory& m, uintptr_t event) noexcept {
    int32_t id{-1};
    uint32_t flag{};
    return event && mem::get(m, event + off::Event_Id, id) && id != -1 && mem::get(m, event + off::Event_Flag, flag) ? flag : 0;
}
// May this event end now? The Ice Worm falls, lies there (animation 6546) and gets up (6547). When event 2840 or 2841 ends, the
// worm has a state for .06 s, and only from 6546 that leads on to the next stage (6548, 6549; its w9921.bhv). The two events look
// at another state, which is still there for 6.5 s as it gets up. Alone nothing takes AP off it by then. A friend's worm may lie
// there longer, and what is taken off that one counts here, too: the state came to nothing, and this PC waited for the next stage
// for good. So it has to wait for the next fall. The two states looked at here were seen to come and go so in the game (12-24).
// Nothing to look at: as the game has it.
// And not in the last moment: the way up comes before the way on in the game's list. When the 13 s that it lies there are over in
// the next picture, it gets up, whatever the event has put on it.
inline constexpr float kAhead = .2f;                           // s: some pictures, also at 30 a second
[[nodiscard]] inline bool mayEnd(const mem::Memory& m, uint32_t event, ScriptHelp& help) {
    const auto s = std::find_if(kStages.begin(), kStages.end(), [&](const Stages& x) { return event && (x.done[0] == event || x.done[1] == event); });
    if (s == kStages.end()) return true;
    const auto is = [&](uintptr_t chr) { const auto k = chr ? coopfoes::kindOf(m, chr) : std::nullopt; return k && k->model == s->boss && mem::ptr(m, mem::ptr(m, chr + coopfoes::off::Chr_Place)) == chr; };
    auto chr = help.boss.load(std::memory_order_relaxed);
    if (!is(chr)) {
        chr = 0;
        for (const auto& f : coopfoes::enemies(m)) if (f.kind.model == s->boss) { chr = f.chr; break; }
        help.boss.store(chr, std::memory_order_relaxed);
        if (!chr) return true;
    }
    const auto list = mem::ptr(m, chr + coopfoes::off::Chr_Effects);
    uint64_t at{};
    if (!list || !mem::get(m, list + coopfoes::off::Effects_First, at)) return true;
    bool lies = false, rises = false;
    std::optional<float> until;
    for (unsigned n = 0; at && n < 256; ++n) {
        int32_t id{};
        float left{};
        if (!mem::plausible(at) || !mem::get(m, uintptr_t(at), id) || !mem::get(m, uintptr_t(at) + coopfoes::off::Effect_Left, left) ||
            !mem::get(m, uintptr_t(at) + coopfoes::off::Effect_Next, at)) return true;
        if (id == s->until) until = std::max(until.value_or(left), left);
        lies |= id == s->lies;
        rises |= id == s->rises;
    }
    if (until) help.timed.store(true, std::memory_order_relaxed);
    return lies && !rises && (until ? *until > kAhead : !help.timed.load(std::memory_order_relaxed));
}
// Behind the game's own answer.
inline void answerHit(const mem::Memory& m, uintptr_t ask, uintptr_t event, ScriptHelp& help, uint64_t now) {
    int32_t by{}, of{};
    uint8_t answer{};
    if (help.alone() || !mem::get(m, ask + off::Hit_By, by) || by != kOwnAc || !mem::get(m, ask + off::Hit_Of, of) || !of || !mem::get(m, ask + off::Ask_Answer, answer)) return;
    const auto flag = flagOf(m, event);
    const bool own = answer & 1;
    bool now_ = help.hit(flag, of, own, now);
    if (now_ && !mayEnd(m, flag, help)) { now_ = false; help.tooLate(); }
    if (now_ != own) (void)mem::put(m, ask + off::Ask_Answer, uint8_t(now_ ? answer | 1 : answer & ~1));
}
inline void answerState(const mem::Memory& m, uintptr_t ask, uintptr_t event, ScriptHelp& help, uint64_t now) {
    int32_t state{};
    uint8_t answer{};
    if (help.alone() || !mem::get(m, ask + off::State_Id, state)) return;
    const auto s = std::find_if(kStages.begin(), kStages.end(), [&](const Stages& x) { return x.state == state; });
    if (s == kStages.end() || flagOf(m, event) != s->lost || !mem::get(m, ask + off::Ask_Answer, answer)) return;
    const bool own = answer & 1, now_ = help.lost(now, own);
    if (now_ != own) (void)mem::put(m, ask + off::Ask_Answer, uint8_t(now_ ? answer | 1 : answer & ~1));
}
// Is an event over? For ScriptHelp::step.
struct Over {
    const mem::Memory& m;
    std::optional<progress::Flags> flags = progress::Flags::open(m);
    [[nodiscard]] bool operator()(uint32_t flag) const { return flags && flags->get(m, flag).value_or(false); }
};

inline ScriptHelp& scriptHelp() { static ScriptHelp help; return help; }
namespace detail {
using Ask = uint64_t (*)(uintptr_t ask, uintptr_t time, uintptr_t event);
inline std::atomic<Ask> askHit{}, askState{};
// The game is above us: nothing is thrown through it.
template<auto& Real, void (*Answer)(const mem::Memory&, uintptr_t, uintptr_t, ScriptHelp&, uint64_t)>
uint64_t asked(uintptr_t ask, uintptr_t time, uintptr_t event) noexcept {
    const auto result = Real.load(std::memory_order_acquire)(ask, time, event);
    try { Answer(mem::process(), ask, event, scriptHelp(), GetTickCount64()); } catch (...) {}
    return result;
}
inline bool swap(uintptr_t slot, uintptr_t expected, std::atomic<Ask>& real, Ask with) noexcept {
    uintptr_t is{};
    if (!mem::get(mem::process(), slot, is) || is != expected) return false;
    real.store(reinterpret_cast<Ask>(expected), std::memory_order_release);
    DWORD old{}, ignored{};
    if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(slot), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(reinterpret_cast<void**>(slot), reinterpret_cast<void*>(with));
    VirtualProtect(reinterpret_cast<void*>(slot), sizeof(slot), old, &ignored);
    return true;
}
}  // namespace detail
// Once, with the first squad. False: another version of the game, or somebody else has the entry. Then the missions with
// such a question can stop for a pilot who does not hit; everything else goes on.
inline bool install() noexcept {
    static const bool on = [] {
        const auto b = mem::process().base();
        const bool hit = detail::swap(b + rva::HitTable + off::Table_Ask, b + rva::HitAsk, detail::askHit, &detail::asked<detail::askHit, answerHit>);
        const bool state = detail::swap(b + rva::StateTable + off::Table_Ask, b + rva::StateAsk, detail::askState, &detail::asked<detail::askState, answerState>);
        return hit && state;
    }();
    return on;
}
}  // namespace ac6::coopscript
