#pragma once
// The enemies of a squad of 2 to 4 pilots: on every PC of a real squad, and in a sortie of one
// (AC6VR_COOP_FOES=2..4), so that their number and durability can be checked and felt on one PC. The
// numbers are those of coop_numbers.hpp. Every PC of a squad has to come to the same enemies, so
// they are made for the pilots there were when the map was entered, whoever leaves or joins later.
// Bosses, and the enemy ACs among them, wait for each other (coop_foes_boss.hpp), and each has its gauge
// (coop_boss_gauges.hpp). How many there are of an enemy is decided in one place, copiesOf().
// An enemy is copied when the mission's script has let it out and it is near, not before. The script itself
// knows nothing of the copies: they count for nothing in the mission's objectives.
#include "coop.hpp"
#include "coop_foes_boss.hpp"
#include "coop_foes_native.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <span>

namespace ac6::coopfoes {
class Trial {
public:
    struct Status {
        unsigned originals{}, replicas{};
        bool stopped{}; // the game did not answer a request: nothing more is made
        unsigned waiting{}, secondForms{}; // bosses that are down but for their copies; bosses that came back
        unsigned takenOver{}, gauges{};    // bosses that went on for a copy; gauges that are ours now
        unsigned stronger{}, again{};      // only stronger: how many are; how often one was made so once more
        unsigned known{}, crowded{};       // copies of enemies that the table of places knows; copies there was no room for
        bool operator==(const Status&) const = default;
    };
    static constexpr unsigned kMostReplicas = 40;   // at a time. The ones that are near wait for a free place, bosses do not
    static constexpr unsigned kKept = 12;           // places of the creator's set that the ones that wait leave for bosses and the ACs of friends
    static constexpr float kReach = 1000.f;         // metres
    static constexpr uint64_t kSettleMs = 3000, kLookMs = 1000, kSoonMs = 100;

