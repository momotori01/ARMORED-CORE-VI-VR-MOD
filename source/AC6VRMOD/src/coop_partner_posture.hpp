#pragma once
// What the requests of a pilot (cooppartner::Intent) do not say about how that pilot's AC moves, read in the game's
// instructions (AC6 1.09.0.0, build/tmp/ws-coop/friend/MOVEMENT.md). Heap values only.
//
//   boost   Whether the boost is on is kept in the boost part of an AC, and how the boost request is taken depends on a
//           setting of the player: the own AC takes the mode of that setting (0x140793900: GameDataMan+0xA8, byte +0x43),
//           every other AC takes mode 1, "on for as long as request 0 is there" (0x14078FD75). The requests that are sent
//           say "on" for as long as the own boost is on, so the other PCs see the result and not the key.
//   Stance  Which way of walking the behaviour chooses hangs on "the fixed lock is on" (condition 35, 0x1407D92D0). For an
//           AC that is not the own one that question is answered with "it has a target" (0x140B68D56 -> 0x14073FAF0), and
//           the own pilot's value of ac6_strafe.hpp (lock type override 2) never leaves the PC. The same override on the
//           pilot's AC here: 2 = fixed, 1 = a target and not fixed, 0 = nothing to say.
#include "coop_partner_native.hpp"

namespace ac6::cooppartner {
namespace rva {
    constexpr uint32_t AimTurnVt = 0x37FF2D8;        // the part at Mod_AimTurn (docs/ac6_memory_map.md)
}
namespace off {
    constexpr uint32_t Boost_Mode  = 0x28;           // int32 inside Mod_Boost, 0 to 3
    constexpr uint32_t Boost_Bytes = 0x2C;           // five bytes, each 0 or 1
    constexpr uint32_t Boost_On    = 0x2D;           // byte: the boost is on
}
inline constexpr uint64_t kBoostRequest = 1;         // request 0: bit 0 of the first word (0x140764750 with id 0)

// Of an AC after the update of its boost part. Nothing: not what was read in the instructions.
[[nodiscard]] inline std::optional<bool> boostOn(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto boost = chr ? mem::module(m, chr, mem::off::Mod_Boost) : 0;
    int32_t mode{};
    std::array<uint8_t, 5> bytes{};
    if (!boost || !mem::get(m, boost + off::Boost_Mode, mode) || mode < 0 || mode > 3 || !mem::get(m, boost + off::Boost_Bytes, bytes)) return {};
    for (const auto b : bytes) if (b > 1) return {};
    return bytes[off::Boost_On - off::Boost_Bytes] != 0;
}
// Into what is sent of the own AC. Unknown: the request stays as the controller wrote it.
inline void carryBoost(Intent& i, std::optional<bool> on) noexcept {
    if (!on) return;
    i.request[0] = *on ? i.request[0] | kBoostRequest : i.request[0] & ~kBoostRequest;
    i.press[0] &= ~kBoostRequest;                               // the key of the own setting, not what it did
}

class Stance {
public:
    enum Kind : int32_t { Free = 0, Target = 1, Fixed = 2 };
    // Of the own AC: it moves as with the fixed lock, by the game's own lock or by ac6_strafe.hpp. Nothing: not readable.
    [[nodiscard]] static std::optional<bool> ownFixed(const mem::Memory& m, uintptr_t me) noexcept {
        const auto at = place(m, me);
        int32_t type{};
        if (!at || !mem::get(m, at, type)) return {};
        if (type == Fixed) return true;
        if (type != Free) return {};                            // somebody else's value
        return mem::fixedLock(m);
    }
    // On another pilot's AC, in every update of its controller. `fixed` as that pilot's PC told it; nothing = not told
    // (silence, a film, a wreck): the game's own answer again. False: nothing was written.
    bool step(const mem::Memory& m, uintptr_t chr, std::optional<bool> fixed) noexcept {
        const auto at = place(m, chr);
        int32_t now{};
        if (!at || !mem::get(m, at, now)) { where = 0; return false; }
        const bool ours = where == at && now == wrote;
        if (now != Free && !ours) { where = 0; return false; }  // not our value: left alone
        const auto target = mem::lockTarget(m, chr);
        const int32_t want = !fixed ? Free : *fixed ? Fixed : target && *target != mem::kNoHandle ? Target : Free;
        if (want == now) { where = want ? at : 0; return true; }
        if (!mem::put(m, at, want)) return false;
        where = want ? at : 0;
        wrote = want;
        return true;
    }
    // The AC is gone with its map.
    void forget() noexcept { where = 0; }
private:
    uintptr_t where{};                                          // where our value stands, 0 = nowhere
    int32_t wrote{};
    [[nodiscard]] static uintptr_t place(const mem::Memory& m, uintptr_t chr) noexcept {
        const auto part = chr ? mem::module(m, chr, mem::off::Mod_AimTurn) : 0;
        uintptr_t type{};
        return part && mem::get(m, part, type) && type == m.base() + rva::AimTurnVt ? part + mem::off::AimTurn_LockTypeOverride : 0;
    }
};

// For the log of a check on one PC: what decides how an AC moves, as it stands now. -1 = not readable.
struct Posture {
    int32_t mode{-1}, on{-1}, held{-1};                         // the boost part; request 0 in the last update
    int32_t kind{-1}, state{-1}, motion{-1};                    // lock type override, movement state, motion
    int32_t player{-1};                                         // byte +0x3B2 of the character: without it an AC that is not the own one has no EN (0x14088C2A0)
    float en{-1};                                               // float +0x24 of the part at +0x150 (not confirmed)
    // The same but for what changes all the time.
    [[nodiscard]] bool same(const Posture& o) const noexcept { return mode == o.mode && on == o.on && kind == o.kind && player == o.player; }
};
[[nodiscard]] inline Posture posture(const mem::Memory& m, uintptr_t chr) noexcept {
    Posture p;
    if (!chr) return p;
    if (const auto boost = mem::module(m, chr, mem::off::Mod_Boost)) {
        p.mode = mem::getOr(m, boost + off::Boost_Mode, int32_t{-1});
        uint8_t on{};
        if (mem::get(m, boost + off::Boost_On, on)) p.on = on;
    }
    if (const auto request = mem::module(m, chr, off::Mod_Request)) {
        uint64_t word{};
        if (mem::get(m, request + off::Req_Now, word)) p.held = int32_t(word & kBoostRequest);
    }
    if (const auto part = mem::module(m, chr, mem::off::Mod_AimTurn)) {
        p.kind = mem::getOr(m, part + mem::off::AimTurn_LockTypeOverride, int32_t{-1});
        p.motion = mem::getOr(m, part + mem::off::AimTurn_Motion, int32_t{-1});
        const auto over = mem::getOr(m, part + mem::off::AimTurn_MoveState + mem::off::MoveState_Override, int32_t{});
        p.state = over ? over : mem::getOr(m, part + mem::off::AimTurn_MoveState + mem::off::MoveState_State, int32_t{-1});
    }
    uint8_t player{};
    if (mem::get(m, chr + 0x3B2, player)) p.player = player;
    if (const auto energy = mem::module(m, chr, 0x150)) p.en = mem::getOr(m, energy + 0x24, -1.f);
    return p;
}
}  // namespace ac6::cooppartner
