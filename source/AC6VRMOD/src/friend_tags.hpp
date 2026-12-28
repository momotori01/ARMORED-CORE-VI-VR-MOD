#pragma once
// The friends in the world, for the name and the AP of each of them.
//
//   co-op    put() about 20 times a second or more often: everybody who flies with us in this mission.
//   markers  all(): what to write. foot(): where that AC stands, read in the same frame as the camera; without an AC on
//            this PC (`chr` 0, `heard`) where its owner says that it is. Nobody (the game has taken the AC away since
//            then): draw nothing.
//
// The AP is what its owner's PC says. The AC here does not lose any by itself.
// Any thread. The name is the one on Steam: it may be Japanese, it may be empty for a moment.
#include "coop_origin.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

namespace ac6::friendtags {
struct Tag {
    uintptr_t chr{};            // 0: nobody
    uint64_t handle{};          // of that character, to see that it is still the same one
    std::wstring name;          // at most 32 characters
    int ap{}, full{};           // full 0: not known
    bool down{};                // shot down, and may be rebooted
    bool silent{};              // nothing was heard from its owner for a second or more: the AP may be old
    int reboot{-1};             // while it is down: how far its reboot standby is, 0 .. 100. -1: not known
    bool heard{};               // it flies here, and `at` is known: also while there is no AC of it on this PC
    std::array<float, 3> at{};  // its feet as its owner tells them, on the map (coop_origin.hpp)
    bool operator==(const Tag&) const = default;
};
inline constexpr size_t kMost = 3;
using Tags = std::array<Tag, kMost>;
class Board {
public:
    void put(Tags t) {
        for (auto& a : t) if (a.name.size() > 32) a.name.resize(32);
        const std::scoped_lock hold(lock);
        now = std::move(t);
    }
    [[nodiscard]] Tags all() const { const std::scoped_lock hold(lock); return now; }
private:
    mutable std::mutex lock;
    Tags now;
};
inline Board& board() { static Board b; return b; }
// The point on the ground between its feet.
[[nodiscard]] inline std::optional<mem::Vec3> foot(const mem::Memory& m, const Tag& t) noexcept {
    if (!t.chr && t.heard) return std::isfinite(t.at[0] + t.at[1] + t.at[2]) ? std::optional(coopplace::Origin(m).here(mem::Vec3{t.at[0], t.at[1], t.at[2]})) : std::nullopt;
    if (!t.chr || !t.handle || mem::getOr(m, t.chr + 0x08, uint64_t{}) != t.handle) return {};
    const auto pose = mem::physicsPose(m, t.chr);
    if (!pose || !std::isfinite(pose->position.x + pose->position.y + pose->position.z)) return {};
    return pose->position;
}
}  // namespace ac6::friendtags
