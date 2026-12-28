#pragma once
// OWN HEAD, a setting (docs/body_camera.md): 0 SHOW, the first value; 1 HIDE, the own AC's head is left out of the
// pilot's own picture together with the core (ac6_parts.hpp, CoreSwitch::take). Its shadow stays, and a friend sees
// it either way. The camera hook asks at every write, so a change counts at once.
#include <windows.h>
#include <atomic>

namespace ac6::ownhead {
inline constexpr const char* kName = "HIDE_HEAD";  // in AC6VR.cockpit.ini
[[nodiscard]] constexpr bool parse(const wchar_t* text, unsigned long size) noexcept { return size == 1 && text[0] == L'1'; }
[[nodiscard]] inline std::atomic<bool>& chosen() noexcept {
    static std::atomic<bool> hide{[] {
        wchar_t text[4]{};
        // The launcher looks for this name in the add-on before it offers the setting: it stays written out.
        return parse(text, GetEnvironmentVariableW(L"AC6VR_HIDE_HEAD", text, 4));
    }()};
    return hide;
}
[[nodiscard]] inline bool hidden() noexcept { return chosen().load(std::memory_order_relaxed); }
inline void choose(bool hide) noexcept { chosen().store(hide, std::memory_order_relaxed); }
}  // namespace ac6::ownhead
