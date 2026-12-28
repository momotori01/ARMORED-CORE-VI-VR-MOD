#pragma once
// Whether the point an AC aims at counts. build/tmp/ws-coop/friend/REST.md, 3.
//
// The game asks every AC where its weapons point (table entry +0x678). For an AC that is not the own one the answer is
// made by 0x140750AB0: the point at +0x1C0 only if the byte at +0x1B0 is set; without it the place its lock target has
// plus the lock offset, and without a target whatever its controller's own aim says. The pad controller of the own AC
// writes that byte in every update, together with the point, the target and the offset (0x14071B714). The controller of
// the AC of another pilot here writes nothing, so its byte stayed as the AC was made: the point that was sent was not
// looked at. The byte goes with the point now, as its owner's game has it.
#include "coop_partner_aim.hpp"

namespace ac6::cooppartner {
namespace off { constexpr uint32_t Chr_PointCounts = 0x1B0; }   // byte, 0 or 1
// Of the own AC, as its last update has left it. Nothing: not an AC, or not one of the two values.
[[nodiscard]] inline std::optional<uint8_t> pointCounts(const mem::Memory& m, uintptr_t chr) noexcept {
    uint64_t type{};
    uint8_t b{};
    if (!chr || !mem::get(m, chr, type) || type != m.base() + mem::rva::PlayerInsVtable || !mem::get(m, chr + off::Chr_PointCounts, b) || b > 1) return {};
    return b;
}
// Free aim has no lock and can leave the character's point disabled. In that case the pilot
// uses the pad's camera ray, but a puppet's idle controller has no such ray (and may still
// face its last AI target). Carry the same point relative to the shooter in the existing packet.
// Only the outgoing copy changes. Leave locks and explicit aiming modes alone.
[[nodiscard]] inline uint8_t outgoingSight(const mem::Memory& m, uintptr_t me, std::optional<Aim>& aim) noexcept {
    const auto counts = pointCounts(m, me).value_or(uint8_t{255});
    if (counts != 0 || !aim || aim->at != Aim::At::Ahead || aim->hasShot || aim->hasFlag) return counts;
    const auto target = mem::lockTarget(m, me);
    if (!target || (*target && *target != mem::kNoHandle)) return counts;
    const auto ctrl = mem::chrCtrl(m, me);
    if (!ctrl || !mem::padDriven(m, ctrl).value_or(false)) return counts;
    const auto pad = mem::controller(m, ctrl);
    const auto origin = placeOf(m, me);
    Float3 ray{};
    if (!origin || !pad || !mem::get(m, pad + mem::off::Ctl_AimPoint, ray)) return counts;
    for (size_t i = 0; i < ray.size(); ++i) ray[i] -= (*origin)[i];
    if (!within(ray, 1e5f) || std::hypot(ray[0], ray[1], ray[2]) < 1.f) return counts;
    aim->point = ray;
    return 1;
}
// On the AC of another pilot, in the update of its controller, after its aim was written.
class Sight {
public:
    // `counts`: as its owner has it; nothing: not known, a wreck or a silence, and the AC gets back what the game gave it.
    bool step(const mem::Memory& m, uintptr_t chr, std::optional<bool> counts) noexcept {
        const auto now = pointCounts(m, chr);
        if (!now) { where = 0; return false; }
        if (where != chr) {
            if (!counts) return true;
            where = chr;
            was = *now;
        }
        const uint8_t want = counts ? uint8_t(*counts) : was;
        if (*now != want && !mem::put(m, chr + off::Chr_PointCounts, want)) return false;
        if (!counts) where = 0;
        return true;
    }
    // The AC is gone with its map.
    void forget() noexcept { where = 0; }
private:
    uintptr_t where{};                                          // the AC whose byte is ours, 0 = none
    uint8_t was{};                                              // what the game had there
};
}  // namespace ac6::cooppartner
