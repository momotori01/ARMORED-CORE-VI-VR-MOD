#pragma once
// The UI is drawn once a frame, by the game's own run of it.
//
// The second eye is the frame's command lists run again (replay_stereo.cpp). Part of the UI are pictures the UI
// makes once and keeps (a blurred bar of the FCS circle: 128x160). It makes the kept picture from a raw one of the
// frame before, and later in the same frame draws the next bar into that raw one's texture. In the second run the
// raw one is therefore the next bar already, and the kept picture becomes the wrong bar for as long as it is kept:
// the left bar where the right one belongs. Read from 293 recorded frames, 16 of them in the act (2026-12-23);
// seen in 6 panels of 7 and 5 of 6 with both eyes, in 0 of 20 without the second run.
//
// The UI's list draws nothing but the UI (293 frames of 293), and its first 40 draws go to the panel (hud.cpp).
// So once a list has bound the panel, its draws, clears and discards stay out of the second run: the panel is
// head-locked and the same for both eyes, and the kept pictures stay as the game made them.
// Barriers, state and uploads are recorded as before.
// AC6VR_HUD_REPLAY=1 brings the old way back, to compare.
#include <windows.h>
#include <atomic>
#include <cstdint>

namespace ac6::hudgate {

// The commands that matter, by their place in ID3D12GraphicsCommandList's table.
enum : int { drawInstanced = 12, drawIndexed = 13, setTargets = 46, clearTarget = 48, discard = 51, indirect = 59,
             beginPass = 68, endPass = 69 };
template <int Slot>
inline constexpr bool watched = Slot == drawInstanced || Slot == drawIndexed || Slot == setTargets || Slot == clearTarget ||
                                Slot == discard || Slot == indirect || Slot == beginPass || Slot == endPass;

inline std::atomic<uint64_t> panel[2]{};          // the panel's render target views (CPU descriptor handles)
inline std::atomic<unsigned long long> left{};    // commands kept out of the second run, for the log
inline std::atomic<unsigned long long> kept{};    // those of them that were not for the panel: the kept pictures

// One recording of one command list. It lives with the list's shadow, so a list that starts over starts clean.
// Only the recording thread touches it.
struct List {
    bool ui{};       // it has bound the panel
    bool onPanel{};  // what it draws to now
    bool pass{};     // a render pass whose beginning was left out
};

inline bool enabled() {
    static const bool on = [] {
        wchar_t v[4]{};
        return !(GetEnvironmentVariableW(L"AC6VR_HUD_REPLAY", v, 4) == 1 && v[0] == L'1');
    }();
    return on;
}

// hud.cpp: the panel's textures were made (or, with zeros, are going away).
inline void own(uint64_t black, uint64_t white) {
    panel[0].store(black, std::memory_order_relaxed);
    panel[1].store(white, std::memory_order_relaxed);
}
inline bool isPanel(uint64_t view) {
    return view && (view == panel[0].load(std::memory_order_relaxed) || view == panel[1].load(std::memory_order_relaxed));
}

// replay_stereo.cpp, for every watched command as it is recorded: true when it must not be recorded for the second
// eye. `view` is the first render target of a binding or a pass, or the target of a clear.
template <int Slot>
inline bool leaveOut(List& l, uint64_t view = 0) {
    static_assert(watched<Slot>);
    if (!enabled()) return false;
    if constexpr (Slot == setTargets || Slot == beginPass) {
        l.onPanel = isPanel(view);
        l.ui |= l.onPanel;
        if constexpr (Slot == setTargets) return false;     // harmless, and the state stays as the game set it
        else return l.pass = l.ui;                          // a pass may clear or discard as it begins
    } else if constexpr (Slot == endPass) {
        const bool out = l.pass;
        l.pass = false;
        return out;
    } else {
        // The panel's own clears come before it is first bound.
        const bool own = Slot == clearTarget ? isPanel(view) : l.onPanel;
        if (!own && !l.ui) return false;
        left.fetch_add(1, std::memory_order_relaxed);
        if (!own) kept.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
}

} // namespace ac6::hudgate