    explicit Trial(unsigned pilots = 0) noexcept : pilots(pilots) {}
    // How many go out from now on. The map that is being played keeps its number.
    // `stronger`: no enemy is added, but every one is stronger (everyScale).
    void squad(unsigned n, bool stronger = false) noexcept { pilots = n; only = stronger; }
    // For how many pilots the enemies of a mission are made.
    [[nodiscard]] static constexpr unsigned pilotsIn(int32_t mission, unsigned n) noexcept {
        return std::find(kEvents.begin(), kEvents.end(), mission) != kEvents.end() ? std::min(n, 1u) : n;
    }
    // A test run: every enemy is treated as a boss, because there is not one in every mission.
    void everyBoss(bool yes) noexcept { rehearsal = yes; }
    // From here on it is not meant to fall at all: a part that is always whole again, a helper.
    static constexpr int32_t kNeverFalls = 500000;
    // How many of an enemy there are for a squad, itself among them. 1: only its durability goes with the squad.
    [[nodiscard]] static unsigned copiesOf(const Kind& k, const Reinforcements::Scale& s) noexcept {
        return isSingle(k) ? 1u : s.copies;
    }
    // A boss there is only one of (coop_foes_boss.hpp), or a part of one. `here`: the NpcParam of such bosses on this map.
    [[nodiscard]] static bool isLoneOrPart(const Kind& k, std::span<const int32_t> here) noexcept {
        return isAlone(k) || (!gimmick(k) && std::any_of(here.begin(), here.end(), [&](int32_t boss) { return belongsTo(k, boss); }));
    }
    // How much more AP these get, both the same, so that the parts go neither before it nor after it.
    [[nodiscard]] static float singleAp(const Kind& k, unsigned crew, std::span<const int32_t> here = {}) noexcept {
        if (isAlone(k)) return aloneScale(k, crew).ap;
        return isLoneOrPart(k, here) ? coopnumbers::of(coopnumbers::table.loneAp, crew, 1.f) : 1.f;
    }
    // And how strong each of them is. The strain stays as for one pilot: every pilot has a gauge (coop_foes_strain.hpp).
    [[nodiscard]] static Reinforcements::Scale scaleOf(const Kind& k, const Reinforcements::Scale& s, unsigned crew, std::span<const int32_t> here = {}) noexcept {
        if (k.model == kWorm) return {};
        if (isLoneOrPart(k, here)) return {1, singleAp(k, crew, here), 1.f};
        return {copiesOf(k, s), s.durability, 1.f};
    }
    // Without an AI: a missile to be stopped, a wall, a progress gauge. Never copied, and never made stronger.
    [[nodiscard]] static constexpr bool gimmick(const Kind& k) noexcept { return isGimmick(k); }
    [[nodiscard]] static std::optional<Reinforcements::Scale> scaleFor(unsigned pilots) {
        if (pilots < 2 || pilots > 4) return {};
        CoopSession squad(1);
        for (unsigned id = 2; id <= pilots; ++id) (void)squad.admit(1, id, true, true);
        if (squad.size() != pilots) return {};
        const auto s = squad.scale(CoopSession::Boss::SinglePhase);
        return Reinforcements::Scale{s.enemies, s.durability, s.staggerResistance};
    }
    // Once per frame. `playing`: the player's AC is on a map, under control, no scene and no pause.
    // `mission`: any number that changes with the map. A new one starts from nothing, because the
    // game has taken the old enemies away with their map.
    Status step(const mem::Memory& m, uint64_t nowMs, bool playing, uint64_t mission) {
        ready = false;
        if (mission != map) {
            map = mission;
            gauges.forget(m);
            // The enemies of the old map use its rows until they are gone: kept until the new map is played.
            if (work) { work->abandon(); if (crew > 1 || work->owes()) old.push_back(std::move(*work)); }
            work.reset();
            bosses.letGo(m);
            bosses = {};
            strong = {};
            here.clear();
            hidden.clear();
            dressing.clear();
            status = {};
            since = looked = 0;
        }
        if (work) work->forgetGone(m);
        const auto n = work ? crew : pilots;
        auto scale = scaleFor(n);
        // Alone again, and an enemy may still be there from a map of the squad: it gets back what it has for one pilot.
        if (!scale && n < 2 && (work || !old.empty())) scale = Reinforcements::Scale{};
        if (!scale) return status;
        if (!playing) { since = 0; return status; }
        if (!since) since = nowMs;
        if (nowMs >= looked + kSoonMs) { looked = nowMs; dress(enemies(m, kStandInNpc), nowMs); }
        if (nowMs - since < ((work ? onlyNow : only) ? kSoonMs : kSettleMs)) return status;
        if (coopplace::moves(m)) return status;                // the game moves its origin: the next frame again
        ready = true;
        if (!work) {
            work.emplace();
            for (const auto& o : old) work->inherit(o);
            crew = pilots;
            onlyNow = only;
            able = 0;
        }
        old.clear();
        // Later waves are found by looking again.
        if (nowMs >= look) {
            look = nowMs + (onlyNow ? kSoonMs : kLookMs);
            if (onlyNow) return strengthenAll(m, *scale, nowMs);
            const auto all = enemies(m, kStandInNpc);
            if (crew < 2) work->only(m, all);
            status.again += work->keep(m, all);
            follow(m, all, *scale, nowMs);
            strong = {};
            here.clear();
            for (const auto& f : all) if (crew > 1 && isLone(f.kind)) {
                here.push_back(f.kind.npc);
                if (f.active) strong.bosses.push_back(f.kind.npc);
            }
            // Every one that is out has the AP of the squad, also far away and where there is no room for copies: what the friends take
            // off theirs is meant for that. A boss gets it with its gauge.
            if (crew > 1) for (const auto& f : all) if (takes(f) && !isBoss(f.kind) && dressed(f, nowMs)) work->harden(m, f, scaleOf(f.kind, *scale, crew, here).durability);
            standIns(m, all);
            level(m, all);
            work->sides(m, all);
            (void)work->effects(m, all);
            auto room = std::max<ptrdiff_t>(0, std::min(ptrdiff_t(kMostReplicas) - ptrdiff_t(work->extra(m)), ptrdiff_t(freePlaces(m)) - ptrdiff_t(work->coming()) - ptrdiff_t(kKept)));
            // The nearest comes first. So nobody gets copies while an AC is out that has not got its parts: the next look is soon.
            const bool later = std::any_of(all.begin(), all.end(), [&](const Foe& f) { return f.active && hostile(f.team) && !gimmick(f.kind) && !work->planned(f.handle) && !dressed(f, nowMs); });
            if (later) look = nowMs + kSoonMs;
            for (const auto& f : later ? std::vector<Foe>{} : waiting(m, all, *scale)) {
                const auto how = scaleOf(f.kind, *scale, crew, here);
                const auto copies = how.copies;
                const bool single = copies == 1;
                if (status.stopped && !single) continue;
                if (ptrdiff_t(copies) - 1 > room && !isBoss(f.kind)) { makeRoom(m, all); break; }
                if (!work->plan(m, std::span(&f, 1), how)) continue;
                room -= ptrdiff_t(copies) - 1;
                if (single) continue;
                ++status.originals;
                if (rehearsal || isBoss(f.kind)) bosses.watch(f);
            }
        }
        work->tick(m, nowMs);                                  // also when it has failed: what the game was lent is given back
        status.replicas = unsigned(work->replicas().size());
        status.known = work->atKnownPlaces();
        status.crowded = work->withoutRoom();
        status.stopped |= work->failed();
        return bossesOf(m, nowMs, *scale);
    }
    // After step() and after the hits of this frame are counted. If a boss has gone on for its copy: both, for whoever
    // keeps count of them (FoeLink::change). `target`: whom the pilot has locked on to.
    std::optional<Bosses::Handover> after(const mem::Memory& m, uint64_t nowMs, uint64_t target = mem::kNoHandle) {
        if (!ready || !work) return {};
        const auto h = bosses.takeOver(m, *work);
        if (h) gauges.change(m, h->original, h->chr, h->copy);
        gauges.step(m, work->replicas(), nowMs, target);
        status.takenOver = bosses.takenOver();
        status.gauges = gauges.shown();
        return h;
    }
    [[nodiscard]] const Status& state() const noexcept { return status; }
    // The bosses there is only one of that are on the map now, and what their hits do to the pilots (coop_foes_hit.hpp).
    // `everybody`: every other enemy, too, by everyScale(). A point that a boss shoots from is known only by its boss. `added`: those
    // that there may be more of (isAdded).
    struct Attack { float factor{1.f}; std::vector<int32_t> bosses; bool everybody{}; float added{1.f}; };
    // How many can fight now: neither shot down nor gone. It goes for the hits alone, at once and as often as it changes. 0: not
    // known for the moment.
    void standing(unsigned n) noexcept { if (n) able = n; }
    [[nodiscard]] Attack attack() const {
        if (!work) return {};
        auto a = strong;
        const auto n = std::min(able ? able : crew, crew);
        const auto& t = coopnumbers::table;
        a.factor = coopnumbers::of(onlyNow ? t.attack : t.loneAttack, n, 1.f);
        a.added = onlyNow ? 1.f : coopnumbers::of(t.addedAttack, n, 1.f);
        return a;
    }
    // How much more AP it has than for one pilot. What it repairs is worth as much more (FoeLink::Frame).
    [[nodiscard]] float factor(const Foe& f) const { return work ? work->factor(f.handle) : 1.f; }
    // This one has still to get its AP or its copies, so what the friends have taken off theirs waits (FoeLink::Frame). Every enemy
    // that is out gets the AP within a second. For the copies only a boss waits.
    [[nodiscard]] bool waits(const Foe& f) const {
        const auto n = work ? crew : pilots;
        if (n < 2 || n > 4 || !takes(f)) return false;
        if (bosses.returns(f.handle)) return true;
        if (work && work->has(f)) return false;
        const bool stronger = work ? onlyNow : only;
        const auto s = scaleFor(n);
        if ((stronger ? everyScale(f.kind, n).ap : s ? scaleOf(f.kind, *s, n, here).durability : 1.f) > 1.f) return true;
        // One that is to have copies gets them with its gauge, and is held from then on. Before that it would fall for nothing
        // but the hits of a friend who is further on, and the mission would go on here without a fight.
        if (stronger || status.stopped || !isBoss(f.kind)) return false;
        return s && copiesOf(f.kind, *s) > 1;
    }
    // The ones that were made for this map, in the order of their creation. Valid until the next step().
    [[nodiscard]] std::span<const Reinforcements::Replica> copies() const noexcept {
        return work ? std::span<const Reinforcements::Replica>(work->replicas()) : std::span<const Reinforcements::Replica>{};
    }
    [[nodiscard]] size_t kept() const noexcept { return old.size(); }  // maps whose rows are still in memory
private:
    unsigned pilots, crew{};
    unsigned able{};                                           // to fight; 0: all of them
    bool only{}, onlyNow{};
    bool rehearsal{};
    uint64_t map{}, since{}, look{};
    std::optional<Reinforcements> work;
    std::vector<Reinforcements> old;
    Bosses bosses;
    BossGauges gauges;
    Attack strong;
    std::vector<int32_t> here;                                 // the bosses there is only one of on this map: NpcParam
    std::map<uint64_t, uint64_t> hidden;                       // by handle: since when the script has a whole enemy off the map; 0: its copies went
    // An AC has 10000 AP when it comes out, and what it is to have with its parts, some 60 ms later (fit-lead-probe-1, fit-row-2055-ac). From that
    // it is worked out what it gets, and its row keeps it. So one that has not had the same AP for so long is left for the next look.
    static constexpr uint64_t kDressedMs = 300;
    std::map<uint64_t, std::pair<int32_t, uint64_t>> dressing; // by handle: its AP, -1 while it is not out; since when
    uint64_t looked{};                                         // when that was looked at
    bool ready{};
    Status status;
    void dress(std::span<const Foe> all, uint64_t nowMs) {
        std::erase_if(dressing, [&](const auto& d) { return std::none_of(all.begin(), all.end(), [&](const Foe& f) { return f.handle == d.first; }); });
        for (const auto& f : all) if (f.kind.chara >= 0) {
            const std::pair is{f.active ? f.apBase : -1, nowMs};
            if (const auto [d, first] = dressing.emplace(f.handle, is); !first && d->second.first != is.first) d->second = is;
        }
    }
    [[nodiscard]] bool dressed(const Foe& f, uint64_t nowMs) const {
        const auto d = dressing.find(f.handle);
        return f.kind.chara < 0 || (d != dressing.end() && d->second.first == f.apBase && nowMs - d->second.second >= kDressedMs);
    }
    // Every enemy that is out, however far, as soon as it is out, and again when the game has made it anew.
    const Status& strengthenAll(const mem::Memory& m, const Reinforcements::Scale& scale, uint64_t nowMs) {
        const auto all = enemies(m, kStandInNpc);
        if (crew < 2) work->only(m, all);
        status.again += work->keep(m, all);
        for (const auto& f : all) {
            if (!takes(f) || !dressed(f, nowMs)) continue;
            if (const auto s = everyScale(f.kind, crew); (s.ap > 1.f || crew < 2) && work->plan(m, std::span(&f, 1), {1, s.ap, 1.f})) status.stronger += s.ap > 1.f;
        }
        standIns(m, all);
        level(m, all);
        strong = {1.f, {}, true};
        for (const auto& f : all) if (f.active && crew > 1 && isLone(f.kind)) strong.bosses.push_back(f.kind.npc);
        return bossesOf(m, nowMs, scale);
    }
    // The gauge of a boss that is on another body goes with the boss.
    void standIns(const mem::Memory& m, std::span<const Foe> all) {
        for (const auto& f : all) if (std::find(kStandInNpc.begin(), kStandInNpc.end(), f.kind.npc) != kStandInNpc.end() &&
            std::any_of(all.begin(), all.end(), [&](const Foe& boss) { return standsFor(f.kind, boss.kind); })) work->raise(m, f, coopnumbers::of(onlyNow ? coopnumbers::table.bossAp : coopnumbers::table.loneAp, crew, 1.f));
    }
    // The game gives such a gauge the hits of this PC alone. It is brought down to what the friends have left of the boss, too,
    // once it shows nothing but the boss (its parts are gone).
    void level(const mem::Memory& m, std::span<const Foe> all) const {
        if (crew < 2) return;
        for (const auto& f : all) if (std::find(kStandInNpc.begin(), kStandInNpc.end(), f.kind.npc) != kStandInNpc.end()) for (const auto& boss : all) {
            int32_t now{};
            if (!standsFor(f.kind, boss.kind) || !work->has(f) || !work->has(boss) || boss.ap >= boss.apMax || boss.ap >= f.ap || f.ap > boss.apMax + f.apMax / 50) continue;
            if (const auto d = data(m, f.chr); d && mem::get(m, d + off::Data_Ap, now) && now + boss.ap - f.ap > 0) (void)mem::put(m, d + off::Data_Ap, now + boss.ap - f.ap);
        }
    }
    // One that is near has no place for its copies: those of one that the pilot has left far behind go. They come back with it, as new ones.
    void makeRoom(const mem::Memory& m, std::span<const Foe> all) {
        for (const auto& f : all) if (!f.active && !isBoss(f.kind) && !hidden.contains(f.handle) && work->planned(f.handle) && work->stands(m, f.handle) && isFarOff(m, f)) {
            work->dismiss(f.handle);
            hidden[f.handle] = 0;
            return;
        }
    }
    // The script takes some enemies off the map again, whole as they are. Their copies go too, and come back with them. (A
    // boss: class Bosses, which also knows its forms.) One that is only far from the pilot keeps them: every PC has its own pilot,
    // and the same copy has the same number on all of them.
    void follow(const mem::Memory& m, std::span<const Foe> all, const Reinforcements::Scale& scale, uint64_t nowMs) {
        for (const auto& f : all) {
            if (!work->planned(f.handle) || isBoss(f.kind) || rehearsal) continue;
            const auto h = hidden.find(f.handle);
            if (!f.active) {
                if (isFarOff(m, f)) { if (h != hidden.end() && h->second) hidden.erase(h); continue; }
                if (h == hidden.end()) hidden.emplace(f.handle, nowMs);
                else if (h->second && nowMs - h->second >= Bosses::kAwayMs) { work->dismiss(f.handle); h->second = 0; }
            } else if (h != hidden.end()) {
                if (const auto how = scaleOf(f.kind, scale, crew, here); !h->second && how.copies > 1 && !work->stands(m, f.handle)) work->again(m, f, how);
                hidden.erase(h);
            }
        }
    }
    [[nodiscard]] bool takes(const Foe& f) const { return f.active && hostile(f.team) && !gimmick(f.kind) && f.apBase > 1 && baseOf(f) < kNeverFalls; }
    // Its AP for one pilot, also when it has got more here, on this map or on the one before.
    [[nodiscard]] int32_t baseOf(const Foe& f) const {
        if (work) return work->before(f);
        for (const auto& o : old) if (const auto b = o.before(f); b != f.apBase) return b;
        return f.apBase;
    }
    const Status& bossesOf(const mem::Memory& m, uint64_t nowMs, const Reinforcements::Scale& scale) {
        bosses.step(m, nowMs, *work, {scale.copies, scale.durability, 1.f});  // the strain as for one pilot, in every form
        status.waiting = bosses.waiting();
        status.secondForms = bosses.secondForms();
        return status;
    }
    // The enemies that are out and not planned yet, bosses and the nearest first. Those that get copies only within reach, and
    // a boss of them when its gauge is there: before that it cannot be hit, and a copy could be.
    std::vector<Foe> waiting(const mem::Memory& m, std::vector<Foe> all, const Reinforcements::Scale& scale) const {
        const auto me = mem::physicsPose(m, mem::localPlayer(m));
        if (!me) return {};
        const auto away = [&](const Foe& f) {
            const float x = f.position.x - me->position.x, y = f.position.y - me->position.y, z = f.position.z - me->position.z;
            return x * x + y * y + z * z;
        };
        std::erase_if(all, [&](const Foe& f) {
            if (!f.active || !hostile(f.team) || gimmick(f.kind) || work->planned(f.handle)) return true;
            if (singleAp(f.kind, crew, here) > 1.f) return false;
            return !(away(f) <= kReach * kReach) || (copiesOf(f.kind, scale) > 1 && !rehearsal && isBoss(f.kind) && !gauge::shown(m, f.handle)); });
        std::stable_sort(all.begin(), all.end(), [&](const Foe& a, const Foe& b) {
            const bool first = isBoss(a.kind), second = isBoss(b.kind);
            return first != second ? first : away(a) < away(b);
        });
        return all;
    }
};
}  // namespace ac6::coopfoes
