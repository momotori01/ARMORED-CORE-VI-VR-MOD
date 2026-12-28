#pragma once
// Where somebody who is left behind a shut way is set down: on ground that is there now, with room for an AC, on the friends'
// side of whatever has shut, and away from the enemies. Pure: what the map says comes in through a probe. docs/coop_catch_up.md
//
// A friend's path is good ground when he walks it, but a floor may have fallen since, a door may have come down on it, and
// what he flew over may be an abyss. So every place is looked at again at the moment somebody is to be put there.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ac6::catchup {
struct Vec3 { float x{}, y{}, z{}; };
[[nodiscard]] inline float apart(const Vec3& a, const Vec3& b) noexcept { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
[[nodiscard]] inline bool sane(const Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::fabs(v.x) < 1e6f && std::fabs(v.y) < 1e6f && std::fabs(v.z) < 1e6f; }

struct Move { Vec3 at; float yaw{}; bool turn{}; uint64_t to{}; bool blind{}; };   // turn: yaw is the way on (radians, 0 = +z, as the game counts);
                                                                                   // to: whose path; blind: the map there is not known here
struct Spot {
    enum class Kind : uint8_t { walked, beside, flown };     // stood on by a friend; next to where one is now; passed in the air
    Kind kind{};
    Vec3 at;
    float yaw{};
    bool turn{};
    Vec3 next;                                               // the friend's next step from there: nothing may stand between
    uint64_t to{};
};
struct Floor { float y{}; bool steep{}; };                   // the first thing below
namespace room {
inline constexpr float kEye = 4, kHead = 9, kSide = 4;       // m: the middle of an AC, above it, beside it
inline constexpr float kStep = 3, kBump = 1, kDeep = 100;    // m: how far below, how far above the floor may be; under a flight
inline constexpr float kBeside = 12, kSight = 60, kFar = 300;// m between two ACs; "is inside, too"; the map may not be there yet
inline constexpr uint64_t kPatience = 4000, kLate = 12000;   // ms until less is good enough, twice
inline constexpr float kFoe[3]{30, 20, 12};                  // m from an enemy, by patience
inline constexpr float kApart[3]{11.5f, 11.5f, 6};           // ... and from another AC
inline constexpr float kDoorway = 10;                        // m by which a step outside is nearer, to somebody who is outside
inline constexpr size_t kLooks = 24;                         // steps of one friend that are looked at
}
struct Need {
    bool asked{};                                            // somebody is to be moved now
    bool down{};                                             // shot down: he cannot catch himself, so only onto the ground
    int patience{};                                          // 0, 1, 2
    size_t before{};                                         // how many others take a place before him
    Vec3 own;
    std::vector<Spot> spots;                                 // the best first
    std::vector<Vec3> inside, outside;                       // the friends' ways on either side of what shut
};

// Is he on the friends' side already? Nothing stands between him and their nearest step inside, and none of the steps before
// the gate is much nearer: a way may be shut by something that only holds an AC back. His first step inside is up to one and a
// half ACs further on than the place where the way opened, and what shuts comes down an AC behind that place: so much is not "nearer".
// Probe: optional<Floor> floor(top, depth); bool open(a, b); float foe(at), the distance of the nearest one.
template<class Probe> [[nodiscard]] bool isInside(const Need& n, Probe&& map) {
    const auto nearest = [&](const std::vector<Vec3>& all) {
        const Vec3* best{};
        for (const auto& v : all) if (!best || apart(v, n.own) < apart(*best, n.own)) best = &v;
        return best;
    };
    const auto in = nearest(n.inside), out = nearest(n.outside);
    if (!in || apart(*in, n.own) > room::kSight || (out && apart(*out, n.own) + room::kDoorway < apart(*in, n.own))) return false;
    return map.open(Vec3{n.own.x, n.own.y + room::kEye, n.own.z}, Vec3{in->x, in->y + room::kEye, in->z});
}
template<class Probe> [[nodiscard]] std::optional<Move> choose(const Need& n, Probe&& map) {
    using namespace room;
    using Kind = Spot::Kind;
    bool known = false;                                      // the map is there: some floor was hit
    std::vector<Vec3> taken;
    const auto up = [](const Vec3& v, float y) { return Vec3{v.x, v.y + y, v.z}; };
    const int patience = std::clamp(n.patience, 0, 2);
    for (const auto& s : n.spots) {
        if (s.kind == Kind::flown && !patience) continue;
        const bool stands = s.kind != Kind::flown;
        const auto floor = map.floor(up(s.at, kEye), kEye + (stands ? kStep : kDeep));
        known = known || floor.has_value();
        if (!floor || floor->steep || floor->y > s.at.y + kBump) continue;
        if (map.foe(s.at) < kFoe[patience]) continue;
        Move m{s.at, s.yaw, s.turn, s.to};
        if (stands || n.down) m.at.y = floor->y;
        if (!map.open(up(m.at, kBump), up(m.at, kHead)) || !map.open(up(s.next, kEye), up(m.at, kEye))) continue;
        if (s.kind == Kind::beside && !(map.open(up(m.at, kEye), up({m.at.x + kSide, m.at.y, m.at.z}, kEye)) && map.open(up(m.at, kEye), up({m.at.x - kSide, m.at.y, m.at.z}, kEye)) &&
                                       map.open(up(m.at, kEye), up({m.at.x, m.at.y, m.at.z + kSide}, kEye)) && map.open(up(m.at, kEye), up({m.at.x, m.at.y, m.at.z - kSide}, kEye)))) continue;
        if (std::any_of(taken.begin(), taken.end(), [&](const Vec3& t) { return apart(t, m.at) < kApart[patience]; })) continue;
        taken.push_back(m.at);
        if (taken.size() > n.before) return m;               // fewer places than ACs: the ones before him are in soon, and then it is his turn
    }
    // Nothing at all below: too far away for this PC to have the map there. What a friend has stood on is trusted then, but not at once:
    // a floor may have fallen behind him, and then he stands on the next one soon. Close by, nothing below means that nothing is there any more.
    if (known || !patience) return {};
    taken.clear();
    for (const auto& s : n.spots) {
        if (s.kind != Kind::walked || apart(s.at, n.own) <= kFar || map.foe(s.at) < kFoe[patience]) continue;
        if (std::any_of(taken.begin(), taken.end(), [&](const Vec3& t) { return apart(t, s.at) < kApart[patience]; })) continue;
        taken.push_back(s.at);
        if (taken.size() > n.before) return Move{s.at, s.yaw, s.turn, s.to, true};
    }
    return {};
}
}  // namespace ac6::catchup
