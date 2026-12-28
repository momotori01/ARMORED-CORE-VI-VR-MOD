#pragma once
// Whose D3D12 call is it: the game's, or one of a module that draws for itself inside this process (OFXR Bridge)?
//
// The second eye is made by running the game's command lists again (ReplayStereo). Its hooks are in D3D12's own code, so
// they see every caller, and they take a call for the game's unless it comes inside our present (t_inErvrPresent). A layer
// between us and the headset has threads of its own, and it also works on the present thread outside that scope (while
// the session is made). Taken for the game's, its lists get a copy that is run a second time, its fence signals on the
// game's queue are held back until the next present, and its submissions move the mark that tells this frame's constant
// buffers from the next frame's (g_cbvAtLastExec).
//
// Not asked of the thread: a thread of the system's pool runs the layer's work now and somebody else's later, and the
// present thread is the game's and the layer's in turn. Asked of the call: the address a hooked D3D12 function returns to.
// The layer calls D3D12 from its own code (FidelityFX is linked into its DLL), so that address is inside its DLL.
//
//   Scope in{t_inErvrPresent, _ReturnAddress(), What::submit};   first line of HkExec, HkSignal, HkCreateList, Reset
//
// makes such a call look like one of our own present for as long as the hook runs: the path ERVR's and the runtime's
// work takes in every frame already. Nothing else changes. Nothing is marked while no such module is loaded: one load.
//
// The valve: should such a module hook D3D12 itself after us, every call would return into it and nothing would be the
// game's any more. When a hundred and twenty presents in a row saw submissions of such modules and none of the game,
// the guard lets go for the rest of the run (the state before it), and text() says so.
#include <windows.h>
#include <intrin.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <iterator>

namespace ac6::foreign {

// The first is ours (frame_layer.hpp, kDll). The others are OFXR's own parts that draw, should a player's copy use them;
// the second name is a guess at a build without diagnostics.
inline constexpr const wchar_t* kModules[] = {
    L"XR_APILAYER_XRFrameBridge_diagnostic.dll", L"XR_APILAYER_XRFrameBridge.dll",
    L"ofxr_amd_fidelityfx_framegeneration_dx12.dll", L"XR_APILAYER_OFXR_foveated.dll"};
inline constexpr unsigned kNamed = unsigned(std::size(kModules));
inline constexpr unsigned kSlots = kNamed + 2;      // two more for set(): a module found another way, and the test
inline constexpr unsigned kValve = 120;             // presents

enum class What : uint8_t { made, reset, submit, signal, count };

// A module's code in one word, so that a reader never sees half of a change: the page of its first byte and its pages.
[[nodiscard]] constexpr uint64_t pack(uintptr_t base, size_t size) noexcept {
    const uint64_t pages = (uint64_t(size) + 4095) >> 12;
    return base && size && !(base & 4095) && pages < (1u << 24) ? ((uint64_t(base) >> 12) << 24) | pages : 0;
}
[[nodiscard]] constexpr bool holds(uint64_t word, uintptr_t address) noexcept {
    const uint64_t page = uint64_t(address) >> 12, first = word >> 24;
    return word && page >= first && page - first < (word & 0xFFFFFF);
}

struct State {
    std::atomic<uint64_t> code[kSlots]{};
    std::atomic<unsigned> marked{};                         // how many of them are set
    std::atomic<bool> open{};                               // the valve
    std::atomic<unsigned> calls[size_t(What::count)]{};     // of such modules, outside our present, since text()
    std::atomic<unsigned> theirs{}, games{};                // submissions since presented()
    unsigned streak{};                                      // present thread
    uint64_t swept{};
};
inline State state;

inline void set(unsigned slot, uint64_t word) noexcept {
    if (slot >= kSlots) return;
    state.code[slot].store(word, std::memory_order_relaxed);
    unsigned n = 0;
    for (const auto& c : state.code) n += c.load(std::memory_order_relaxed) != 0;
    state.marked.store(n, std::memory_order_release);
}
// The module is kept from going away while its header is read.
[[nodiscard]] inline uint64_t image(const wchar_t* name) noexcept {
    HMODULE module{};
    if (!GetModuleHandleExW(0, name, &module) || !module) return 0;
    const auto* at = reinterpret_cast<const unsigned char*>(module);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(at + reinterpret_cast<const IMAGE_DOS_HEADER*>(at)->e_lfanew);
    const uint64_t word = pack(uintptr_t(at), nt->OptionalHeader.SizeOfImage);
    FreeLibrary(module);
    return word;
}
// After each instance is made (frame_layer.hpp, with). From the present only while one of them is there: it may have loaded
// another of the names since, or be gone. Asking for a module waits for the loader's lock, which a thread that loads a DLL
// holds; without such a layer the presenting thread never asks.
inline void sweep() noexcept {
    for (unsigned i = 0; i < kNamed; ++i) set(i, image(kModules[i]));
}
[[nodiscard]] inline bool within(const void* address) noexcept {
    if (!state.marked.load(std::memory_order_acquire)) return false;
    for (const auto& c : state.code)
        if (holds(c.load(std::memory_order_relaxed), uintptr_t(address))) return true;
    return false;
}
// True: not the game's. `caller` is _ReturnAddress() of the hook itself.
[[nodiscard]] inline bool note(const void* caller, What what) noexcept {
    auto& s = state;
    if (!s.marked.load(std::memory_order_acquire)) return false;
    const bool theirs = within(caller);
    if (theirs) {
        s.calls[size_t(what)].fetch_add(1, std::memory_order_relaxed);
        if (what == What::submit) s.theirs.fetch_add(1, std::memory_order_relaxed);
    } else if (what == What::submit) s.games.fetch_add(1, std::memory_order_relaxed);
    return theirs && !s.open.load(std::memory_order_relaxed);
}
// Present thread, once per present.
inline void presented(uint64_t nowMs) noexcept {
    auto& s = state;
    if (!s.marked.load(std::memory_order_relaxed)) { s.streak = 0; return; }
    if (nowMs - s.swept >= 1000) { s.swept = nowMs; sweep(); }
    const unsigned game = s.games.exchange(0, std::memory_order_relaxed), theirs = s.theirs.exchange(0, std::memory_order_relaxed);
    if (game) s.streak = 0;
    else if (theirs && ++s.streak >= kValve) s.open.store(true, std::memory_order_relaxed);
}
// A line for the log, and the counts start again. 0: nothing to say.
inline int text(char* out, size_t size) noexcept {
    auto& s = state;
    unsigned n[size_t(What::count)]{}, all = 0;
    for (size_t i = 0; i < size_t(What::count); ++i) all += n[i] = s.calls[i].exchange(0, std::memory_order_relaxed);
    const bool open = s.open.load(std::memory_order_relaxed);
    if (!all && !open) return 0;
    return std::snprintf(out, size, "Not the game's D3D12 calls (the layer's own): lists made=%u reset=%u submissions=%u signals=%u, "
                                    "modules=%u%s", n[0], n[1], n[2], n[3], s.marked.load(std::memory_order_relaxed),
                         open ? ", GUARD OFF: every submission came from such a module (does it hook D3D12?)" : "");
}

// For as long as the hook runs, a call of such a module counts as inside our present.
class Scope {
    bool* flag_{};
public:
    Scope(bool& inside, const void* caller, What what) noexcept {
        if (inside || !note(caller, what)) return;
        inside = true;
        flag_ = &inside;
    }
    ~Scope() { if (flag_) *flag_ = false; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    [[nodiscard]] bool theirs() const noexcept { return flag_ != nullptr; }
};

}  // namespace ac6::foreign
