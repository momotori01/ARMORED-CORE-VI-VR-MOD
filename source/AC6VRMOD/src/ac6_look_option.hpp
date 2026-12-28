#pragma once
#include "ac6_mem.hpp"
#include <optional>

// The game's options CAMERA UP / DOWN and CAMERA LEFT / RIGHT (texts 412001, 412002): NORMAL or REVERSE, for a gamepad.
// 0x1411956C0 and 0x141195590 turn the right stick into the camera's turn. Each multiplies its axis by -1 when its byte
// in the option object is 0, by 1 otherwise. Read only.
namespace ac6::lookoption {
namespace rva { constexpr uintptr_t GameDataMan = 0x4E03A08; }
namespace off { constexpr uintptr_t Options = 0xA8, LeftRight = 0x13, UpDown = 0x14; }
struct Reversed {
    bool leftRight{}, upDown{};
    bool operator==(const Reversed&) const = default;
};
[[nodiscard]] inline std::optional<Reversed> read(const mem::Memory& m) noexcept {
    const auto man = m.base() ? mem::ptr(m, m.base() + rva::GameDataMan) : 0;
    const auto options = man ? mem::ptr(m, man + off::Options) : 0;
    uint8_t x{}, y{};
    // Anything but the two values the menu can set is another object than the one meant here.
    if (!options || !mem::get(m, options + off::LeftRight, x) || !mem::get(m, options + off::UpDown, y) || x > 1 || y > 1) return {};
    return Reversed{x == 0, y == 0};
}
}  // namespace ac6::lookoption
