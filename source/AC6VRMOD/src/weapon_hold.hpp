#pragma once
// ARM TRACE: the four weapons stay still while an arm follows the hand (AC6 1.09.0.0).
// docs/body_camera.md, "武器の停止".
//
// The game asks one virtual function whether an action is pressed (CSInGamePad, vtable
// exe+0x3A1BF30, slot +0x28), by action number. Pad, Steam Input, keyboard and mouse are one by
// then, and so is any key assignment. That slot is replaced: for the four weapon actions the
// answer is "not pressed" while want(true) is fresh. Everything the game derives from it (the
// press, its length, charge, purge with the shift control) never starts. Moving, turning, jumping
// and quick boosts are other actions and pass untouched.
//
// Before the cabin has been started, after REBOOT and shot down (BACKLOG 161) the same through quiet(true):
// nothing the AC attacks with. There the core expansion has to rest as well, which has no action of its own:
// it is the assault boost together with the shift control, or with the target assist. So both of these
// say no, too. This is the second door: the first is menuinput::rest() (input_rest.hpp), where the devices are read.
//
// Include from exactly one translation unit of the add-on (addon.cpp) for install(); want() and
// working() are safe from any thread.
#include "ac6_mem.hpp"
#include <Windows.h>
#include <array>
#include <atomic>

namespace ac6::weaponhold {
namespace rva {
constexpr uint32_t PadVtable = 0x3A1BF30, Pressed = 0x1195840;
// The one caller that all in-mission actions go through: mov rax,[rdi]; mov r8,rsi; mov edx,ebp;
// mov rcx,rdi; call [rax+28h].
constexpr mem::Signature Ask{0x1194E7B, 14, {0x48, 0x8B, 0x07, 0x4C, 0x8B, 0xC6, 0x8B, 0xD5, 0x48, 0x8B, 0xCF, 0xFF, 0x50, 0x28}};
}  // namespace rva
constexpr uint32_t kSlot = 0x28;
// Right hand, left hand, left shoulder, right shoulder: the numbers of CSPcKeyConfig.
constexpr std::array<int32_t, 4> kActions{14, 16, 76, 77};
// And the assault boost and the shift control, for quiet() alone.
constexpr std::array<int32_t, 6> kAttack{14, 16, 76, 77, 80, 83};
// want(true) comes once per frame. Without it for this long (the add-on stopped) the weapons are free.
constexpr uint64_t kWantMs = 500;

[[nodiscard]] constexpr int weapon(int32_t action) noexcept {
    for (int i = 0; i < int(kActions.size()); ++i)
        if (kActions[i] == action) return i;
    return -1;
}
[[nodiscard]] constexpr int attack(int32_t action) noexcept {
    for (int i = 0; i < int(kAttack.size()); ++i)
        if (kAttack[i] == action) return i;
    return -1;
}

// A trigger that is still pulled when the hold ends fires only after it was let go.
class Gate {
    std::array<std::atomic<bool>, 6> waiting{};
public:
    // `level`: the plain question "is it down"; the game's two other questions say nothing about a release.
    bool pass(int i, bool pressed, bool level, bool hold) noexcept {
        auto& wait = waiting[size_t(i)];
        if (hold) {
            wait.store(true, std::memory_order_relaxed);
            return false;
        }
        if (!wait.load(std::memory_order_relaxed)) return pressed;
        if (level && !pressed) wait.store(false, std::memory_order_relaxed);
        return false;
    }
};

using Ask = bool(__fastcall*)(void* pad, int32_t action, uint8_t* kind);
struct State {
    Gate gate;
    std::atomic<uint64_t> wanted{};                // GetTickCount64 of want(true), 0 = the weapons are free
    std::atomic<uint64_t> quiet{};                 // the same of quiet(true)
    std::atomic<uint64_t> questions{}, stopped{};  // about a weapon; stopped: it was pressed and the answer was "no"
    std::atomic<Ask> original{};
    uintptr_t slot{};
};
inline State& state() noexcept {
    static State value;
    return value;
}

// On the game thread, for one question. `now` in milliseconds.
[[nodiscard]] inline bool answer(State& s, int32_t action, bool level, bool pressed, uint64_t now) noexcept {
    const int i = attack(action);
    if (i < 0) return pressed;
    const bool arms = i < int(kActions.size());
    if (arms) s.questions.fetch_add(1, std::memory_order_relaxed);
    const auto fresh = [&](const std::atomic<uint64_t>& since) {
        const auto t = since.load(std::memory_order_acquire);
        return t && (now < t || now - t < kWantMs);
    };
    const bool pass = s.gate.pass(i, pressed, level, fresh(s.quiet) || (arms && fresh(s.wanted)));
    if (pressed && !pass) s.stopped.fetch_add(1, std::memory_order_relaxed);
    return pass;
}

namespace detail {
inline bool __fastcall onAsk(void* pad, int32_t action, uint8_t* kind) {
    auto& s = state();
    const bool level = !kind || *kind == 0;
    return answer(s, action, level, s.original.load(std::memory_order_relaxed)(pad, action, kind), GetTickCount64());
}
inline bool writeSlot(uintptr_t slot, uintptr_t value) noexcept {
    DWORD old{}, ignored{};
    if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(value), PAGE_READWRITE, &old)) return false;
    // Aligned pointer store: a game thread reading the slot sees old or new.
    InterlockedExchangePointer(reinterpret_cast<void**>(slot), reinterpret_cast<void*>(value));
    VirtualProtect(reinterpret_cast<void*>(slot), sizeof(value), old, &ignored);
    return true;
}
}  // namespace detail

