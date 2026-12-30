#pragma once
// A run of the game that nobody listens to: AC6VR_SILENT_RUN=1, set by the tools of the tests and by nothing else. The user sits at this PC while they run
// in the background. The whole output of the game's sound engine stands at nought, in its memory only; the next start is as loud as ever.
// Not by the mixer of Windows: that keeps a program's mute for its next start, and then the user's own game would be silent.
#include <windows.h>
#include <cstdint>
#include <cwchar>
#include "master_volume.hpp"

namespace ac6::silentrun {
[[nodiscard]] inline bool on() {
    static const bool is = [] { wchar_t v[3]{}; return GetEnvironmentVariableW(L"AC6VR_SILENT_RUN", v, 3) == 1 && v[0] == L'1'; }();
    return is;
}
// AC6VR_SILENT_LEVEL=0.0001: that much is left instead of nothing, for a tool that records this program's own output and brings it back to its size. Nobody
// hears it. More than a thousandth is not taken.
[[nodiscard]] inline float left() {
    static const float is = [] { wchar_t v[16]{}; const auto n = GetEnvironmentVariableW(L"AC6VR_SILENT_LEVEL", v, 16); const float f = n && n < 16 ? wcstof(v, nullptr) : 0; return f > 0 && f <= .001f ? f : 0.f; }();
    return is;
}
// Every picture. Once a second it is said again: the engine begins anew when the headphones change. True the first time it has been taken.
inline bool step(uint64_t now) {
    static const auto set = reinterpret_cast<mastervolume::Output::Set>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(nullptr), "?SetOutputVolume@SoundEngine@AK@@YA?AW4AKRESULT@@_KM@Z")));
    static const auto ready = boot::Engine::of(GetModuleHandleW(nullptr)).initialized;
    static uint64_t last{};
    static bool taken{};
    if (!set || !ready || !ready() || (taken && now - last < 1000)) return false;
    last = now;
    const bool first = !taken;
    taken = set(0, left()) == 1 || taken;
    return first && taken;
}
}  // namespace ac6::silentrun
