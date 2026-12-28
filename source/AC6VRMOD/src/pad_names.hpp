#pragma once
// What a Y of the gamepad is called on the device in the player's hands, for the line at the title that says how the lobby is opened there
// (pause_menu_layer.hpp). Which control it is: controllers.hpp, MenuPad; tests/menu_stick.cpp presses the one that is named here.
#include <atomic>
#include <cstdint>
#include <string_view>

namespace ac6::padnames {
// y: a gamepad, and a Touch, whose left hand has the only Y. leftB: an Index has an A and a B on either hand, and the left B is the Y.
// padUp: a Vive wand or WMR, where the right trackpad stands for A, B, X and Y. key: C of the keyboard.
enum class Opens : uint8_t { y, leftB, padUp, key };
[[nodiscard]] constexpr bool leftB(std::string_view profile) noexcept { return profile == "/interaction_profiles/valve/index_controller"; }
// The left hand holds such a one: said by xr.cpp whenever the runtime names the controllers.
inline std::atomic<bool>& leftIsB() noexcept { static std::atomic<bool> on; return on; }
// `keys`: the keyboard was used last. `pad`: the gamepad is played with, and not the hands. `wand`: controllers::padForButtons().
[[nodiscard]] constexpr Opens opens(bool keys, bool pad, bool wand, bool left) noexcept {
    return keys ? Opens::key : pad ? Opens::y : wand ? Opens::padUp : left ? Opens::leftB : Opens::y;
}
[[nodiscard]] constexpr std::wstring_view name(Opens o, bool ja) noexcept {
    return o == Opens::y ? L"Y" : o == Opens::leftB ? ja ? L"左コントローラーの B" : L"B on the left controller" :
           o == Opens::padUp ? ja ? L"右トラックパッド上" : L"Right trackpad, upper part" : ja ? L"C キー" : L"C key";
}
}  // namespace ac6::padnames
