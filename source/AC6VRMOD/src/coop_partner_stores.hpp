#pragma once
// What an AC has left, and why its AP stopped at 1 (AC6 1.09.0.0); build/tmp/ws-coop/friend/STORES.md.
// Squadron uses Hands and BayFix; the rest is not joined yet. Every field was read from the game's instructions, none was
// seen live yet.
//
//   ApGuard  the bits of the data module that stop AP above 0, and the barrier of the same AC.
//   Bay      which weapon slot each hand and shoulder uses now (the weapon bay swaps two of these bytes).
//   BayFix   the only part that acts: asks the game for its own swap when another pilot's AC missed one.
//
// Not here, because no field was found: repair kits, uses left of a core expansion, the terminal armor trigger.
#include "ac6_mem.hpp"
#include <array>
#include <cstdint>
#include <optional>

namespace ac6::coopstores {
namespace off {
    constexpr uint32_t Mod_Barrier    = 0x148;   // module of the pulse barrier (functions 0x1408A0410..0x1408A2476)
    constexpr uint32_t Data_Hp        = 0x278;   // int
    constexpr uint32_t Data_BaseMaxHp = 0x27C;   // int: SetHp (0x14082C6A0) clamps AP to this
    constexpr uint32_t Data_FloorAp   = 0x2C4;   // int: AP floor, used while FloorApBit is set
    constexpr uint32_t Data_FloorRate = 0x2C8;   // float: AP floor as a part of the maximum, used while FloorRateBit is set
    constexpr uint32_t Data_Flags     = 0x384;   // byte
    constexpr uint8_t  NoDeadBit      = 0x01;    // 0x14082A290: AP <= 0 becomes 1
    constexpr uint8_t  NoDamageBit    = 0x02;    // 0x140829720: a loss of AP is dropped
    constexpr uint8_t  FloorApBit     = 0x04;    // SetHp: floor = min(FloorAp, AP now)
    constexpr uint8_t  FloorRateBit   = 0x08;    // SetHp: floor = min(max AP * FloorRate, AP now)
    constexpr uint8_t  NoDead2Bit     = 0x10;    // 0x14082C2C0: asked before NoDeadBit, same result
    constexpr uint32_t Barrier_Max    = 0x60;    // float
    constexpr uint32_t Barrier_State  = 0x7C;    // byte 0..3: 0 none, 1 up (0x1408A0CC0), 2 and 3 after it (0x1408A0CD0)
    constexpr uint32_t Barrier_Now    = 0x84;    // float
    constexpr uint32_t Weapon_Swapping = 0x9030; // bytes, one for each hand: 1 from the start of the swap motion (0x1407CC080) until its swap is done (0x1407CCD20)
    constexpr uint32_t Weapon_SlotMap = 0x9010;  // bytes: [0] right hand, [1] left hand, [2] [3] shoulders (0x140901980)
}
// The checked first bytes of the functions whose behaviour the fields above rest on.
inline constexpr mem::Signature kSetHp   {0x82C6A0, 16, {0x89,0x54,0x24,0x10,0x53,0x48,0x83,0xEC,0x20,0x45,0x33,0xDB,0x44,0x8B,0xD2,0x41}};
inline constexpr mem::Signature kNoDead  {0x82A290, 16, {0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x20,0x0F,0xB6,0xFA,0x48,0x8B,0xD9}};
inline constexpr mem::Signature kSlotOf  {0x9039D0, 12, {0x0F,0xB6,0xC2,0x0F,0xB6,0x84,0x08,0x10,0x90,0x00,0x00,0xC3}};
[[nodiscard]] inline bool known(const mem::Memory& m) noexcept {
    return mem::supported(m) && mem::matches(m, kSetHp) && mem::matches(m, kNoDead) && mem::matches(m, kSlotOf);
}

struct ApGuard {
    int32_t ap{}, maxAp{};
    uint8_t flags{};
    uint8_t barrier{};          // off::Barrier_State, 0 when the AC has no barrier module
    float   barrierNow{};
    [[nodiscard]] bool noDead() const noexcept { return (flags & (off::NoDeadBit | off::NoDead2Bit)) != 0; }
    [[nodiscard]] bool barrierUp() const noexcept { return barrier == 1; }
    // AP is at the 1 that 0x14082A290 leaves. It says nothing on which of its six reasons held it there.
    [[nodiscard]] bool heldAtOne() const noexcept { return ap == 1 && maxAp > 1; }
};
[[nodiscard]] inline std::optional<ApGuard> guard(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto data = mem::module(m, chr, mem::off::Mod_Data);
    ApGuard g;
    if (!data || !mem::get(m, data + off::Data_Hp, g.ap) || !mem::get(m, data + off::Data_BaseMaxHp, g.maxAp) ||
        !mem::get(m, data + off::Data_Flags, g.flags) || g.maxAp <= 0 || g.maxAp > 100000000 || g.ap > g.maxAp) return {};
    if (const auto b = mem::module(m, chr, off::Mod_Barrier)) {
        float top{};
        if (!mem::get(m, b + off::Barrier_State, g.barrier) || !mem::get(m, b + off::Barrier_Now, g.barrierNow) ||
            !mem::get(m, b + off::Barrier_Max, top) || g.barrier > 3 || !(top >= 0.f) || !(g.barrierNow <= top + 1.f)) return {};
    }
    return g;
}

struct Bay {
    std::array<uint8_t, 4> slot{};   // weapon slot in use by: right hand, left hand, right shoulder, left shoulder
    bool operator==(const Bay&) const = default;
};
[[nodiscard]] inline std::optional<Bay> bay(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto wm = mem::module(m, chr, mem::off::Mod_Weapon);
    Bay b;
    if (!wm) return {};
    for (size_t i = 0; i < b.slot.size(); ++i)
        if (!mem::get(m, wm + off::Weapon_SlotMap + i, b.slot[i]) || b.slot[i] >= 0x20) return {};
    return b;
}

// ---------------------------------------------------------------- weapon bay of another pilot's AC
// The owner sends the two hand bytes of its Bay (slot[0], slot[1]). Here the same AC may have missed a swap: its hand
// then still uses the other slot of that side, and the slot the owner uses sits on the shoulder (slot[side + 2]).
// The game's own swap, 0x140907890(weapon module, hand), puts that right: it is what the swap motion's event calls
// (0x1407CCD20). Nothing else is written. Game thread only, inside the update of that AC.
inline constexpr mem::Signature kBayStep {0x907890, 16, {0x48,0x8B,0xC4,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x83,0xEC,0x50}};
inline constexpr mem::Signature kBaySwap {0x90C9E0, 14, {0x48,0x83,0xEC,0x28,0x45,0x0F,0xB6,0xD0,0x4C,0x8B,0xC9,0x80,0xFA,0x20}};
[[nodiscard]] inline bool bayKnown(const mem::Memory& m) noexcept {
    return known(m) && mem::matches(m, kBayStep) && mem::matches(m, kBaySwap);
}
struct Hands {
    std::array<uint8_t, 2> slot{};   // Bay::slot[0], Bay::slot[1] of the owner
    bool operator==(const Hands&) const = default;
};
[[nodiscard]] inline std::optional<Hands> hands(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto b = bay(m, chr);
    if (!b) return {};
    return Hands{{b->slot[0], b->slot[1]}};
}

class BayFix {
public:
    using Step = void (*)(uintptr_t weaponModule, uint8_t hand);
    static constexpr int kSettle = 45;   // updates a difference has to last: the swap motion here may still be on its way
    static constexpr int kTries  = 2;    // calls for one difference; after that it is left alone until the bytes change
    // The game's function. Only for the real process.
    static void game(uintptr_t weaponModule, uint8_t hand) noexcept {
        using Fn = void (*)(uintptr_t, uint8_t);
        reinterpret_cast<Fn>(mem::process().base() + kBayStep.rva)(weaponModule, hand);
    }
    // One update of `chr` with the owner's last bytes. True when the game's swap was called in this update.
    bool step(const mem::Memory& m, uintptr_t chr, const Hands& want, Step call) noexcept {
        const auto now = bay(m, chr);
        const auto wm = mem::module(m, chr, mem::off::Mod_Weapon);
        bool called = false;
        for (uint8_t side = 0; side < 2; ++side) {
            auto& s = side_[side];
            const bool differs = now && wm && want.slot[side] < 0x20 && now->slot[side] != want.slot[side];
            // Only the difference one swap makes: the wanted slot is on this side's shoulder.
            const bool swap = differs && now->slot[size_t(side) + 2] == want.slot[side];
            if (!swap || s.want != want.slot[side] || s.had != now->slot[side]) {
                s = {};
                if (swap) { s.want = want.slot[side]; s.had = now->slot[side]; s.waited = 1; }
                continue;
            }
            if (s.tries >= kTries || ++s.waited <= kSettle) continue;
            if (!call || !bayKnown(m)) continue;
            mark_.before = mem::getOr(m, wm + off::Weapon_Swapping + side, uint8_t(255));
            call(wm, side);
            mark_.after = mem::getOr(m, wm + off::Weapon_Swapping + side, uint8_t(255));
            ++s.tries; s.waited = 0; called = true; ++calls_;
        }
        return called;
    }
    [[nodiscard]] unsigned calls() const noexcept { return calls_; }
    // The mark of a swap motion that was cut off stays, maybe: the game takes it away after the call, we only look. 255: not known.
    struct Mark { uint8_t before{255}, after{255}; };
    [[nodiscard]] Mark mark() const noexcept { return mark_; }        // of the last call
    void forget() noexcept { side_ = {}; }
private:
    struct Side { uint8_t want{0xFF}, had{0xFF}; int waited{}, tries{}; };
    std::array<Side, 2> side_{};
    unsigned calls_{};
    Mark mark_{};
};
}  // namespace ac6::coopstores
