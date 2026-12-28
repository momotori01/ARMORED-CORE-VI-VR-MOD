#pragma once
// Installs ac6::strafe::apply into the game: one data pointer, no code patch. A second one, in the table of the action
// conditions, keeps "is a target held?" the game's own answer while our override is in (ac6_lock_kind.hpp).
//
// ChrCtrl::Update (exe+0x706130) runs once per character update and, near its
// end, calls the virtual ChrCtrl function at vtable+0x68 (exe+0x70C6F0).
// Replacing that single vtable slot with a register-preserving stub gives a
// callback that is on the game thread and inside the local player's own
// update: the place where the request counter and the lock type override can
// be read and changed without racing the game's own writes. One call per
// update. No polling.
//
// Include from exactly one translation unit of the add-on (addon.cpp).
// Needs the ERVR midhook already linked into the add-on.
#include "ac6_strafe.hpp"
#include "ac6_lock_kind.hpp"
#include "aim_turn.hpp"
#include "midhook.h"
#include "crash_note.hpp"
#include "view_mode.hpp"
#include <chrono>
#include <cstdio>
#include <cwchar>

namespace ac6::strafe {
// One update of a character. The view the pilot chose is asked here, every time: it changes in a mission too.
inline Verdict update(const mem::Memory& m, uintptr_t ctrl, State& st = state()) noexcept {
    st.normalView.store(!viewmode::cockpit(), std::memory_order_relaxed);
    const auto verdict = apply(m, ctrl, st);
    // The aim on its way to the horizon (129): once per update of the own AC, before the camera's turn comes.
    if (auto& turn = aimlevel::turn(); turn.wanted()) {
        const auto player = mem::localPlayer(m);
        if (player && mem::getOr<uintptr_t>(m, ctrl + mem::off::Ctrl_Owner, 0) == player)
            turn.update(m, std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
    }
    return verdict;
}
namespace detail {
inline void onPostModules(ervr::MidHookRegs* regs, void*) {
    update(mem::process(), static_cast<uintptr_t>(regs->rcx));
}
struct Installed {
    void* stub{};
    uintptr_t slot{}, original{};
};
inline Installed& installed() noexcept {
    static Installed value;
    return value;
}
inline bool writeSlot(uintptr_t slot, uintptr_t value) noexcept {
    DWORD old{};
    if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(value), PAGE_READWRITE, &old)) return false;
    // Aligned pointer store: a game thread reading the slot sees old or new.
    InterlockedExchangePointer(reinterpret_cast<void**>(slot), reinterpret_cast<void*>(value));
    DWORD ignored{};
    VirtualProtect(reinterpret_cast<void*>(slot), sizeof(value), old, &ignored);
    return true;
}
}  // namespace detail

}  // namespace ac6::strafe
namespace ac6::lockkind {
// `row`: where the pointer to the game's condition lies. The game's threads may ask while it changes: they get the one or the other,
// and what answer() hands on to is known before it can be called.
inline bool attach(uintptr_t row, Condition game) noexcept {
    if (original.load(std::memory_order_acquire)) return false;
    original.store(game, std::memory_order_release);
    if (strafe::detail::writeSlot(row, reinterpret_cast<uintptr_t>(&answer))) return true;
    original.store(nullptr, std::memory_order_release);
    return false;
}
// Only once the strafe itself is in: its hookable() wants to see the game's own pointer in the row.
inline bool attach(const mem::Memory& m) noexcept {
    return hookable(m) && attach(m.base() + kRow, reinterpret_cast<Condition>(m.base() + mem::rva::LockTypeCondition));
}
// The game's function stays known: a game thread may still be inside answer().
inline bool detach(uintptr_t row) noexcept {
    const auto game = original.load(std::memory_order_acquire);
    return game && strafe::detail::writeSlot(row, reinterpret_cast<uintptr_t>(game));
}
// Is it still there? Asked for the log, to the end of a sortie: a hook in the game's code has gone away by itself before.
[[nodiscard]] inline bool inPlace(const mem::Memory& m, uintptr_t row) noexcept {
    uintptr_t now{};
    return mem::get(m, row, now) && now == reinterpret_cast<uintptr_t>(&answer);
}
}  // namespace ac6::lockkind
namespace ac6::strafe {
enum class Install : uint8_t { ok, already, unsupported, noStub, protect };

// Turning at rest (RestPolicy in ac6_strafe.hpp) is switched by the environment, read once by install():
//   AC6VR_FACE_AIM_REST        0 = off, 1 = facing request + speed (default, kRestDefaultMode),
//                              2 = speed only, 3 = facing request only
//   AC6VR_FACE_AIM_REST_SPEED  degrees per second for the one-shot speed (default 0 = the game's own base speed)
//   AC6VR_FACE_AIM_REST_FLAGS  1 = in any movement state, 2 = give the speed also where the animation does not
//                              hold it at 0 (add them up)
//   AC6VR_FACE_AIM_MOVE        turning while boosting (planFollow): 1 boost and air + 2 the end of a boost + 4 quick
//                              boost + 8 face the aim with the fixed lock on, too (planLocked) + 16 and while a
//                              weapon fires at the target, 0 = the game's own
//                              turn (default kFollowDefault)
//   AC6VR_FACE_AIM_TANK        an AC on tracks (TankRule): 0 = as the game has it, 1 = the lock type alone, 2 = both, with the
//                              row's own speed (default kTankRule)
// Anything that is not a plain number in range leaves the default.
inline void configureRest(State& st = state()) noexcept {
    const auto number = [](const wchar_t* name, long low, long high, long fallback) noexcept {
        wchar_t text[16]{};
        const auto n = GetEnvironmentVariableW(name, text, 16);
        if (n == 0 || n >= 16) return fallback;
        wchar_t* end{};
        const long value = std::wcstol(text, &end, 10);
        return end != text && *end == 0 && value >= low && value <= high ? value : fallback;
    };
    const long flags = number(L"AC6VR_FACE_AIM_REST_FLAGS", 0, 3, 0);
    st.restSpeed.store(static_cast<float>(number(L"AC6VR_FACE_AIM_REST_SPEED", 0, static_cast<long>(kRestMaxSpeed), 0)),
                       std::memory_order_relaxed);
    st.restAnyState.store((flags & 1) != 0, std::memory_order_relaxed);
    st.restAlwaysSpeed.store((flags & 2) != 0, std::memory_order_relaxed);
    st.follow.store(static_cast<uint8_t>(number(L"AC6VR_FACE_AIM_MOVE", 0, kFollowMost, kFollowDefault)), std::memory_order_relaxed);
    st.tankRule.store(static_cast<uint8_t>(number(L"AC6VR_FACE_AIM_TANK", 0, 2, static_cast<long>(kTankRule))), std::memory_order_relaxed);
    st.restMode.store(static_cast<uint8_t>(number(L"AC6VR_FACE_AIM_REST", 0, 3, static_cast<long>(kRestDefaultMode))),
                      std::memory_order_relaxed);
}

// Call once after the image is unpacked (the same moment attachCamera runs).
// Leaves the feature disabled: call enable(true) separately.
[[nodiscard]] inline Install install() noexcept {
    auto& in = detail::installed();
    if (in.stub) return Install::already;
    const auto& m = mem::process();
    if (!hookable(m)) return Install::unsupported;
    const auto slot = m.base() + mem::rva::ChrCtrlVtable + mem::off::Ctrl_VtPostModules;
    const auto original = m.base() + mem::rva::ChrCtrlPostModules;
    static crashnote::Edge<ervr::MidHookRegs> edge{detail::onPostModules, nullptr};
    const auto stub = ervr::MidHookMakeStub(reinterpret_cast<void*>(original), crashnote::edge<ervr::MidHookRegs>, &edge);
    if (!stub) return Install::noStub;
    state().supported.store(true, std::memory_order_relaxed);
    if (!detail::writeSlot(slot, reinterpret_cast<uintptr_t>(stub))) {
        state().supported.store(false, std::memory_order_relaxed);
        return Install::protect;  // the unused stub stays allocated, harmless
    }
    in = {stub, slot, original};
    lockkind::attach(m);
    configureRest();
    return Install::ok;
}
// Restores the game's own pointer and takes our two values out of the game.
// The stub memory is kept: a game thread may still be inside it.
inline void uninstall() noexcept {
    auto& in = detail::installed();
    state().enabled.store(false, std::memory_order_relaxed);
    if (in.stub && in.slot && detail::writeSlot(in.slot, in.original)) in.slot = 0;
    release(mem::process());
    lockkind::detach(mem::process().base() + lockkind::kRow);
}
inline void enable(bool on) noexcept { state().enabled.store(on, std::memory_order_relaxed); }
[[nodiscard]] inline bool enabled() noexcept { return state().enabled.load(std::memory_order_relaxed); }
// For a slow status line in the add-on log. Returns a snapshot at most once per
// `everyMs`, and only when the local player was updated since the last one.
// Call from one thread only (Present).
struct Report {
    uint64_t updates{}, local{}, raised{}, restored{}, released{}, forgotten{}, writeFailed{}, heldAim{}, heldTravel{},
             heldAnimTurn{}, heldOtherState{}, typeSet{}, typeCleared{}, typeForgotten{};
    bool holding{};   // our "turn to the aim" request is in
    bool strafing{};  // our lock type override is in
    Reason last{};
    uint8_t restMode{};  // turning at rest: RestMode, and its counters
    uint64_t restRequests{}, restSpeeds{}, restDropped{}, restForeign{}, restSettled{};
    uint8_t follow{};    // turning while boosting: the parts that are on, and its counters
    uint64_t followSpeeds{}, followRequests{}, lockedRequests{};
    bool normalView{};   // the game's own view: all of this is out
    bool ownTarget{};    // ac6_lock_kind.hpp: our pointer is in the row at this moment, and its counters
    uint64_t targetAsked{}, targetHeld{};
};
[[nodiscard]] inline std::optional<Report> report(uint64_t nowMs, uint64_t everyMs = 10000) noexcept {
    static uint64_t nextMs, lastLocal;
    if (nowMs < nextMs) return {};
    const auto& st = state();
    const auto& c = st.counters;
    const auto load = [](const std::atomic<uint64_t>& v) { return v.load(std::memory_order_relaxed); };
    const Report r{load(c.updates), load(c.local), load(c.raised), load(c.restored), load(c.released),
                   load(c.forgotten), load(c.writeFailed), load(c.heldAim), load(c.heldTravel),
                   load(c.heldAnimTurn), load(c.heldOtherState),
                   load(c.typeSet), load(c.typeCleared), load(c.typeForgotten),
                   st.heldShoot.load(std::memory_order_relaxed) != 0,
                   st.heldLockType.load(std::memory_order_relaxed) != 0,
                   static_cast<Reason>(c.lastReason.load(std::memory_order_relaxed)),
                   st.restMode.load(std::memory_order_relaxed),
                   load(c.restRequests), load(c.restSpeeds), load(c.restDropped), load(c.restForeign),
                   load(c.restSettled), st.follow.load(std::memory_order_relaxed), load(c.followSpeeds), load(c.followRequests), load(c.lockedRequests),
                   st.normalView.load(std::memory_order_relaxed),
                   lockkind::inPlace(mem::process(), mem::process().base() + lockkind::kRow), load(lockkind::asked), load(lockkind::held)};
    if (r.local == lastLocal) return {};
    nextMs = nowMs + everyMs;
    lastLocal = r.local;
    return r;
}
// One log line. holding / strafing: our request / our lock type override is in
// right now. typeSet / typeCleared / typeForgotten: how often the override was
// written to 2, back to 0, or dropped without a write. heldAim / heldTravel:
// local updates with our request in, split by the game's own ChrCtrl+0x255
// (0 / 1; it is 1 in every movement state other than 0, the strafe walk
// included). heldAnimTurn / heldOtherState: of those, updates in movement
// state 9 (a turn asked for by an animation event) / in any other state than 0.
// rest: the mode of turning at rest (0 = off) and how often a facing request /
// a one-shot speed was written, our waiting request was taken back, a request
// that is not ours was left alone, a leftover turning speed was put to 0.
// move: the parts of turning while boosting that are on, and in how many updates it gave the speed / asked for the aim.
// target: 1 = "is a target held?" is answered as without our override (ac6_lock_kind.hpp); how often it was asked, how often it was yes.
// view: the pilot's choice at the last update. In the normal view nothing above goes up.
[[nodiscard]] inline std::array<char, 760> text(const Report& r) noexcept {
    std::array<char, 760> out{};
    const auto n = [](uint64_t v) { return static_cast<unsigned long long>(v); };
    std::snprintf(out.data(), out.size(),
                  "updates=%llu local=%llu holding=%d strafing=%d raised=%llu restored=%llu released=%llu forgotten=%llu "
                  "typeSet=%llu typeCleared=%llu typeForgotten=%llu "
                  "writeFailed=%llu heldAim=%llu heldTravel=%llu heldAnimTurn=%llu heldOtherState=%llu last=%s target=%d targetAsked=%llu targetHeld=%llu "
                  "rest=%u restRequests=%llu restSpeeds=%llu restDropped=%llu restForeign=%llu restSettled=%llu "
                  "move=%u moveSpeeds=%llu moveRequests=%llu lockRequests=%llu view=%s",
                  n(r.updates), n(r.local), r.holding ? 1 : 0, r.strafing ? 1 : 0, n(r.raised), n(r.restored), n(r.released),
                  n(r.forgotten), n(r.typeSet), n(r.typeCleared), n(r.typeForgotten), n(r.writeFailed), n(r.heldAim),
                  n(r.heldTravel), n(r.heldAnimTurn), n(r.heldOtherState), name(r.last), r.ownTarget ? 1 : 0, n(r.targetAsked), n(r.targetHeld),
                  static_cast<unsigned>(r.restMode), n(r.restRequests), n(r.restSpeeds), n(r.restDropped), n(r.restForeign),
                  n(r.restSettled), static_cast<unsigned>(r.follow), n(r.followSpeeds), n(r.followRequests), n(r.lockedRequests),
                  r.normalView ? "normal" : "cockpit");
    return out;
}
[[nodiscard]] constexpr const char* name(Install r) noexcept {
    switch (r) {
    case Install::ok: return "ok";
    case Install::already: return "already";
    case Install::unsupported: return "unsupported game build";
    case Install::noStub: return "stub allocation failed";
    case Install::protect: return "vtable page protection failed";
    }
    return "?";
}

}  // namespace ac6::strafe
