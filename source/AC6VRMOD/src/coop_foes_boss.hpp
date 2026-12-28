#pragma once
// The bosses of a squad. They are there twice or three times like every other enemy, but the mission goes on when
// the one is shot down that it has placed itself. So that one does not fall while a copy of it still stands: it goes on
// in the copy's place and with the copy's AP, and the copy falls where it was (takeOver). The mission, or the boss's
// second form, goes on when all of them are down (spec 211). Where that cannot be done it waits at AP 1.
// A boss that comes back with new AP is in its second form and gets its copies again.
#include "coop_boss_gauges.hpp"
#include "coop_foes_native.hpp"
#include "coop_numbers.hpp"
#include "coop_put_place.hpp"
#include "coop_revive_memory.hpp"
#include <algorithm>
#include <array>
#include <vector>

namespace ac6::coopfoes {
// Every enemy with a boss gauge in the scripts of the missions, but the Ice Worm: model, NpcParam, NpcThinkParam,
// CharaInitParam. No other enemy of any mission has the same four numbers. (6420: its gauge is on another body, kStandIns.)
inline constexpr std::array<Kind, 72> kBosses{{
    {0, 10001000, 10001000, 10009000}, {0, 10001010, 10001010, 10001010}, {0, 10101000, 10101000, 10100000},
    {0, 10201000, 10201000, 10200000}, {0, 10311000, 10311000, 10310000}, {0, 10400001, 10400001, 10400000},
    {0, 10501100, 10501100, 10509000}, {0, 10601000, 10601000, 10609000}, {0, 10701000, 10701000, 10700000},
    {0, 10701001, 10701001, 10700000}, {0, 10801000, 10801000, 10800000}, {0, 10901001, 10901000, 10900000},
    {0, 11001000, 11001000, 11000000}, {0, 11101000, 11101000, 11100000}, {0, 11201000, 11201000, 11200000},
    {0, 11301000, 11301000, 11301000}, {0, 11401010, 11401010, 11410000}, {0, 11401020, 11401020, 11400000},
    {0, 11401040, 11401000, 11400000}, {0, 11411000, 11411000, 11410000}, {0, 11501010, 11501000, 11500000},
    {0, 11601001, 11601001, 11600000}, {0, 11701000, 11701000, 11700000}, {0, 11801000, 11801000, 11800000},
    {0, 11901001, 11901001, 11900000}, {0, 12001000, 12001100, 12000000}, {0, 12101200, 12101200, 12100000},
    {0, 12140000, 12140000, 10140000}, {0, 12701000, 12701000, 12700000}, {0, 20001000, 20001000, 20000000},
    {0, 20101001, 20101001, 20100000}, {0, 20201000, 20201000, 20200000}, {0, 20401000, 20401000, 20400000},
    {0, 20501000, 20501000, 20500000}, {0, 20601000, 20601000, 20600000}, {0, 20701000, 20701000, 20700000},
    {0, 20801000, 20801000, 20809000}, {0, 20901000, 20901000, 20900000}, {0, 21101000, 21101000, 21100000},
    {0, 21201000, 21201000, 21200000}, {0, 21301000, 21301000, 21300000}, {3150, 31500000, 31501010, -1},
    {3200, 32000000, 32001001, -1}, {3200, 32000200, 32001201, -1}, {3200, 32001100, 32001100, -1},
    {3200, 32001200, 32001200, -1}, {3250, 32501105, 32501008, -1}, {3250, 32501106, 32501109, -1},
    {3250, 32501701, 32501700, -1}, {3250, 32501703, 32501701, -1}, {3260, 32601000, 32601000, -1},
    {3260, 32601100, 32601100, -1}, {3260, 32601102, 32601101, -1}, {3260, 32601300, 32601301, -1},
    {3300, 33000000, 33000000, -1}, {4000, 40001100, 40000100, -1}, {4000, 40001101, 40000100, -1},
    {4100, 41000100, 41000100, -1}, {4100, 41000200, 41000200, -1}, {4200, 42000000, 42000000, -1},
    {4201, 42010000, 42010000, -1}, {4250, 42500000, 42500000, -1}, {5020, 50201000, 50201000, -1},
    {5020, 50201002, 50201001, -1}, {5100, 51001000, 51001002, -1}, {6050, 60500010, 60501000, -1},
    {6050, 60501100, 60501100, -1}, {6100, 61000000, 61000000, -1}, {6420, 64200000, 64200000, -1}, {7390, 73900000, 73900000, -1},
    {7400, 74001001, 74001002, -1}, {8135, 81350000, 81350000, -1}}};
[[nodiscard]] constexpr bool isBoss(const Kind& k) noexcept { return std::find(kBosses.begin(), kBosses.end(), k) != kBosses.end(); }
// The bosses of these there is only one of, like the Ice Worm: the mission leads them by its script, they are a part of
// its scenery, or their form changes by itself (NpcParam; build/tmp/ws-fit/bosses/sort.md says why for each).
inline constexpr std::array<int32_t, 17> kAlone{
    10501100, 10601000, 12140000, 20401000, 33000000, 42000000,
    42010000, 42500000, 50201000, 50201002, 51001000, 60500010,
    60501100, 61000000, 64200000, 73900000, 74001001};
[[nodiscard]] constexpr bool isAlone(const Kind& k) noexcept { return isBoss(k) && std::find(kAlone.begin(), kAlone.end(), k.npc) != kAlone.end(); }
inline constexpr int32_t kProtected = 51001000;                // the helicopter that is to be protected, NpcParam
// An event is played as it is, by however many: nobody is added, nobody is stronger. The Ice Worm's mission, by its number.
inline constexpr std::array<int32_t, 1> kEvents{3230};
inline constexpr int32_t kWorm = 6250;                         // and itself, by its model, wherever it is
// How much stronger one enemy is where none is added: its most AP, and what a hit of it takes off the AP of a pilot. The numbers are
// in coop_numbers.hpp. The strain stays as for one pilot, since every pilot has a gauge (coop_foes_strain.hpp). Always for the
// bosses above; for every enemy, bosses of all kinds too, when the squad has chosen "only stronger" (62).
struct AloneScale { float ap{1.f}, attack{1.f}; };
[[nodiscard]] constexpr bool isLone(const Kind& k) noexcept { return isAlone(k) && k.npc != kProtected; }
[[nodiscard]] inline AloneScale aloneScale(const Kind& k, unsigned pilots) noexcept {
    using coopnumbers::of, coopnumbers::table;
    return isLone(k) ? AloneScale{of(table.loneAp, pilots, 1.f), of(table.loneAttack, pilots, 1.f)} : AloneScale{};
}
// Characters of their own that belong to such a boss: arms, legs, a ship's guns, the points it shoots from (from the maps and
// the scripts; build/tmp/ws-fit/attack/NOTES.md). What they hit, the boss has hit. npc 0: every one of the model.
struct AlonePart { int32_t boss{}, model{}, npc{}; };
inline constexpr std::array<AlonePart, 12> kAloneParts{{
    {42000000, 4210, 42100000}, {42010000, 6100, 61000098}, {42010000, 6100, 61000099}, {42010000, 6101, 61010099},
    {42500000, 4260, 42600000}, {61000000, 6101, 61010000}, {60501100, 6050, 60501101}, {73900000, 9980, 99800000},
    {74001001, 7401, 0}, {74001001, 7402, 0}, {74001001, 7403, 0}, {74001001, 7410, 0}}};
// The gauge of this boss is that of another character without a body. The game hands every hit on the boss on to it, point for
// point (the order 2004[33], 0x140870C90 and 0x14086FD05), and the script takes shares of it: it needs as many times the AP
// as the boss, or the gauge is empty while the boss still stands.
struct StandIn { int32_t boss{}, npc{}; };
inline constexpr std::array<StandIn, 1> kStandIns{{{64200000, 99801022}}};
inline constexpr auto kStandInNpc = [] { std::array<int32_t, kStandIns.size()> a{}; for (size_t i = 0; i < a.size(); ++i) a[i] = kStandIns[i].npc; return a; }();
[[nodiscard]] constexpr bool standsFor(const Kind& k, const Kind& boss) noexcept {
    return isBoss(boss) && std::any_of(kStandIns.begin(), kStandIns.end(), [&](const StandIn& s) { return s.npc == k.npc && s.boss == boss.npc; });
}
[[nodiscard]] constexpr bool belongsTo(const Kind& k, int32_t boss) noexcept {
    return k.npc == boss || std::any_of(kAloneParts.begin(), kAloneParts.end(), [&](const AlonePart& p) {
        return p.boss == boss && p.model == k.model && (!p.npc || p.npc == k.npc); });
}
// Without an AI: a missile to be stopped, a wall, a progress gauge. Never copied, and never made stronger.
[[nodiscard]] constexpr bool isGimmick(const Kind& k) noexcept { return k.think / 100000 == 998 || k.model == 9980; }
// "Only stronger": there are as many as for one pilot, and each has the numbers above. A part of a boss (c6101, the legs of
// c6100) has those of the boss, so that it goes neither before it nor after it.
[[nodiscard]] constexpr bool isBossPart(const Kind& k) noexcept {
    return k.model == 6101 || std::any_of(kAloneParts.begin(), kAloneParts.end(), [&](const AlonePart& p) { return p.model == k.model && (!p.npc || p.npc == k.npc); });
}
[[nodiscard]] constexpr bool isForAll(const Kind& k) noexcept { return !isGimmick(k) && k.npc != kProtected && k.model != kWorm; }
[[nodiscard]] inline AloneScale everyScale(const Kind& k, unsigned pilots) noexcept {
    using coopnumbers::of, coopnumbers::table;
    if (!isForAll(k)) return {};
    return {of(isBoss(k) || isBossPart(k) ? table.bossAp : table.otherAp, pilots, 1.f), of(table.attack, pilots, 1.f)};
}
// One is enough for everybody (spec 211), or a second one would be in the way (build/tmp/ws-fit/limits/NOTES.md, 5): the
// Ice Worm; c6100 and its six legs; a helicopter that lands, unloads and fades away by the script, which knows only
// its own; HCs of a scene; warships on their course and the guns on their deck; the helpers of two bosses; the
// cavalry that the script takes away and puts down elsewhere; the eye of the mining ship; a sniper that the script moves
// from place to place.
inline constexpr std::array<int32_t, 15> kSingle{6250, 6101, 6100, 5100, 6050, 7400, 7401, 7402, 7403, 7410, 4210, 4260, 3300, 6420, 8145};
// And by NpcParam, where others of the model are copied: four ACs that the script fells with their leader, and that would
// go on into the next fight; a c3150 that is a part of a scene (bosses/review61/C-gaps.md).
inline constexpr std::array<int32_t, 3> kSingleNpc{12200000, 12300000, 31501000};
[[nodiscard]] constexpr bool isSingle(const Kind& k) noexcept {
    return std::find(kSingle.begin(), kSingle.end(), k.model) != kSingle.end() || std::find(kSingleNpc.begin(), kSingleNpc.end(), k.npc) != kSingleNpc.end() || isAlone(k);
}
// Those that a squad may have more of, and the ones it has more: what their hits do has a number of its own.
[[nodiscard]] constexpr bool isAdded(const Kind& k) noexcept { return isForAll(k) && !isSingle(k); }

class Bosses {
public:
    static constexpr uint64_t kPatienceMs = 300000; // at AP 1 this long: a copy is out of reach. One more hit ends it
    static constexpr uint64_t kAwayMs = 3000;       // hidden this long: the mission has taken it back
    // In the place of a copy and not hit for this long: nobody gets at it there. Back to where it was shot down the first time.
    static constexpr uint64_t kLonelyMs = 90000;

