#pragma once
// Takes the range box at the lock point ("165 M") off the game's flat HUD.
//
// NOT the red sight. This part was taken for the lock-on sight when the header
// was written, and the names below (Sight_...) still say so. The test in the
// running game (2026-12-22 15:25, lock held on the AC TEST trainer) showed what
// it is: with the pointer moved, the range box went and came back, and nothing
// else on the screen changed; the red ring stayed. The ring and the cross
// belong to the HUD's Reticle clip, the arcs above them (the target's AP and
// stagger) to LockPointMarker: docs/marker_world.md. Until those can be taken
// off as well this stays switched off in marker_native.hpp.
//
// How (AC6 1.09.0.0, found by reading the exe; see docs/marker_world.md):
//   The HUD keeps its data in one heap object, [CSFeMan + 0x3620]. The part
//   for the range box (clip AutoSightMarker) sits inside it at +0x1110 (vtable
//   0x1439589B8, built by 0x140E74D10). Each frame 0x140E78F10 fills that
//   part's outputs: screen place +0xA0, range +0xA8, "lock began" +0xB0,
//   "may be shown" +0xB1, +0xB2. The view (0x140FCED70) does not read the
//   outputs directly: it goes through five pointers the constructor stored at
//   +0x38..+0x58. Its fade in / fade out follows the byte behind +0x50.
//
//   Hidden = +0x50 points at +0xB3, a padding byte of the same object that is
//   kept at zero. The view then fades the box out exactly as it does when the
//   lock point leaves the screen. Shown = +0x50 points at +0xB1 again.
//
// What is written: one pointer and one padding byte, both inside that heap
// object. Nothing in the image, nothing in the lock manager, so the lock
// itself behaves as before. The pointer stays inside the game's own object,
// so nothing dangles if the add-on goes away while the box is hidden.
//
// The padding byte is a heap leftover (0, 0x97 and 0x98 have been seen), so it
// is zeroed first.
#include "ac6_mem.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <type_traits>
#ifndef AC6_MEM_NO_WINDOWS
#include <intrin.h>
#endif

namespace ac6::lockhud {
namespace rva {
    constexpr uint32_t CSFeMan      = 0x4E15708;  // CSFeMan* (FD4Singleton static)
    constexpr uint32_t SightVtable  = 0x39589B8;  // the lock sight's HUD data
    constexpr uint32_t SightBuild   = 0x0E74D7D;  // lea rax,[rbx+0xB1] ; mov [rbx+0x50],rax
    constexpr uint32_t SightUpdate  = 0x0E78FB0;  // mov rax,[rbp+0x50] ; cmp byte [rax],0
    constexpr uint32_t ViewUpdate   = 0x0FCEDA3;  // mov rax,[rbx+0x50] ; ... movzx edx,byte [rax]
    constexpr uint32_t ViewCall     = 0x0FD0713;  // lea rdx,[rdi+0x1110] ; ... lea rcx,[rsi+0x4490]
    constexpr uint32_t HudDataRead  = 0x0CF23D0;  // push rbx ; sub rsp,20 ; mov rax,[rcx+0x3620]
}
namespace off {
    constexpr uint32_t Fe_Data      = 0x3620;  // HUD data*
    constexpr uint32_t Data_Sight   = 0x1110;  // lock sight part, embedded
    // inside the lock sight part
    constexpr uint32_t Sight_Look   = 0x18;    // byte: picks one of two looks of the view. Not "locked": 0 through a whole lock
    constexpr uint32_t Sight_Point  = 0x20;    // float4, world: the lock point
    constexpr uint32_t Sight_ToPlace  = 0x38;  // -> Sight_Place
    constexpr uint32_t Sight_ToRange  = 0x40;  // -> Sight_Range
    constexpr uint32_t Sight_ToBegan  = 0x48;  // -> Sight_Began
    constexpr uint32_t Sight_ToShown  = 0x50;  // -> Sight_Shown   (the one this header moves)
    constexpr uint32_t Sight_ToExtra  = 0x58;  // -> Sight_Extra
    constexpr uint32_t Sight_Place  = 0xA0;    // float x, y on a 1920x1080 screen
    constexpr uint32_t Sight_Range  = 0xA8;    // u32, then int metres at +0xAC
    constexpr uint32_t Sight_Began  = 0xB0;    // byte
    constexpr uint32_t Sight_Shown  = 0xB1;    // byte: on screen and the HUD may show it
    constexpr uint32_t Sight_Extra  = 0xB2;    // byte
    constexpr uint32_t Sight_Spare  = 0xB3;    // padding up to 0xC0, never written by the game
    constexpr uint32_t Sight_Size   = 0xC0;
}
constexpr std::array<mem::Signature, 5> kSignatures{{
    {rva::SightBuild, 11, {0x48, 0x8D, 0x83, 0xB1, 0x00, 0x00, 0x00, 0x48, 0x89, 0x43, 0x50}},
    {rva::SightUpdate, 7, {0x48, 0x8B, 0x45, 0x50, 0x80, 0x38, 0x00}},
    {rva::ViewUpdate, 16, {0x48, 0x8B, 0x43, 0x50, 0x48, 0x8D, 0x4F, 0x08, 0x4C, 0x8D, 0x44, 0x24, 0x50, 0x0F, 0xB6, 0x10}},
    {rva::ViewCall, 16, {0x48, 0x8D, 0x97, 0x10, 0x11, 0x00, 0x00, 0x0F, 0x28, 0xD6, 0x48, 0x8D, 0x8E, 0x90, 0x44, 0x00}},
    {rva::HudDataRead, 13, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x81, 0x20, 0x36, 0x00, 0x00}},
}};

