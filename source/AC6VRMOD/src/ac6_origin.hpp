#pragma once
// Where the game's world has its origin now.
//
// The game keeps places as floats counted from an origin, and moves that origin when the own AC is more than 4096 m away
// from it on one axis: every place of the world (characters, map, cameras, physics) then gets the same whole number of
// 256 m steps added, so that the own AC is less than 256 m away again. It happens while a mission is loaded and at any
// time while it is played, by itself on every PC. A place kept from before, or sent by another PC, is off by those steps.
//
// The game's own way to "where is this on the map" (0x1407463C0): the place minus the origin of the map block. The block
// is the one of the mission's base map; every PC of a sortie has the same. Notes: build/tmp/ws-fit/origin/ORIGIN.md
#include "ac6_mem.hpp"
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace ac6::origin {
namespace rva { constexpr uintptr_t Field = 0x4E139A8; }                    // -> the field area; null outside of one
namespace off {
constexpr uintptr_t Field_World = 0x18, Field_Block = 0x28;                 // the block of the base map: 0xAABBCCDD = mAA_BB_CC_DD
constexpr uintptr_t Field_Asked = 0x281, Field_Move = 0x290;                // a move is under way; what it adds, 4 floats
constexpr uintptr_t World_Count = 0x43C8, World_Blocks = 0x43D0;            // every block the game knows (56)
constexpr uintptr_t Block_Info = 0x08, Info_Number = 0x08, Info_Origin = 0x60, Info_Loaded = 0xA1;
constexpr uintptr_t kBlockSize = 0x740;
}  // namespace off
constexpr float kStep = 256, kFar = 4096;                                   // m

namespace detail {
[[nodiscard]] inline uintptr_t blockInfo(const mem::Memory& m) noexcept {
    uintptr_t field = 0, world = 0, blocks = 0; uint32_t block = ~0u; int32_t count = 0;
    if (!mem::get(m, m.base() + rva::Field, field) || !field || !mem::get(m, field + off::Field_Block, block) || block == ~0u ||
        !mem::get(m, field + off::Field_World, world) || !world || !mem::get(m, world + off::World_Count, count) || count < 1 || count > 512 ||
        !mem::get(m, world + off::World_Blocks, blocks) || !blocks) return 0;
    const auto at = [&](int32_t i) noexcept -> uintptr_t {
        uintptr_t one = 0; uint32_t number = 0; uint8_t loaded = 0;
        return mem::get(m, blocks + off::kBlockSize * static_cast<uintptr_t>(i) + off::Block_Info, one) && one && mem::get(m, one + off::Info_Number, number) &&
            number == block && mem::get(m, one + off::Info_Loaded, loaded) && loaded ? one : 0;
    };
    static std::atomic<int32_t> last{0};                                    // where it was found: the same block for a whole mission
    if (const int32_t i = last.load(std::memory_order_relaxed); i < count) if (const uintptr_t found = at(i)) return found;
    for (int32_t i = 0; i < count; ++i) if (const uintptr_t found = at(i)) { last.store(i, std::memory_order_relaxed); return found; }
    return 0;
}
}  // namespace detail

// What has to be added to a place in memory so that it is the same on every PC and for the whole mission: the place on the
// map. Nothing while no map is loaded, and for a value that the game would never put there.
[[nodiscard]] inline std::optional<mem::Vec3> now(const mem::Memory& m) noexcept {
    mem::Vec3 o{};
    if (const uintptr_t block = detail::blockInfo(m); !block || !mem::get(m, block + off::Info_Origin, o)) return {};
    for (const float v : {o.x, o.y, o.z}) if (!std::isfinite(v) || std::fabs(v) > 1e6F || std::remainder(v, kStep) != 0) return {};
    return mem::Vec3{0 - o.x, 0 - o.y, 0 - o.z};
}
}  // namespace ac6::origin