    // A boss that has just been given its copies.
    void watch(const Foe& f) { all.push_back({f.chr, f.handle}); }
    // Every frame, the pauses and scenes left out.
    void step(const mem::Memory& m, uint64_t nowMs, Reinforcements& work, const Reinforcements::Scale& scale) {
        // A pause or a scene does not count as waiting.
        if (const auto gap = last && nowMs > last + 1000 ? nowMs - last : 0) for (auto& b : all) for (auto* t : {&b.low, &b.hidden, &b.lost, &b.moved, &b.back}) if (*t) *t += gap;
        last = nowMs;
        for (auto& b : all) {
            const auto f = read(m, b.chr);
            if (!f) {                                          // for a moment: our bit is still on it
                if (!b.lost) b.lost = nowMs;
                if (nowMs - b.lost >= kAwayMs && !b.away) {    // it has left without falling: its copies go too, and come back with it
                    b.away = true;
                    b.low = 0;
                    if (data(m, b.chr)) b.hold.release(m); else b.hold = {};  // its memory may be somebody else's by now
                    work.dismiss(b.handle);
                }
                continue;
            }
            b.lost = 0;
            if (f->handle != b.handle) { b.chr = 0; continue; }         // gone with its map, and our bit with it
            if (!f->active) {
                b.back = 0;
                if (isFarOff(m, *f)) { b.hidden = 0; continue; }  // the pilot has gone, not the boss: its copies stay the same ones
                if (!b.hidden) b.hidden = nowMs;
                if (nowMs - b.hidden >= kAwayMs && !b.away) {
                    b.away = true;
                    b.low = 0;
                    b.hold.release(m);
                    work.dismiss(b.handle);
                }
                continue;
            }
            b.hidden = 0;
            bool stands = work.stands(m, b.handle);
            // Its gauge is there when its entrance is over: before that it cannot be hit, and a copy could be.
            if (b.away && !gauge::shown(m, b.handle)) { if (!b.back) b.back = nowMs; b.hold.release(m); continue; }
            if (f->ap <= 1 && !b.away) {
                if (!b.low) b.low = nowMs;
                // An AC that repairs itself is the same as before; one that has all of its AP again is not.
            } else if (b.away || (b.low && f->ap >= (f->kind.chara >= 0 ? f->apMax : f->apMax / 2))) {
                if (!stands) {
                    work.again(m, *f, scale);
                    ++forms;
                    stands = work.stands(m, b.handle);         // from this frame on, or the hits that wait for it bring it down
                }
                b.low = b.back = 0;
                b.away = false;
            } else if (b.low) b.low = nowMs;                   // given back, or repaired: it waits from the next time on
            if (b.moved) {
                if (f->ap < b.ap || f->ap <= 1) b.moved = nowMs;
                b.ap = f->ap;
                if (nowMs - b.moved > kLonelyMs) { b.moved = 0; (void)coopplace::putAt(m, f->chr, coopplace::Origin(m).here(b.home)); }
            }
            (void)b.hold.hold(m, f->chr, stands && !(b.low && nowMs - b.low > kPatienceMs), true);
        }
        std::erase_if(all, [](const Boss& b) { return !b.chr; });
    }
    // Before they are forgotten: whoever is still there may fall again.
    void letGo(const mem::Memory& m) {
        for (auto& b : all) if (const auto f = b.chr ? read(m, b.chr) : std::nullopt; f && f->handle == b.handle) b.hold.release(m);
        all.clear();
    }
    // After step(), and after whatever counts the hits of this frame (FoeLink): one that is down goes on for a copy of it.
    // Its body is the one the script knows, so it takes the place and the AP of the copy, and the copy's body falls.
    struct Handover { uint64_t original{}, copy{}; uintptr_t chr{}; };
    [[nodiscard]] std::optional<Handover> takeOver(const mem::Memory& m, const Reinforcements& work) {
        for (auto& b : all) {
            if (!b.chr || b.away || b.refused || !b.hold.held()) continue;
            const auto f = read(m, b.chr);
            if (!f || f->handle != b.handle || !f->active || f->ap != 1 || fallen(m, f->chr)) continue;  // held, not falling
            for (const auto& r : work.replicas()) {
                if (r.original != b.handle) continue;
                const auto c = read(m, r.chr);
                if (!c || c->handle != r.handle || !c->active || c->ap <= 1 || !work.ready(*c) || work.leaves(r.handle)) continue;
                const auto own = coopplace::now(m, f->chr), its = coopplace::now(m, c->chr);
                const auto d = data(m, f->chr);
                if (!own || !its || !d) continue;
                const auto ap = std::min(c->ap, std::max(2, f->apMax));
                const bool done = coopplace::putAt(m, f->chr, *its) && coopplace::putAt(m, c->chr, *own) && mem::put(m, d + off::Data_Ap, ap) && bringDown(m, c->chr);
                if (!done) {
                    (void)coopplace::putAt(m, f->chr, *own);
                    (void)coopplace::putAt(m, c->chr, *its);
                    (void)mem::put(m, d + off::Data_Ap, f->ap);
                    b.refused = true;
                    break;
                }
                b.low = 0;
                b.ap = ap;
                b.home = coopplace::Origin(m).map(*own);
                b.moved = std::max<uint64_t>(1, last);
                ++handovers;
                return Handover{b.handle, r.handle, b.chr};
            }
        }
        return {};
    }
    [[nodiscard]] unsigned takenOver() const noexcept { return handovers; }
    // The script has taken it back, and it has not got its copies again: what the friends take off theirs waits (Trial::waits).
    // Without its gauge not for ever: perhaps it is there only to fall.
    static constexpr uint64_t kReturnMs = 20000;
    [[nodiscard]] bool returns(uint64_t handle) const {
        return std::any_of(all.begin(), all.end(), [&](const Boss& b) { return b.handle == handle && b.away && (!b.back || last - b.back < kReturnMs); });
    }
    // At AP 1, waiting for the other one.
    [[nodiscard]] unsigned waiting() const noexcept {
        return unsigned(std::count_if(all.begin(), all.end(), [](const Boss& b) { return b.low && b.hold.held(); }));
    }
    [[nodiscard]] unsigned secondForms() const noexcept { return forms; }
private:
    struct Boss {
        uintptr_t chr{};
        uint64_t handle{}, low{}, hidden{}, lost{}, moved{}; // since when; moved: in the place of a copy, not hit since
        uint64_t back{};                            // there again, without its gauge
        int32_t ap{};                               // of the update before, while it is moved
        mem::Vec3 home{};                           // on the map
        bool away{}, refused{};
        revive::Survive hold{};
    };
    std::vector<Boss> all;
    uint64_t last{};
    unsigned forms{}, handovers{};
};
}  // namespace ac6::coopfoes