// Every write to the HUD goes through replace(): the new value goes in only while the old one is still
// there, in one locked instruction. The HUD is freed at the end of a sortie, maybe on another thread than
// this one, and its memory becomes something else: then the value read a moment ago is gone (nearly all
// writes replace a pointer into the very same object) and nothing is written. The next frame looks again.
#ifndef AC6_MEM_NO_WINDOWS
namespace detail {
// Kept free of C++ objects so MSVC accepts __try here.
inline bool guardedReplace(uintptr_t address, uint64_t was, uint64_t now, size_t size) noexcept {
    __try {
        if (size == 8) return uint64_t(InterlockedCompareExchange64(reinterpret_cast<volatile long long*>(address), (long long)now, (long long)was)) == was;
        if (size == 4) return uint32_t(InterlockedCompareExchange(reinterpret_cast<volatile long*>(address), long(now), long(was))) == uint32_t(was);
        if (size == 1) return uint8_t(_InterlockedCompareExchange8(reinterpret_cast<volatile char*>(address), char(now), char(was))) == uint8_t(was);
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
}
#endif
template <class T>
[[nodiscard]] bool replace(const mem::Memory& m, uintptr_t address, const T& was, const T& now) noexcept {
    static_assert(std::is_trivially_copyable_v<T> && (sizeof(T) == 1 || sizeof(T) % 4 == 0));
    if constexpr (sizeof(T) != 1 && sizeof(T) != 4 && sizeof(T) != 8) {  // word by word
        std::array<uint32_t, sizeof(T) / 4> a, b;
        std::memcpy(a.data(), &was, sizeof(T));
        std::memcpy(b.data(), &now, sizeof(T));
        for (size_t i = 0; i < a.size(); ++i)
            if (!replace(m, address + i * 4, a[i], b[i])) return false;
        return true;
    } else {
        T here{};
        if (address % sizeof(T) || !mem::get(m, address, here) || std::memcmp(&here, &was, sizeof(T)) != 0) return false;
#ifndef AC6_MEM_NO_WINDOWS
        if (&m == &mem::process()) {
            const auto b = m.base();
            if (b && address >= b && address < b + mem::ProcessMemory::imageSize()) return false;
            uint64_t from{}, to{};
            std::memcpy(&from, &was, sizeof(T));
            std::memcpy(&to, &now, sizeof(T));
            return detail::guardedReplace(address, from, to, sizeof(T));
        }
#endif
        return mem::put(m, address, now);
    }
}

[[nodiscard]] inline bool supported(const mem::Memory& m) noexcept {
    if (!m.base()) return false;
    for (const auto& s : kSignatures)
        if (!mem::matches(m, s)) return false;
    return true;
}

enum class State : uint8_t {
    absent,   // no HUD data now (title, garage, loading), or it does not look like the 1.09 object
    shown,    // as the game built it
    hidden,   // moved by this header
    foreign,  // the pointer is neither of the two: someone else changed it, leave it alone
    failed,   // a write was refused
};
[[nodiscard]] constexpr const char* name(State s) noexcept {
    switch (s) {
    case State::absent: return "absent";
    case State::shown: return "shown";
    case State::hidden: return "hidden";
    case State::foreign: return "foreign";
    default: return "failed";
    }
}

// Address of the lock sight's HUD data, or 0. Besides the vtable, the four
// pointers this header never moves must be what the constructor stored: that
// is the proof the object is laid out as expected before anything is written.
[[nodiscard]] inline uintptr_t sight(const mem::Memory& m) noexcept {
    const uintptr_t fe = mem::ptr(m, m.base() + rva::CSFeMan);
    const uintptr_t data = fe ? mem::ptr(m, fe + off::Fe_Data) : 0;
    if (!data) return 0;
    const uintptr_t s = data + off::Data_Sight;
    std::array<uint64_t, off::Sight_Size / 8> raw{};
    if (!m.read(s, raw.data(), off::Sight_Size)) return 0;
    if (raw[0] != m.base() + rva::SightVtable) return 0;
    if (raw[off::Sight_ToPlace / 8] != s + off::Sight_Place || raw[off::Sight_ToRange / 8] != s + off::Sight_Range ||
        raw[off::Sight_ToBegan / 8] != s + off::Sight_Began || raw[off::Sight_ToExtra / 8] != s + off::Sight_Extra)
        return 0;
    return s;
}
[[nodiscard]] inline State state(const mem::Memory& m, uintptr_t s) noexcept {
    uint64_t to{};
    if (!s || !mem::get(m, s + off::Sight_ToShown, to)) return State::absent;
    if (to == s + off::Sight_Shown) return State::shown;
    if (to == s + off::Sight_Spare) return State::hidden;
    return State::foreign;
}
[[nodiscard]] inline State state(const mem::Memory& m) noexcept { return lockhud::state(m, lockhud::sight(m)); }

// Makes the flat HUD hide (true) or show (false) the lock sight. Call it on
// the game's own thread; it is cheap enough for every frame and writes only
// when something has to change. Returns what is in force afterwards.
[[nodiscard]] inline State set(const mem::Memory& m, bool hide) noexcept {
    const uintptr_t s = lockhud::sight(m);
    const State now = lockhud::state(m, s);
    if (now == State::absent || now == State::foreign) return now;
    if (hide) {
        // The spare byte first: the pointer must never lead to a byte that is not zero.
        uint8_t spare = 1;
        if (!mem::get(m, s + off::Sight_Spare, spare)) return State::failed;
        if (spare != 0 && !lockhud::replace(m, s + off::Sight_Spare, spare, uint8_t{0})) return State::failed;
        if (now == State::hidden) return now;
        return lockhud::replace(m, s + off::Sight_ToShown, uint64_t{s + off::Sight_Shown}, uint64_t{s + off::Sight_Spare}) ? State::hidden : State::failed;
    }
    if (now == State::shown) return now;
    return lockhud::replace(m, s + off::Sight_ToShown, uint64_t{s + off::Sight_Spare}, uint64_t{s + off::Sight_Shown}) ? State::shown : State::failed;
}

// What the game's own HUD says about the sight, for checks and logs.
struct Reading {
    bool look{}, shown{};  // shown: the game's own "may be shown", 1 while something is locked
    float x{}, y{};  // on a 1920x1080 screen, whatever the real resolution
    int range{};     // metres
};
[[nodiscard]] inline bool read(const mem::Memory& m, Reading& out) noexcept {
    const uintptr_t s = lockhud::sight(m);
    if (!s) return false;
    std::array<uint8_t, off::Sight_Size> raw{};
    if (!m.read(s, raw.data(), raw.size())) return false;
    out.look = raw[off::Sight_Look] != 0;
    out.shown = raw[off::Sight_Shown] != 0;
    std::memcpy(&out.x, &raw[off::Sight_Place], 4);
    std::memcpy(&out.y, &raw[off::Sight_Place + 4], 4);
    std::memcpy(&out.range, &raw[off::Sight_Range + 4], 4);
    return true;
}

// Decides when to hide. The flat sight may only go while the add-on is really
// drawing its own: `drawing(now)` is called by the present thread each frame
// the world marker path ran without a fault, `tick(m, now)` by the game thread.
// If the present side stops for longer than `grace`, the game's sight returns.
class Gate {
    int checked{-1};  // -1 not yet, 0 other build, 1 supported
    std::atomic<int64_t> alive{};  // last drawing(), in the caller's clock; 0 = never
    State last{State::absent};
public:
    static constexpr int64_t grace = 500'000'000;  // ns
    void drawing(int64_t now) noexcept { alive.store(now > 0 ? now : 0, std::memory_order_relaxed); }
    void stopped() noexcept { alive.store(0, std::memory_order_relaxed); }
    // `now` may be a little behind the last drawing(): the two threads read the same clock at different moments.
    [[nodiscard]] bool wants(int64_t now) const noexcept {
        const int64_t seen = alive.load(std::memory_order_relaxed);
        return seen > 0 && now - seen <= grace && seen - now <= grace;
    }
    State tick(const mem::Memory& m, int64_t now) noexcept {
        if (checked < 0) checked = lockhud::supported(m) ? 1 : 0;  // qualified: mem::supported is found too
        if (checked != 1) return last = State::absent;
        return last = lockhud::set(m, wants(now));
    }
    [[nodiscard]] State current() const noexcept { return last; }
    [[nodiscard]] bool usable() const noexcept { return checked == 1; }
};

}  // namespace ac6::lockhud
