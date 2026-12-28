#pragma once
// Installs arms::Driver into the game: one data pointer, no code patch (the same
// technique as ac6_strafe_hook.hpp). UpdatePose (exe+0x7EBAC0) calls slot 5 of the
// part models' vtable once per character update, with the finished local pose. The
// slot is replaced by a register-preserving stub that runs Driver::update first.
//
// Include from exactly one translation unit of the add-on (addon.cpp).
// Needs the ERVR midhook already linked into the add-on.
#include "ac6_arms.hpp"
#include "head_follow.hpp"
#include "midhook.h"
#include "crash_note.hpp"
#include <chrono>
#include <cstdio>

namespace ac6::arms {
inline Mailbox& mailbox() noexcept { static Mailbox value; return value; }
inline Driver& driver() noexcept { static Driver value; return value; }
inline int64_t clockNow() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
// The ACs of other pilots (coop_squadron.hpp): called for every AC, after the own one had its turn.
using Others = void (*)(uintptr_t models, uintptr_t holder, int64_t now);
inline std::atomic<Others>& others() noexcept { static std::atomic<Others> value{}; return value; }
namespace detail {
struct Installed { void* stub{}; uintptr_t slot{}, original{}; };
inline Installed& installed() noexcept { static Installed value; return value; }
inline std::atomic<bool>& enabledFlag() noexcept { static std::atomic<bool> value{}; return value; }
// hkaPose::syncLocalSpace. The hooked function starts with the same call.
inline void syncLocal(uintptr_t pose) noexcept {
    __try {
        reinterpret_cast<void (*)(uintptr_t)>(mem::process().base() + rva::SyncLocal)(pose);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
inline void onPose(ervr::MidHookRegs* regs, void*) {
    if (!enabledFlag().load(std::memory_order_acquire)) return;
    driver().update(mem::process(), uintptr_t(regs->rcx), uintptr_t(regs->rdx), mailbox(), clockNow(), syncLocal);
    headfollow::link().update(mem::process(), uintptr_t(regs->rdx), headfollow::clockNow(), syncLocal);  // the own head goes with the seat
    if (const auto more = others().load(std::memory_order_acquire)) more(uintptr_t(regs->rcx), uintptr_t(regs->rdx), clockNow());
}
inline bool writeSlot(uintptr_t slot, uintptr_t value) noexcept {
    DWORD old{};
    if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(value), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(reinterpret_cast<void**>(slot), reinterpret_cast<void*>(value));
    DWORD ignored{};
    VirtualProtect(reinterpret_cast<void*>(slot), sizeof(value), old, &ignored);
    return true;
}
}  // namespace detail

enum class Install : uint8_t { ok, already, unsupported, noStub, protect };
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
// Once, after the image is unpacked (the moment ac6::strafe::install runs).
[[nodiscard]] inline Install install() noexcept {
    auto& in = detail::installed();
    if (in.stub) return Install::already;
    const auto& m = mem::process();
    if (!hookable(m)) return Install::unsupported;
    const auto slot = m.base() + rva::PartModelsVtable + off::Models_VtPose;
    const auto original = m.base() + rva::PartModelsPose;
    static crashnote::Edge<ervr::MidHookRegs> edge{detail::onPose, nullptr};
    const auto stub = ervr::MidHookMakeStub(reinterpret_cast<void*>(original), crashnote::edge<ervr::MidHookRegs>, &edge);
    if (!stub) return Install::noStub;
    if (!detail::writeSlot(slot, reinterpret_cast<uintptr_t>(stub))) return Install::protect;
    in = {stub, slot, original};
    detail::enabledFlag().store(true, std::memory_order_release);
    return Install::ok;
}
// Restores the game's own pointer. The stub stays: a game thread may be inside it.
inline void uninstall() noexcept {
    auto& in = detail::installed();
    detail::enabledFlag().store(false, std::memory_order_release);
    if (in.stub && in.slot && detail::writeSlot(in.slot, in.original)) in.slot = 0;
}

// One log line, at most once per `everyMs` and only while the arms are being written. Present thread.
[[nodiscard]] inline std::optional<std::array<char, 320>> report(uint64_t nowMs, uint64_t everyMs = 10000) noexcept {
    static uint64_t next, last;
    const auto& c = driver().counters;
    const auto written = c.written.load(std::memory_order_relaxed);
    if (nowMs < next || written == last) return {};
    next = nowMs + everyMs;
    last = written;
    const auto seen = mailbox().look();
    const auto n = [](const std::atomic<uint64_t>& v) { return static_cast<unsigned long long>(v.load(std::memory_order_relaxed)); };
    const auto fastest = [](std::atomic<float>& v) { return double(v.exchange(0, std::memory_order_relaxed)*180/armtrace::pi); };
    std::array<char, 320> out{};
    std::snprintf(out.data(), out.size(),
                  "updates=%llu written=%llu failed=%llu skeletons=%llu unknown=%llu left=%d/%.2f right=%d/%.2f, fastest hand %.0f arm %.0f deg/s",
                  n(c.updates), n(c.written), n(c.failed), n(c.resolved), n(c.unresolved),
                  seen.valid[0], double(seen.weight[0]), seen.valid[1], double(seen.weight[1]),
                  fastest(armtrace::pace().hand), fastest(armtrace::pace().arm));
    return out;
}
}  // namespace ac6::arms
