#pragma once
// AC6VR_BACKGROUND=1 (2026-12-22): a whole offline run stays behind other
// windows. AC6VRBoot.dll tells the game it is in front, keeps its window at
// the bottom and isolates every physical keyboard, mouse and controller
// (docs/mock.md). The add-on's own synthetic input (reviewed DirectInput
// keyboard steps, the game-local pad) then needs no real foreground: the game
// window counts as focused, and the user's activity on the desktop is not an
// input to the game.
#include <windows.h>
#include <cwchar>

namespace ac6::background {
inline bool active() noexcept {
    static const bool on=[]{
        wchar_t flag[4]{},mode[16]{};
        return GetEnvironmentVariableW(L"AC6VR_BACKGROUND",flag,4)==1 && flag[0]==L'1' &&
               GetEnvironmentVariableW(L"AC6VR_OFFLINE_PROFILE",mode,16) &&
               (!wcscmp(mode,L"mock") || !wcscmp(mode,L"motion") ||
                // The desktop cockpit in --test-headset: there is no test headset that would answer for the window.
                (!wcscmp(mode,L"replay") && GetEnvironmentVariableW(L"AC6VR_TEST_HEADSET",nullptr,0)>1 &&
                 GetEnvironmentVariableW(L"AC6VR_DISPLAY",flag,4)==1 && flag[0]==L'1'));
    }();
    return on;
}
// A window of this process that is not minimized. GetWindowThreadProcessId
// returns 0 for a handle that is not a window (no IsWindow: the CPU tests
// fake only the calls the foreground check makes, trainer_boot).
inline bool ours(HWND w) noexcept {
    DWORD pid=0;
    return w && GetWindowThreadProcessId(w,&pid) && pid==GetCurrentProcessId() && !IsIconic(w);
}
// Foreground test for the add-on's own input paths. expected=nullptr: any
// window of this process. Outside a background run: the real foreground.
inline bool focused(HWND expected) noexcept {
    if(active()) return expected ? ours(expected) : true;
    const HWND w=GetForegroundWindow();
    return ours(w) && (!expected || expected==w);
}
}  // namespace ac6::background
