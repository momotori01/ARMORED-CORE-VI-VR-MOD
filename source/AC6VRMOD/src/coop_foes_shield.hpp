#pragma once
// The shield of an enemy: a value of its own beside the AP. 47 rows of NpcParam have one, nearly all of bosses. The Ice
// Worm (c6250) has 7000 that never comes back: the mission's script waits until it is 0, and only then the worm goes
// down and can be hurt. The others get theirs back after a while. docs/coop_game_link.md, chapter 5.
//
// Only values of the heap object [[chr+0x320]+0x148] (vtable 0x14381AB60) are read and written, no code is called. The
// game looks at the value itself in every update (0x1408A1040): at 0 the shield breaks, as after any hit.
//
// The part has a state. 0: not raised. 2 and 3: raised, which the shields of bosses seem to be all the time (the effect 1100 is
// on most of them from the start), so hits count in all of these. 1: broken. The value then climbs from 0 to the one at which
// the shield stands again, for up to ten seconds, and is no shield meanwhile: it counts as 0 here, nothing is written.
//
// An AC, also an enemy one, has the shield of its weapon in the same part, with that weapon's settings. That one drains
// by itself while it is raised, and is left alone.
//
// For the squad: SharedDamage(shared::kShield) with shieldUnits(), as the AP with the AP.
#include "coop_foes_shared.hpp"
#include "coop_foes_native.hpp"

namespace ac6::coopfoes {
namespace rva { constexpr uint32_t ShieldVtable = 0x381AB60; }
namespace off {
constexpr uint32_t Mod_Shield = 0x148;
constexpr uint32_t Shield_Uses = 0x10, Shield_Row = 0x30, Shield_State = 0x7C;  // whose settings: the enemy's own row, not a weapon; a byte
constexpr uint32_t Shield_Most = 0x60, Shield_Pause = 0x70, Shield_PauseBroken = 0x74, Shield_Now = 0x84, Shield_Wait = 0x88;  // floats; s
}
struct Shield { uintptr_t part{}; float now{}, most{}; bool broken{}, raised{}; };  // raised: 2 or 3; 0 is neither
inline constexpr float kShieldUnit = 10.f;                     // SharedDamage counts whole numbers: tenths of a point
[[nodiscard]] inline int32_t shieldUnits(float v) noexcept { return v > 0 ? std::max(1, int32_t(std::lround(v * kShieldUnit))) : 0; }

[[nodiscard]] inline std::optional<Shield> shieldOf(const mem::Memory& m, uintptr_t chr) noexcept {
    Shield s;
    uint64_t vtable{}, uses{};
    uint8_t state{};
    s.part = mem::module(m, chr, off::Mod_Shield);
    if (!s.part || !mem::get(m, s.part, vtable) || vtable != m.base() + rva::ShieldVtable ||
        !mem::get(m, s.part + off::Shield_Uses, uses) || uses != s.part + off::Shield_Row ||
        !mem::get(m, s.part + off::Shield_State, state) || state > 3 ||
        !mem::get(m, s.part + off::Shield_Most, s.most) || !mem::get(m, s.part + off::Shield_Now, s.now) ||
        !std::isfinite(s.most) || !std::isfinite(s.now) || s.most <= 0 || s.most > 1e6f || s.now > s.most) return {};
    s.broken = state == 1;
    s.raised = state >= 2;
    return s;
}
// One change, by `by` units: added to the value of this moment, so that a hit since the reading is not lost. Less also
// starts the wait before it comes back, as a hit does.
[[nodiscard]] inline bool changeShield(const mem::Memory& m, const Foe& f, int32_t by) noexcept {
    uint64_t handle{};
    const auto s = shieldOf(m, f.chr);
    if (!s || !mem::get(m, f.chr + off::Chr_Handle, handle) || handle != f.handle) return false;
    if (!by || s->broken || s->now <= 0) return true;          // broken since: that stays
    // Less than about half a unit is nothing: what is counted is rounded, and a shield that is to break must not keep the rest.
    const auto to = s->now + float(by) / kShieldUnit, next = to * kShieldUnit < .6f ? 0.f : std::min(to, s->most);
    if (!mem::put(m, s->part + off::Shield_Now, next)) return false;
    float wait{}, is{};
    if (by < 0 && mem::get(m, s->part + (next > 0 ? off::Shield_Pause : off::Shield_PauseBroken), wait) && mem::get(m, s->part + off::Shield_Wait, is) &&
        std::isfinite(wait) && std::isfinite(is) && wait > is && wait < 600) (void)mem::put(m, s->part + off::Shield_Wait, wait);
    return true;
}
// All for one enemy in one update: by whom the last hit was, and the sums of the friends. `open`: the friends are a stage
// further on (coop_script_help.hpp), so it breaks as soon as it is up. `holds`: their hits have to wait for now, all of them.
template<class Who>                                            // SharedDamage::By, or Hits in units
[[nodiscard]] inline bool shareShield(const mem::Memory& m, const Foe& f, const Key& k, SharedDamage& sums, const Who& by, uint64_t now, bool open = false, bool holds = false) {
    const auto s = shieldOf(m, f.chr);
    if (!s) return true;                                       // most have none
    const auto have = s->broken ? 0 : shieldUnits(s->now);
    if (open && have > 0 && !holds) {
        sums.opened(k, now);
        if (changeShield(m, f, -have)) return true;
        sums.set(k, have);
        return false;
    }
    const auto want = sums.step(k, have, by, now, holds ? std::max(have, 1) : 0);
    if (!want || changeShield(m, f, *want - have)) return true;
    sums.refused(k, have, *want);
    return false;
}
}  // namespace ac6::coopfoes
