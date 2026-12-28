#pragma once
// The Ice Worm falls only after a talk on the radio has begun, and with friends that talk may never come.
//
// The shield breaks: event 2803 is over, for .2 s, then it waits for the next shield. The talk machine 7101 has to see it
// in that moment. It starts the talk, which sets the flag 2900 where it is to fall and takes it away at its end (2901),
// about 26 s later: as the next shield comes up. Event 2801 waits until the worm has dived, and then for 2900.
// Alone nobody breaks a shield in its first second. A friend's PC that is ahead does that here (coop_foes_link.hpp), while
// the last talk is still going on: 2803 is not seen, no new talk comes, the old one takes 2900 away before the worm has
// dived. Then it never falls again on this PC. It was .33 s from that in the run of 2026-12-24 03:12 (fit-worm-1).
//
// So the friends' hits break no shield here before it is up for good and the talk is over. Should it wait all the same,
// which the own pilot alone can bring about, too, the flag is set by us, and taken away when the worm falls.
//
// On the game's thread. Read in event m01_06_80 and talk m01_06_80_00 of 1.09.0.0; build/tmp/ws-fit/worm/ORDER.md.
#include "coop_foes_shield.hpp"
#include "coop_mission_news.hpp"
#include <optional>

namespace ac6::coopscript {
class WormRadio {
public:
    static constexpr int32_t kMission = 3230, kWorm = 6250;
    static constexpr uint32_t kSaid = 2106802900;
    static constexpr int32_t kBroken = 62502000, kFalls = 62502004;  // from the break until it lies there; for a moment, when 2801 lets it fall
    static constexpr uint64_t kLook = 50;                      // ms. kFalls is there for 300 at least
    static constexpr uint64_t kQuiet = 500;                    // ms after a talk until the machine is ready for the next
    static constexpr uint64_t kAtMost = 15000;                 // ms for which a shield that is up is held at most
    static constexpr uint64_t kStuck = 30000;                  // ms from the break: the talk takes 16 to 23
    struct Seen { bool said{}, broken{}, falls{}, stands{}; bool operator==(const Seen&) const = default; };
    struct Do { bool holds{}; std::optional<bool> said{}; };   // the friends' hits have to wait; what the flag has to be
    struct Count { unsigned held{}, freed{}, refused{}; };

    [[nodiscard]] Do step(const Seen& s, uint64_t now) {
        Do out;
        if (s.said) saidAt = now;
        if (!s.stands) { up = 0; out.holds = true; }           // not up yet, or broken
        else {
            if (!up) up = now;
            out.holds = now - up < kAtMost && saidAt && now - saidAt < kQuiet;
        }
        if (!s.broken) { since = 0; fell = false; }
        else {
            fell |= s.falls;
            if (!since) since = now;
        }
        if (mine && (fell || !s.broken)) out.said = false;
        else if (s.broken && !fell && !s.said && now - since >= kStuck) out.said = true;
        return out;
    }
    // One update of the worm. True: no friend's hit breaks its shield now.
    [[nodiscard]] bool holds(const mem::Memory& m, uintptr_t chr, uint32_t world, uint64_t now) {
        if (world != load) { *this = {}; load = world; }
        if (looked && now - looked < kLook) return held;
        looked = now;
        const auto flags = progress::Flags::open(m);
        const auto said = flags ? flags->get(m, kSaid) : std::nullopt;
        const auto shield = coopfoes::shieldOf(m, chr);
        Seen s{.said = said.value_or(false), .stands = shield && shield->raised && shield->now > 0};
        if (!said || !states(m, chr, s)) return held = false;  // another version of the game, or the worm goes: as without this
        const auto what = step(s, now);
        const bool keeps = what.holds && s.stands;
        count.held += keeps && !kept;
        kept = keeps;
        if (what.said) {
            if (!coopnews::putFlag(m, kSaid, *what.said)) ++count.refused;
            else { if (*what.said) ++count.freed; mine = *what.said; }
        }
        return held = what.holds;
    }
    [[nodiscard]] Count counts() const noexcept { return count; }
private:
    uint64_t saidAt{}, up{}, since{}, looked{};
    uint32_t load{};
    bool fell{}, mine{}, held{}, kept{};
    Count count;
    [[nodiscard]] static bool states(const mem::Memory& m, uintptr_t chr, Seen& s) noexcept {
        const auto list = mem::ptr(m, chr + coopfoes::off::Chr_Effects);
        uint64_t at{};
        if (!list || !mem::get(m, list + coopfoes::off::Effects_First, at)) return false;
        for (unsigned n = 0; at && n < 256; ++n) {
            int32_t id{};
            if (!mem::plausible(at) || !mem::get(m, uintptr_t(at), id) || !mem::get(m, uintptr_t(at) + coopfoes::off::Effect_Next, at)) return false;
            s.broken |= id == kBroken;
            s.falls |= id == kFalls;
        }
        return true;
    }
};
inline WormRadio& wormRadio() { static WormRadio radio; return radio; }
}  // namespace ac6::coopscript
