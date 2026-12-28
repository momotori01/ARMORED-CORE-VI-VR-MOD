#pragma once
// What another pilot aims at, the rounds in the weapons and the strain, as they go with the movement (Place).
// docs/coop_game_link.md chapter 4.
//
// The PC of the pilot who is shot at decides whether a shot has hit. So the shooter's AC there must aim at where that
// pilot is there, not at where the shooter saw the AC a moment ago: a packet names the target, and gives the points the
// game aims at as a distance from that target. The receiver adds the place the target has in its own world. The lead over
// a moving target is in that distance, so it stays. Without a target the points go with the shooter's own AC.
#include "coop_friendly_fire.hpp"
#include <algorithm>
#include <cmath>

namespace ac6::cooppartner {
namespace off {
    constexpr uint32_t Chr_AimPoint   = 0x1C0;       // float4, where the weapons point
    constexpr uint32_t Chr_ShotPoint  = 0x1E0;       // float4, a target without a handle
    constexpr uint32_t Chr_HasPoint   = 0x1F0;       // byte: Chr_ShotPoint counts
    constexpr uint32_t Chr_LockOffset = 0x2E0;       // float4, from the lock point of the target
    constexpr uint32_t Flag_Bits      = 0x010;       // int32 inside Mod_ActionFlag: bit 6 = Flag_Point counts
    constexpr uint32_t Flag_Point     = 0x430;       // float4
    constexpr uint32_t Weapon_First   = 0x010, Weapon_Size = 0x480;  // inside Mod_Weapon: both arms, both shoulders, ...
    constexpr uint32_t Weapon_Modes   = 0x260;       // int32, 0 = no weapon
    constexpr uint32_t Weapon_Mode    = 0x264;       // int32
    constexpr uint32_t Weapon_Loaded  = 0x098;       // int32, + mode * 0x110
    constexpr uint32_t Weapon_Spare   = 0x09C;       // int32, below 0 = endless
    constexpr uint32_t Gauge_Quick    = 0x128;       // int32, inside Mod_Damage: strain that goes soon
    constexpr uint32_t Gauge_Lasting  = 0x12C;       // float
    constexpr uint32_t Gauge_Strain   = 0x130;       // int32, all of it
    constexpr uint32_t Gauge_Stagger  = 0x138;       // float, seconds left of the second half
    constexpr uint32_t Gauge_Full     = 0x1D8;       // byte, the first half
}
using Float3 = std::array<float, 3>;
[[nodiscard]] inline bool within(const Float3& v, float most) noexcept {
    return std::all_of(v.begin(), v.end(), [&](float f) { return std::isfinite(f) && std::fabs(f) <= most; });
}

struct Aim {
    enum class At : uint8_t { Ahead, Pilot, Thing };             // nothing locked, a pilot of the squad, an enemy of the map
    uint64_t who{};                                              // the pilot's number on Steam, or the handle
    Float3 apart{};                                              // from the own AC to the target
    Float3 point{}, shot{}, flag{};                              // the points, from the target or else from the own AC
    Float3 offset{};
    At at{};
    uint8_t seeks{}, hasShot{}, hasFlag{};                       // the next shots seek the target; the points that count
    bool operator==(const Aim&) const = default;
    [[nodiscard]] bool sane() const noexcept {
        for (const auto* v : {&apart, &point, &shot, &flag, &offset}) if (!within(*v, 1e5f)) return false;
        return at <= At::Thing && seeks <= 1 && hasShot <= 1 && hasFlag <= 1 && (at == At::Ahead ? !who && !seeks : who && who != mem::kNoHandle);
    }
    [[nodiscard]] Aim towards(const Aim& later, float k) const noexcept {
        Aim a = *this;
        if (at != later.at || who != later.who) return a;
        const auto mix = [&](Float3& v, const Float3& to) { for (size_t i = 0; i < 3; ++i) v[i] += (to[i] - v[i]) * k; };
        mix(a.apart, later.apart);
        mix(a.point, later.point);
        mix(a.offset, later.offset);
        if (hasShot && later.hasShot) mix(a.shot, later.shot);
        if (hasFlag && later.hasFlag) mix(a.flag, later.flag);
        return a;
    }
};
static_assert(sizeof(Aim) == 72);

[[nodiscard]] inline std::optional<Float3> placeOf(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto body = chr ? mem::module(m, chr, mem::off::Mod_Physics) : 0;
    Float3 p{};
    return body && mem::get(m, body + mem::off::Phys_Position, p) && within(p, 1e6f) ? std::optional(p) : std::nullopt;
}
[[nodiscard]] inline uint64_t handleOf(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto h = chr ? mem::getOr(m, chr + coopfoes::off::Chr_Handle, uint64_t{}) : 0;
    return h == mem::kNoHandle ? 0 : h;
}
// A character of the map by its handle, which is the same on every PC. Not the ones the creator has made: they are not.
class Found {
public:
    [[nodiscard]] uintptr_t get(const mem::Memory& m, uint64_t handle, uint64_t ms) {
        if (!handle || handle == mem::kNoHandle || coopfoes::setOf(handle) == coopfoes::kCreatorSet) return 0;
        if (handle == who && chr && handleOf(m, chr) == handle) return chr;
        if (handle == who && ms < again) return 0;
        who = handle;
        again = ms + 500;
        chr = 0;
        const auto wcm = mem::worldChrMan(m);
        const auto table = wcm ? mem::ptr(m, wcm + coopfoes::off::WCM_Sets) : 0;
        for (const auto c : coopfoes::charactersOf(m, table ? mem::ptr(m, table + coopfoes::setOf(handle) * 8ull) : 0))
            if (handleOf(m, c) == handle) { chr = c; break; }
        return chr;
    }
private:
    uint64_t who{}, again{};
    uintptr_t chr{};
};

// Of the own AC. `pilotOf(handle)`: the pilot whose AC that is, or 0. `found` for the enemies.
template<class PilotOf> [[nodiscard]] std::optional<Aim> aimOf(const mem::Memory& m, uintptr_t me, PilotOf pilotOf, Found& found, uint64_t ms) {
    const auto here = placeOf(m, me);
    const auto lock = mem::lockTarget(m, me);
    if (!here || !lock) return {};
    Aim a;
    Float3 from = *here;
    if (*lock && *lock != mem::kNoHandle) {
        std::pair<uint64_t, uintptr_t> pilot = pilotOf(*lock);
        const auto chr = pilot.first ? pilot.second : found.get(m, *lock, ms);
        if (const auto there = placeOf(m, chr)) {
            a.at = pilot.first ? Aim::At::Pilot : Aim::At::Thing;
            a.who = pilot.first ? pilot.first : *lock;
            for (size_t i = 0; i < 3; ++i) a.apart[i] = (*there)[i] - (*here)[i];
            from = *there;
            const auto shoot = mem::module(m, me, mem::off::Mod_Shoot);
            a.seeks = shoot && mem::getOr(m, shoot + coopfire::off::Shoot_Target, uint64_t{}) == *lock;
        }
    }
    const auto read = [&](uintptr_t at, Float3& to) {
        Float3 p{};
        if (!mem::get(m, at, p) || !within(p, 1e6f)) return false;
        for (size_t i = 0; i < 3; ++i) to[i] = p[i] - from[i];
        return true;
    };
    if (!read(me + off::Chr_AimPoint, a.point)) return {};
    a.hasShot = mem::getOr(m, me + off::Chr_HasPoint, uint8_t{}) == 1 && read(me + off::Chr_ShotPoint, a.shot);
    const auto flags = mem::module(m, me, mem::off::Mod_ActionFlag);
    a.hasFlag = flags && (mem::getOr(m, flags + off::Flag_Bits, int32_t{}) & 0x40) && read(flags + off::Flag_Point, a.flag);
    if (a.at != Aim::At::Ahead && !mem::get(m, me + off::Chr_LockOffset, a.offset)) return {};
    return a.sane() ? std::optional(a) : std::nullopt;
}
// The target of a pilot's AC in this world: its character here, 0 when there is none.
struct Target { uintptr_t chr{}; bool lock{}; };                 // lock: that pilot may lock it here
// On another pilot's AC, in the update of its controller.
inline bool aimAt(const mem::Memory& m, uintptr_t chr, const Aim& a, const Target& t) noexcept {
    const auto here = placeOf(m, chr);
    if (!here) return false;
    Float3 from = *here;
    uint64_t handle = 0;
    if (a.at != Aim::At::Ahead) {
        if (const auto there = placeOf(m, t.chr)) {
            from = *there;
            handle = t.lock ? handleOf(m, t.chr) : 0;
        } else for (size_t i = 0; i < 3; ++i) from[i] += a.apart[i];  // not to be found here: where the shooter had it
    }
    const auto put = [&](uintptr_t at, const Float3& v) {
        return mem::put(m, at, std::array<float, 4>{from[0] + v[0], from[1] + v[1], from[2] + v[2], 1.f});
    };
    const uint64_t locked = handle ? handle : mem::kNoHandle;
    const auto shoot = mem::module(m, chr, mem::off::Mod_Shoot), flags = mem::module(m, chr, mem::off::Mod_ActionFlag);
    bool ok = mem::put(m, chr + mem::off::Chr_LockTarget, locked) &&
              mem::put(m, chr + off::Chr_LockOffset, handle ? std::array<float, 4>{a.offset[0], a.offset[1], a.offset[2], 0.f} : std::array<float, 4>{}) &&
              put(chr + off::Chr_AimPoint, a.point) && mem::put(m, chr + off::Chr_HasPoint, a.hasShot) && (!a.hasShot || put(chr + off::Chr_ShotPoint, a.shot));
    if (shoot) ok &= mem::put(m, shoot + coopfire::off::Shoot_Target, a.seeks ? locked : mem::kNoHandle);
    int32_t bits{};
    if (flags && a.hasFlag && mem::get(m, flags + off::Flag_Bits, bits)) ok &= put(flags + off::Flag_Point, a.flag) && mem::put(m, flags + off::Flag_Bits, bits | 0x40);
    return ok;
}
// Nobody is told what this AC aims at (silence, a film): it lets go.
inline void aimAtNothing(const mem::Memory& m, uintptr_t chr) noexcept {
    (void)mem::put(m, chr + mem::off::Chr_LockTarget, mem::kNoHandle);
    if (const auto shoot = mem::module(m, chr, mem::off::Mod_Shoot)) (void)mem::put(m, shoot + coopfire::off::Shoot_Target, mem::kNoHandle);
}

// The four weapons. The AC of another pilot shoots by itself when that pilot shoots, and may miss a shot or make one
// more. What it has left is put right once it has been wrong for a while, so that a shot on its way is not undone.
struct Rounds {
    static constexpr size_t kWeapons = 4;
    std::array<int16_t, kWeapons> loaded{}, spare{};
    std::array<int8_t, kWeapons> mode{-1, -1, -1, -1};           // -1: no weapon there
    bool operator==(const Rounds&) const = default;
    [[nodiscard]] bool sane() const noexcept {
        for (size_t i = 0; i < kWeapons; ++i) if (loaded[i] < 0 || spare[i] < -1 || mode[i] < -1 || mode[i] > 7) return false;
        return true;
    }
    [[nodiscard]] static uintptr_t weapon(const mem::Memory& m, uintptr_t chr, size_t i) noexcept {
        const auto unit = mem::module(m, chr, mem::off::Mod_Weapon);
        return unit ? unit + off::Weapon_First + i * off::Weapon_Size : 0;
    }
    [[nodiscard]] static Rounds of(const mem::Memory& m, uintptr_t chr) noexcept {
        Rounds r;
        for (size_t i = 0; i < kWeapons; ++i) {
            const auto w = weapon(m, chr, i);
            int32_t modes{}, now{}, in{}, left{};
            if (!w || !mem::get(m, w + off::Weapon_Modes, modes) || modes <= 0 || modes > 8 || !mem::get(m, w + off::Weapon_Mode, now) || now < 0 || now >= modes ||
                !mem::get(m, w + off::Weapon_Loaded + now * 0x110ull, in) || !mem::get(m, w + off::Weapon_Spare + now * 0x110ull, left)) continue;
            r.loaded[i] = int16_t(std::clamp(in, 0, 32767));
            r.spare[i] = int16_t(std::clamp(left, -1, 32767));
            r.mode[i] = int8_t(now);
        }
        return r;
    }
};
static_assert(sizeof(Rounds) == 20);
class RoundsKeeper {
public:
    static constexpr uint64_t kWrong = 400;                      // ms
    unsigned step(const mem::Memory& m, uintptr_t chr, const Rounds& told, uint64_t ms) noexcept {
        const auto is = Rounds::of(m, chr);
        unsigned put = 0;
        for (size_t i = 0; i < Rounds::kWeapons; ++i) {
            if (is.mode[i] < 0 || is.mode[i] != told.mode[i] || (is.loaded[i] == told.loaded[i] && is.spare[i] == told.spare[i])) { since[i] = 0; continue; }
            if (!since[i]) since[i] = ms ? ms : 1;
            // One of them is out of rounds and the other is not: it would shoot what is not there, or stand silent.
            const bool dry = (told.loaded[i] == 0 && told.spare[i] == 0) != (is.loaded[i] == 0 && is.spare[i] == 0);
            if (!dry && ms - since[i] < kWrong) continue;
            const auto w = Rounds::weapon(m, chr, i) + is.mode[i] * 0x110ull;
            put += mem::put(m, w + off::Weapon_Loaded, int32_t(told.loaded[i])) && (told.spare[i] < 0 || mem::put(m, w + off::Weapon_Spare, int32_t(told.spare[i])));
            since[i] = 0;
        }
        return put;
    }
private:
    std::array<uint64_t, Rounds::kWeapons> since{};
};

// Strain and stagger, for the gauge over that AC.
struct Strain {
    int32_t quick{}, all{};
    float lasting{}, stagger{};
    uint32_t full{};
    bool operator==(const Strain&) const = default;
    [[nodiscard]] bool sane() const noexcept {
        return quick >= 0 && all >= 0 && quick < 1000000 && all < 1000000 && std::isfinite(lasting) && lasting >= 0 && lasting < 1e6f &&
               std::isfinite(stagger) && stagger >= 0 && stagger < 120 && full <= 1;
    }
    [[nodiscard]] static Strain of(const mem::Memory& m, uintptr_t chr) noexcept {
        const auto g = mem::module(m, chr, coopfire::off::Mod_Damage);
        Strain s;
        uint8_t is{};
        if (!g || !mem::get(m, g + off::Gauge_Quick, s.quick) || !mem::get(m, g + off::Gauge_Lasting, s.lasting) || !mem::get(m, g + off::Gauge_Strain, s.all) ||
            !mem::get(m, g + off::Gauge_Stagger, s.stagger) || !mem::get(m, g + off::Gauge_Full, is)) return {};
        s.stagger = s.stagger < 0 ? 0.f : s.stagger;             // a hair below 0 at its end
        s.full = is == 1;
        return s.sane() ? s : Strain{};
    }
    void put(const mem::Memory& m, uintptr_t chr) const noexcept {
        const auto g = mem::module(m, chr, coopfire::off::Mod_Damage);
        if (!g || of(m, chr) == *this) return;
        (void)(mem::put(m, g + off::Gauge_Quick, quick) && mem::put(m, g + off::Gauge_Lasting, lasting) && mem::put(m, g + off::Gauge_Strain, all) &&
               mem::put(m, g + off::Gauge_Stagger, stagger) && mem::put(m, g + off::Gauge_Full, uint8_t(full)));
    }
};
static_assert(sizeof(Strain) == 20);
}  // namespace ac6::cooppartner