enum class Install : uint8_t { ok, already, unsupported, protect };
[[nodiscard]] constexpr const char* name(Install r) noexcept {
    switch (r) {
    case Install::ok: return "ok";
    case Install::already: return "already";
    case Install::unsupported: return "unsupported game build";
    case Install::protect: return "vtable page protection failed";
    }
    return "?";
}
// Once, after the image is unpacked. Changes nothing for the game until want(true).
[[nodiscard]] inline Install install(const mem::Memory& m = mem::process()) noexcept {
    auto& s = state();
    if (s.slot) return Install::already;
    const auto slot = m.base() + rva::PadVtable + kSlot, original = m.base() + rva::Pressed;
    uintptr_t now{};
    if (!m.base() || !mem::matches(m, rva::Ask) || !mem::get(m, slot, now) || now != original) return Install::unsupported;
    s.original.store(reinterpret_cast<Ask>(original), std::memory_order_release);
    if (!detail::writeSlot(slot, reinterpret_cast<uintptr_t>(&detail::onAsk))) return Install::protect;
    s.slot = slot;
    return Install::ok;
}
// The game's own function again. `original` stays: a game thread may still be inside onAsk.
inline void uninstall() noexcept {
    auto& s = state();
    s.wanted.store(0, std::memory_order_release);
    s.quiet.store(0, std::memory_order_release);
    if (s.slot && detail::writeSlot(s.slot, reinterpret_cast<uintptr_t>(s.original.load(std::memory_order_relaxed)))) s.slot = 0;
}
// Every frame: is ours still there? The game's own function is back in the slot: ours goes in again, and it says so. Anybody else's stays.
inline bool tend(const mem::Memory& m = mem::process()) noexcept {
    const auto& s = state();
    uintptr_t now{};
    if (!s.slot || !mem::get(m, s.slot, now) || now != m.base() + rva::Pressed) return false;
    return detail::writeSlot(s.slot, reinterpret_cast<uintptr_t>(&detail::onAsk));
}

// Every frame: true while either arm is traced, or is about to be.
inline void want(bool on, uint64_t now = GetTickCount64()) noexcept {
    state().wanted.store(on ? now : 0, std::memory_order_release);
}
// Every frame: true while the cabin has no power, before its start as well as after REBOOT or a shutdown.
inline void quiet(bool on, uint64_t now = GetTickCount64()) noexcept {
    state().quiet.store(on ? now : 0, std::memory_order_release);
}
// The game has asked for a weapon here, so want(true) does stop them. Without that proof no arm may be traced.
// It stays true through a pause: a game that does not ask does not fire either.
[[nodiscard]] inline bool working() noexcept {
    return state().questions.load(std::memory_order_relaxed) != 0;
}
}  // namespace ac6::weaponhold
