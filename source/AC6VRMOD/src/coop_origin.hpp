#pragma once
// Places as the PCs of a squad tell them to each other, and as they are kept for longer than one update.
//
// The game counts places from an origin, and moves that origin by steps of 256 m when the own AC gets far away from it
// (ac6_origin.hpp). Every place of this world has other numbers then, from one update to the next, and every PC does this
// for itself. A place that was sent or kept as it stands in memory would be 256 m off. So:
//
//   map()   what is sent, and what is kept: with the origin added, the same on every PC and for the whole mission
//   here()  what is read from the game or written to it, at the moment it is used
//
// While the game is at it, some of the world is moved and some is not: moves(). Nobody reads or writes a place then.
//
// Ways from one place to another, directions and headings are the same in both. Where the origin could never be read both
// are the same, as before.
#include "ac6_origin.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <optional>

namespace ac6::coopplace {
[[nodiscard]] inline bool moves(const mem::Memory& m) noexcept {
    // The base map of the mission whose origin was read last. Missions start kilometres away from it: one PC that took
    // it for 0 for a moment would tell and do nonsense, so nothing at all is done until it can be read again.
    static std::atomic<uint32_t> known{~0u};
    uintptr_t field = 0;
    uint32_t block = ~0u;
    uint8_t on = 0;
    if (!mem::get(m, m.base() + origin::rva::Field, field) || !field || !mem::get(m, field + origin::off::Field_Block, block)) return known != ~0u;
    if (mem::get(m, field + origin::off::Field_Asked, on) && on) return true;
    if (!origin::now(m)) return known == block;
    known = block;
    return false;
}
class Origin {
public:
    explicit Origin(const mem::Memory& m) noexcept : at(origin::now(m).value_or(mem::Vec3{})) {}
    [[nodiscard]] mem::Vec3 map(const mem::Vec3& p) const noexcept { return {p.x + at.x, p.y + at.y, p.z + at.z}; }
    [[nodiscard]] mem::Vec3 here(const mem::Vec3& p) const noexcept { return {p.x - at.x, p.y - at.y, p.z - at.z}; }
    [[nodiscard]] std::array<float, 3> here(const std::array<float, 3>& p) const noexcept { return {p[0] - at.x, p[1] - at.y, p[2] - at.z}; }
private:
    mem::Vec3 at;
};
// For whoever looks from another thread than the game's. What it has read may be from before and after the move, half and
// half, although moves() says no again: the place is off by a whole step then, for that one look. So a place that is
// further away than anything flies between two looks is believed at the second look only.
class Steady {
public:
    static constexpr float kFar = 100;                         // m; the origin goes by 256
    // False: not this time. `moving`: moves(), asked after the place was read.
    [[nodiscard]] bool step(const mem::Vec3& p, bool moving = false) noexcept {
        if (moving) return false;
        const bool ok = !last || std::hypot(p.x - last->x, p.y - last->y, p.z - last->z) <= kFar;
        last = p;
        return ok;
    }
private:
    std::optional<mem::Vec3> last;
};
}  // namespace ac6::coopplace
