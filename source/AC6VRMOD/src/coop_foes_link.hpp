#pragma once
// The enemies of this PC's running game, kept the same as those of the other PCs of the squad: reads and writes for
// SharedDamage and SharedPlaces (coop_foes_shared.hpp). Only values of heap objects: the present AP (+0x278), the
// shield of a boss (coop_foes_shield.hpp) and the place of the body (coop_put_place.hpp). No code is called or changed, nothing here knows Steam.
//
//  - A hit counts for the squad when the own pilot made it: every hit is seen with who made it (HitWatch, coop_foes_hit.hpp).
//    What a friend's AC does here is given back; the friend's own PC tells of it. What the mission's allies do counts as
//    much as on the PC where they did most.
//  - A script may hold the AP at a part of the whole until the next stage (2004[1034] and [1035]). Writes stop there, too:
//    below it the game would lift the AP again with the next hit. The rest is taken off when the stage lets go.
//  - An enemy that has come to AP 0 anywhere gets AP 0 here, and the game does the rest. A boss of a pair is held at
//    AP 1 while the other one stands (coop_foes_native.hpp): 0 is written again until it is let go. With more AP than
//    that it is whole again, in another form, and is fought from there.
//  - An enemy AC repairs itself by a number of AP. That is as much more as its AP is for a squad (Frame::factor), and
//    counts once for all, whoever's enemy did it first.
//  - The leader's PC says where the enemies are. The others leave theirs alone while they are within a metre of it, and put
//    them nearer in single steps when they are not: put a metre aside once, one walks on (fit-foes-4), put in every update
//    it stops (fit-foes-2). At once when they are far off. Enemies that are not out yet (Foe::active) are left alone.
//  - The game has only those enemies out that are within a kilometre of the own pilot (three PCs, 2026-12-26). Of one that the
//    leader does not tell of, a friend who has it does: the first one, and of two at once the one with the lower number. When it
//    comes out at the leader's, too, it goes to where the friend has it, and the leader tells of it from there. Else every
//    enemy that the friends are fighting would be back at its post as soon as the leader comes near.
//
// update() on one thread. hear() and packets() may be called on another. docs/coop_game_link.md, chapter 5.
#include "coop_foes_hit.hpp"
#include "coop_foes_native.hpp"
#include "coop_foes_shared.hpp"
#include "coop_foes_shield.hpp"
#include "coop_origin.hpp"
#include "coop_put_place.hpp"
#include "coop_script_help.hpp"
#include <functional>

namespace ac6::coopfoes {
namespace off {
constexpr uint32_t Chr_LastAttacker = 0x310;                   // FieldInsHandle, all ones = nobody: who has brought it down
constexpr uint32_t Data_Floor = 0x2C4, Data_FloorPart = 0x2C8, Data_Floors = 0x384;   // int; float of the whole; bits 4 and 8: in force, bit 1: never destroyed
constexpr uint32_t State_Now = 0x20;                           // bit 1: the motion that it is in keeps it from being destroyed (its mark 96)
constexpr uint32_t Effects_Kinds = 0x28, Effect_Row = 0x08, Effect_Over = 0x64, Row_Kind = 0x15E;  // which kinds are there, in fifteen groups of 4 bits; its row; does not count; u16
}
// Its motion, or an effect of the kind 0x8F, keeps it from being destroyed: the rest of the game's question 0x14082A290, asked
// before a hit writes AP 0. The boss of model 4250 has such an effect from the start until it has its AP back for the second form, 40 s after
// AP 1. With AP 0, which only the hits of two pilots together could give it, it would fall in the first one (BACKLOG 231).
[[nodiscard]] inline bool cannotFall(const mem::Memory& m, uintptr_t chr) noexcept {
    constexpr uint16_t kind = 0x8F;
    constexpr uint64_t group = 0xFull << (kind % 15 + 1) * 4;
    uint64_t behind{}, state{}, kinds{}, at{};
    uint32_t now{};
    if (mem::get(m, chr + off::Chr_Behind, behind) && behind && mem::get(m, uintptr_t(behind) + off::Behind_State, state) && state &&
        mem::get(m, uintptr_t(state) + off::State_Now, now) && now & 2) return true;
    const auto list = mem::ptr(m, chr + off::Chr_Effects);
    if (!list || !mem::get(m, list + off::Effects_Kinds, kinds) || !(kinds & group) || !mem::get(m, list + off::Effects_First, at)) return false;
    for (unsigned n = 0; at && n < 256; ++n) {
        uint64_t row{};
        uint32_t over{};
        uint16_t is{};
        if (!mem::plausible(at) || !mem::get(m, uintptr_t(at) + off::Effect_Row, row) || !mem::get(m, uintptr_t(at) + off::Effect_Over, over)) return false;
        // A row is 956 bytes long, so every second one is at no multiple of 8 (this boss's, too): no question for a pointer to an object here.
        if (!(over & 0x800C0003) && mem::get(m, uintptr_t(row) + off::Row_Kind, is) && is == kind) return true;
        if (!mem::get(m, uintptr_t(at) + off::Effect_Next, at)) return false;
    }
    return false;
}
// The least AP the game lets it have now, as its own 0x14082C6A0 finds it. 0: none.
[[nodiscard]] inline int32_t apFloor(const mem::Memory& m, const Foe& f) noexcept {
    const auto d = data(m, f.chr);
    uint8_t on{};
    int32_t least{};
    float part{};
    if (!d || !mem::get(m, d + off::Data_Floors, on)) return 0;
    const int32_t alive = on & 0x11 || cannotFall(m, f.chr);   // the script's own, or a boss that waits for the other one; or it is itself
    if (on & 8) least = mem::get(m, d + off::Data_FloorPart, part) && part > 0 && part <= 1 ? int32_t(float(f.apMax) * part) : 0;
    else if (!(on & 4) || !mem::get(m, d + off::Data_Floor, least)) least = 0;
    return std::clamp(least, alive, std::max(alive, f.apMax));
}

// One write of AP: what is to change is added to the AP of this moment, so that a hit since the reading is not lost.
[[nodiscard]] inline std::optional<int32_t> changeAp(const mem::Memory& m, const Foe& f, int32_t want) noexcept {
    uint64_t handle{};
    int32_t now{};
    const auto d = data(m, f.chr);
    if (!d || !mem::get(m, f.chr + off::Chr_Handle, handle) || handle != f.handle || !mem::get(m, d + off::Data_Ap, now)) return {};
    if (now <= 0) return now;                                  // destroyed since: that stays
    const auto next = int32_t(std::clamp<int64_t>(int64_t(now) + want - f.ap, std::min(now, apFloor(m, f)), std::max(f.apMax, now)));
    return (next > 0 ? mem::put(m, d + off::Data_Ap, next) : bringDown(m, f.chr)) ? std::optional(next) : std::nullopt;
}
// The mark "never destroyed" away. With it a hit at AP 0 writes AP 1 (0x14082C6A0), and with AP above 0 the game takes back that it is
// falling (0x14080F9BE): its AI goes on with the next motion. The Ice Worm's script puts the mark there again as soon as the worm
// does not lie there any more (event 2811), and its last motion is no lying: who still shot at it stood there with a worm at AP 0
// for good, while the script waited for the end of that motion (three PCs, 2026-12-31, BACKLOG 231).
inline void letFall(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto d = data(m, chr);
    uint8_t on{};
    if (d && mem::get(m, d + off::Data_Floors, on) && on & 1) (void)mem::put(m, d + off::Data_Floors, uint8_t(on & ~1));
}
// What it has to move is added to where it is by now. `jump`: the ground under it is looked for anew.
[[nodiscard]] inline bool changePlace(const mem::Memory& m, const Foe& f, const mem::Vec3& by, bool jump) noexcept {
    uint64_t handle{};
    return mem::get(m, f.chr + off::Chr_Handle, handle) && handle == f.handle && coopplace::shift(m, f.chr, by, jump);
}

class FoeLink {
public:
    using Pilot = SharedDamage::Pilot;
    static constexpr float kNear = 1.f, kFar = 25.f, kStep = 3.f;  // m: left alone; check for a reset; height left to the ground
    // An AC or a boss flies at up to hundreds of metres a second, and its AI here flies it elsewhere all the time. Put nearer in
    // steps, it jerked: 2.4 and 4.4 of them a second, most of them over 25 m, in the first game over the internet (BACKLOG 209).
    // So it is drawn after the leader's in every update, as the AC of a friend is (Squadron::steer).
    static constexpr float kSlow = 150.f, kLeap = 60.f;        // ms: to a third of the way; m: check for a reset
    static constexpr uint64_t kListens = 500;                  // ms after a load or a pause in which nobody begins to tell: somebody may do so already
    static constexpr uint64_t kTakes = 5000;                   // ms: the leader tells of it then also when its own one has not come to it
    static constexpr unsigned kLate = 3;                       // updates
    static constexpr int32_t kHeld = 1;                        // AP
    static constexpr int32_t kLeastRepair = 1000;              // AP. A repair kit of an AC is worth 4000 to 6000
    static constexpr uint64_t kAgain = 250;                    // ms between two tries at one that is held
    static constexpr uint64_t kFull = 1000;                    // ms: the longest wait until the game updates an enemy in every frame
    static constexpr uint64_t kStands = 10000, kStays = 30000; // ms with AP 0 and not dead: that is ended; its body is still there: said once
    static constexpr uint64_t kSinks = 5000;                   // ms after its death in every frame, too
    static constexpr unsigned kTries = 3;
    // The Ice Worm goes its way by animations as long as the map: moved by a hand it would come out of the ground elsewhere.
    static constexpr std::array<int32_t, 1> kOwnWay{6250};
    struct Frame {
        int32_t mission{};
        uint32_t load{};                                       // another number whenever the mission was loaded, never 0
        bool leader{};
        std::span<const uint64_t> friends{};                   // the handles of the friends' ACs on this PC
        std::span<const Reinforcements::Replica> copies{};     // in the order of their creation
        bool behind{};                                         // the friends are a stage further on: shields do not hold here
        HitWatch* hits{};                                      // who has hit whom here. Without: the strain is not shared
        std::function<float(const Foe&)> factor{};             // how much more AP it has here than for one pilot
        std::function<bool(const Foe&)> waits{};               // it has still to be made stronger: the friends' hits come after that
        // It staggers at a friend's: begin that here, now (coop_foes_reaction.hpp). Without it, or if nothing comes of it, its
        // gauge is full until the next hit does it, for three seconds at most.
        std::function<bool(const Foe&)> staggers{};
        std::function<bool(uintptr_t)> flown{};                // its place is seen to by somebody else (coop_foes_lead.hpp)
        std::function<bool(const Foe&)> holds{};               // its script is not ready: no friend's hit breaks its shield now (coop_script_radio.hpp)
        uint64_t guard{};                                      // ms: so long after a stagger next to nothing fills a gauge (guardMs)
        double share{friendPart(2)};                           // what the hit of a friend adds to the own gauge (friendPart)
        Pilot self{};                                          // the own number, as hear() has those of the others
    };
    struct Count { unsigned foes{}, hits{}, given{}, taken{}, destroyed{}, moved{}, put{}, refused{}, strained{}, staggered{}, reacted{}, repaired{}, guarded{}, waiting{}, tells{}, follows{}; };  // the last three as `foes`: now

    // For the log. What became of an enemy here: it came out, went away again, fell - by the own pilot (o), a friend's AC here (f),
    // a friend told of it (t), nobody of the squad (-) -, follows another pilot's from now on, or is told of from here after that.
    // Ended: it stood there with AP 0, and has got the mark that ends that. Stays: its body is still out half a minute after it fell.
    struct News { enum class What : uint8_t { Out, Gone, Fell, Follows, Tells, Ended, Stays } what{}; Key key; int32_t ap{}, most{}; char hand{'-'}; Pilot by{}; float off{}; };
    [[nodiscard]] std::vector<News> news() { const std::scoped_lock hold(lock); return std::exchange(said, {}); }
    // Every enemy that is out, the nearest first. No place of the map: how far it is from the own pilot, and from where it should be.
    struct Line { Key key; int32_t ap{}, most{}; float d{}, off{}, worst{}; unsigned moved{}, put{}; bool tells{}; Pilot by{}; };
    [[nodiscard]] std::vector<Line> lines() {
        const std::scoped_lock hold(lock);
        std::vector<Line> all;
        for (auto& [handle, s] : known) if (s.out && !s.dead) {
            all.push_back({s.key, s.ap, s.most, s.d, s.off, std::exchange(s.worst, s.off), std::exchange(s.moved, 0u), std::exchange(s.put, 0u), s.tells, s.by});
        }
        std::stable_sort(all.begin(), all.end(), [](const Line& a, const Line& b) { return a.d < b.d; });
        return all;
    }

    void update(const mem::Memory& m, const Frame& f, uint64_t now) {
        const std::scoped_lock hold(lock);
        if (!f.load || !mem::localPlayer(m)) return;
        world = f.load;
        if (f.hits && f.hits->looking() && ++late <= kLate) return;  // in the middle of a hit: with the next update
        late = 0;
        if (f.hits) f.hits->friendsAre(f.friends);
        if (f.load != frame || f.mission != mission) {
            mission = f.mission;
            frame = f.load;
            leader = f.leader;
            known.clear();
            places.clear();
            for (auto& [id, p] : told) p.begin(now);
            resumed = now;
            wire.clear();
            damage.begin(mission, frame, now);
            shield.begin(mission, frame, now);
            strain.begin(mission, frame, now);
            if (f.hits) (void)f.hits->take();
            last = now;
        }
        leader = f.leader;
        myself = f.self;
        if (leader) leads = 0;
        strain.friends(f.share);
        const auto me = mem::getOr(m, mem::localPlayer(m) + off::Chr_Handle, mem::kNoHandle);
        if (now - last > SharedPlaces::kOld) {                 // a film, or a window that stops this world: the others' enemies have gone on
            resumed = now;
            for (auto& [handle, s] : known) s.tells = false;
        }
        last = now;
        count.foes = count.waiting = count.tells = count.follows = 0;
        find(m, f);
        std::vector<std::pair<float, SharedPlaces::Foe>> mine;
        std::vector<uint64_t> guarded;
        const auto squad = pilots(m, f);
        const auto whose = [&](uint64_t by) {
            return by == me ? SharedDamage::By::Own
                 : std::find(f.friends.begin(), f.friends.end(), by) != f.friends.end() ? SharedDamage::By::Friend : SharedDamage::By::Other;
        };
        const coopplace::Origin origin(m);
        for (const auto handle : f.friends) known.erase(handle);  // also in the place of a copy that is gone
        // First what there is, then who has done it: a hit between the two is known here already, and seen in the next update.
        std::map<uint64_t, std::optional<Foe>> is;
        for (const auto& [handle, s] : known) is[handle] = read(m, s.chr);
        const bool moving = coopplace::moves(m);               // after the places were read
        struct Did { std::array<SharedStrain::Added, 3> strain; SharedDamage::Hits ap, shield; };
        std::map<uint64_t, Did> did;
        if (f.hits) for (const auto& h : f.hits->take()) {
            const auto who = whose(h.by);
            auto& d = did[h.of];
            d.strain[size_t(who)].quick += h.strain.quick;
            d.strain[size_t(who)].lasting += h.strain.lasting;
            if (who == SharedDamage::By::Other) continue;
            (who == SharedDamage::By::Own ? d.ap.own : d.ap.friends) += h.ap;
            (who == SharedDamage::By::Own ? d.shield.own : d.shield.friends) += int32_t(std::ceil(h.shield * kShieldUnit));
        }
        for (auto k = known.begin(); k != known.end();) {
            auto foe = is[k->first];
            // A copy that is in the list no more is gone, too: somebody else has got its handle.
            const bool listed = k->second.first || std::any_of(f.copies.begin(), f.copies.end(), [&](const auto& c) { return c.handle == k->first; });
            if (!foe || foe->handle != k->first || !listed) {  // off the map
                // The last hits on it have brought it down, and its wreck is gone already, as after a time without friends.
                const auto& gone = k->second;
                if (const auto d = did.find(k->first); d != did.end() && !gone.dead && gone.ap > 0 && int64_t(d->second.ap.own) + d->second.ap.friends >= gone.ap)
                    (void)damage.step(gone.key, 0, d->second.ap, now);
                if (gone.out && !gone.dead) note(News::What::Gone, gone);
                k = known.erase(k);
                continue;
            }
            auto& s = k->second;
            ++k;
            const bool ownWay = std::find(kOwnWay.begin(), kOwnWay.end(), foe->kind.model) != kOwnWay.end();
            if (s.dead && ownWay) letFall(m, foe->chr);        // in every update, and also while it cannot be seen
            if (!foe->active && foe->ap > 0 && !(s.dead && ownWay)) {
                ++count.waiting;
                if (s.out) note(News::What::Gone, s);
                s.out = s.tells = false;
                s.by = 0;
                continue;
            }
            if (s.dead) {
                if (foe->ap <= kHeld || mendedWhileHeld(m, s, *foe)) {
                    (void)damage.repair(s.key, 0, 0, 0, foe->apMax, now);  // a friend's has repaired itself before it knew: lost, too
                    if (foe->ap > 0 && (ownWay || now - s.tried >= kAgain)) { s.tried = now; (void)changeAp(m, *foe, 0); }
                    if (foe->ap <= 0) falls(m, s, *foe, now);
                    continue;
                }
                s.dead = s.stays = false;
                s.downed = s.died = s.stood = 0;
                s.ended = 0;
                // Whole again, in another form. The mission's own one is the first again on every PC, whoever fell last there.
                if (const Key own{foe->handle, foe->kind.npc, 0}; s.first && s.key != own) {
                    for (auto& [h, other] : known) if (&other != &s && other.key == own) other.key = s.key;  // the body that fell as it
                    s.key = own;
                }
                s.ap = foe->ap;
                damage.set(s.key, foe->ap);
            }
            ++count.foes;
            if (!std::exchange(s.out, true)) note(News::What::Out, s, '-', &*foe);
            // Without the watch: the game notes who it was only with the hit that brings it down.
            const auto who = whose(mem::getOr(m, foe->chr + off::Chr_LastAttacker, mem::kNoHandle));
            const auto& own = did[foe->handle];
            count.hits += f.hits ? own.ap.own > 0 : s.ap > foe->ap && who == SharedDamage::By::Own;
            repair(m, f, s, *foe, own.ap, now);
            const auto floor = f.waits && f.waits(*foe) ? std::max(foe->ap, 1) : apFloor(m, *foe);
            const bool stood = foe->ap > 0;
            if (const auto want = f.hits ? damage.step(s.key, foe->ap, own.ap, now, floor) : damage.step(s.key, foe->ap, who, now, floor)) {
                if (*want <= 0 && foe->ap > 0 && waitsForFrames(m, s, *foe, now)) damage.refused(s.key, foe->ap, *want);  // comes again with the next update
                else {
                    (*want > foe->ap ? count.given : count.taken) += 1;
                    const auto got = changeAp(m, *foe, *want);
                    if (!got) { ++count.refused; damage.refused(s.key, foe->ap, *want); }
                    else if (*got <= 0 && *want > 0) { s.ap = *want; continue; }  // shot down since the reading: that is seen next time
                    else foe->ap = *got;
                }
            }
            s.ap = foe->ap;
            if (foe->ap <= 0) {
                s.dead = true;
                s.out = false;
                s.tried = s.downed = s.stood = now;
                s.died = 0;
                everyFrame(m, foe->chr);
                ++count.destroyed;
                note(News::What::Fell, s, stood ? 't' : (f.hits ? own.ap.own > 0 : who == SharedDamage::By::Own) ? 'o' : (f.hits ? own.ap.friends > 0 : who == SharedDamage::By::Friend) ? 'f' : '-');
                continue;
            }
            s.d = squad.empty() ? 0.f : std::hypot(foe->position.x - squad.front().x, foe->position.y - squad.front().y, foe->position.z - squad.front().z);
            const bool holds = f.holds && f.holds(*foe);
            if (!(f.hits ? shareShield(m, *foe, s.key, shield, own.shield, now, f.behind, holds) : shareShield(m, *foe, s.key, shield, who, now, f.behind, holds))) ++count.refused;
            if (const auto at = f.hits ? strainOf(m, foe->chr) : std::nullopt) {
                const auto more = strain.step(s.key, own.strain, at->down, now);
                count.staggered += more.begins;
                if (more.begins && f.staggers) count.reacted += f.staggers(*foe);
                count.strained += more.quick || more.lasting;
                if (!s.strain.step(m, *foe, *at, more, more.fill ? StaggerRows::limit(m, foe->chr) : 0, now)) ++count.refused;
                // While it lies there, too: the first hit after it comes before the next update. Once over it does not come
                // back, also when there are more pilots again. The Ice Worm is as the game has it.
                if (at->down || more.wipe) s.up = now;
                if (s.up && now - s.up < f.guard && foe->kind.model != kWorm) guarded.push_back(foe->handle), count.guarded += s.fell && !at->down;
                else if (!at->down) s.up = 0;
                s.fell = at->down;
            }
            if (!hostile(foe->team) || ownWay) continue;
            const auto at = origin.map(foe->position);         // as the others hear it, whatever their game counts from
            if (!s.steady.step(at, moving)) continue;
            if (!leader && f.flown && f.flown(foe->chr)) { s.tells = false; continue; }
            if (const auto to = teller(s.key, f.self, s.tells, now)) {
                const auto here = origin.here(to->at);
                if (!s.by) s.follows = now;
                s.off = std::hypot(here[0] - foe->position.x, here[1] - foe->position.y, here[2] - foe->position.z);
                s.worst = std::max(s.worst, s.off);
                if (!leader || (s.off >= kStep && now - s.follows < kTakes)) {
                    s.tells = false;
                    ++count.follows;
                    if (std::exchange(s.by, to->by) != to->by) {
                        s.stepped = s.strayed = 0;
                        note(News::What::Follows, s);
                    }
                    lead(m, *foe, at, here, origin.here(to->measured.at), to->measured, s, now);
                    continue;
                }
            } else if (!s.tells && now - resumed < kListens) continue;
            if (std::exchange(s.by, Pilot{})) note(News::What::Tells, s);
            s.tells = true;
            s.off = 0;
            ++count.tells;
            float d = 1e9f;
            for (const auto& p : squad) d = std::min(d, std::hypot(foe->position.x - p.x, foe->position.z - p.z));
            mine.push_back({d, {s.key, {at.x, at.y, at.z}}});
        }
        if (f.hits) f.hits->guard(std::move(guarded));
        if (!mine.empty()) {                                   // the nearest ones first: one datagram holds 30
            std::sort(mine.begin(), mine.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            std::vector<SharedPlaces::Foe> all;
            for (const auto& e : mine) all.push_back(e.second);
            if (auto p = places.packet(all, mission, frame, now)) { wire.clear(); wire.push_back(std::move(*p)); }
        }
    }
    // For every other pilot. Often: each says itself when it is time. `load`: of the world this PC is in now, 0 while it
    // loads one. Nothing is told of another one: the friends would take the sums of the try before for this one.
    [[nodiscard]] std::vector<std::vector<uint8_t>> packets(uint32_t load, uint64_t now) {
        const std::scoped_lock hold(lock);
        world = load;
        if (!load || load != frame) { wire.clear(); return {}; }
        auto out = std::exchange(wire, {});
        if (auto p = damage.packet(now)) out.push_back(std::move(*p));
        if (auto p = damage.leavers(now)) out.push_back(std::move(*p));
        if (auto p = shield.packet(now)) out.push_back(std::move(*p));
        for (auto& p : strain.packets(now)) out.push_back(std::move(p));
        return out;
    }
    // A packet of the squad from `id`, proven by the connection. The leader's places go before those of a friend. Between two worlds nothing
    // is heard: a friend that has loaded the mission again already would be taken for one who is still in the try before.
    bool hear(Pilot id, bool fromLeader, std::span<const uint8_t> bytes, uint64_t now) {
        const std::scoped_lock hold(lock);
        if (bytes.empty() || !frame || world != frame) return false;
        if (const auto at = coopscript::whereOf(bytes)) {      // for the scripts, and it is told all the time
            damage.meet(id, {at->mission, at->load}, now);
            shield.meet(id, {at->mission, at->load}, now);
            if (at->mission == mission) (void)told[id].meet(at->load, now);
            return false;
        }
        if (bytes[0] == shared::kDamage) return damage.hear(id, bytes, now);
        if (bytes[0] == shared::kLeft) return damage.hearLeavers(id, bytes, now, myself);
        if (bytes[0] == shared::kShield) return shield.hear(id, bytes, now);
        if (bytes[0] == SharedStrain::kPacket) return strain.hear(id, bytes, now);
        if (bytes[0] != shared::kPlaces || (leader && fromLeader) || !told[id].hear(bytes, mission, now)) return false;
        if (fromLeader) leads = id;
        return true;
    }
    // Two enemies of this PC have changed their parts (Bosses::takeOver): the one goes on as the other. What is counted goes
    // with the part, not with the body, so nobody else has to hear of it, and no PC has to do it at the same moment.
    void change(const mem::Memory& m, uint64_t a, uint64_t b) {
        const std::scoped_lock hold(lock);
        const auto one = known.find(a), two = known.find(b);
        if (one == known.end() || two == known.end()) return;
        std::swap(one->second.key, two->second.key);
        std::swap(one->second.dead, two->second.dead);
        std::swap(one->second.tried, two->second.tried);
        for (auto* s : {&one->second, &two->second}) {
            const auto f = read(m, s->chr);
            if (!f) continue;
            s->ap = f->ap;
            s->most = f->apMax;
            // The one that has fallen: its last point is told, so that nobody else waits for it.
            if (f->ap > 0) damage.set(s->key, f->ap); else (void)damage.step(s->key, 0, SharedDamage::By::Own, last);
            if (const auto h = shieldOf(m, s->chr)) shield.set(s->key, h->broken ? 0 : shieldUnits(h->now));
        }
    }
    void forget(Pilot id) { const std::scoped_lock hold(lock); damage.forget(id); shield.forget(id); strain.forget(id); told.erase(id); if (leads == id) leads = 0; }
    [[nodiscard]] Count counts() const { const std::scoped_lock hold(lock); return count; }
private:
    struct Seen { uintptr_t chr{}; Key key; int32_t ap{}; bool dead{}; uint64_t tried{}; bool first{}; StrainWork strain{}; int32_t most{}; std::optional<Effect> effect{}; unsigned unseen{}; uint64_t stepped{}; coopplace::Steady steady{}; uint64_t up{}; bool fell{};  // first: the mission's own, no copy; most: its whole AP; effect: the last one that is counted
        bool out{}, tells{};                                   // it is out here; the others hear of its place from here
        Pilot by{};                                            // whose it follows, since when (follows)
        uint64_t follows{};
        float d{}, off{}, worst{};                               // m, for the log: from the own pilot; from where it should be, now and at most
        unsigned moved{}, put{};
        uint64_t strayed{};                                    // sustained separation, not a single delayed report
        mem::Vec3 lastLocal{};                                 // on the map, independent of this PC's floating origin
        uint64_t frames{};                                     // since when it is asked for in every frame
        uint64_t downed{}, died{}, stood{};                     // since when its AP is 0; it is dead; it stands there with AP 0
        unsigned ended{};
        bool stays{};
    };
    mutable std::mutex lock;
    SharedDamage damage, shield{shared::kShield};
    SharedStrain strain;
    SharedPlaces places;                                       // what goes out
    std::map<Pilot, SharedPlaces> told;                        // what has come in, of everybody
    std::vector<News> said;
    std::map<uint64_t, Seen> known;                            // by handle, until they are off the map: enemies() lists only the living
    std::vector<std::vector<uint8_t>> wire;
    Count count;
    int32_t mission{};
    uint32_t frame{}, world{};                                 // the world that is counted; the one this PC is in, 0: none
    uint64_t last{}, resumed{};                                // the last update; the first one after a load or a pause
    unsigned late{};
    Pilot leads{}, myself{};
    bool leader{};

    void note(News::What what, const Seen& s, char hand = '-', const Foe* is = nullptr) {  // is: it has not been seen here yet
        if (said.size() < 256) said.push_back({what, s.key, is ? is->ap : s.ap, is ? is->apMax : s.most, hand, s.by, s.off});  // nobody takes them: a map without a squad
    }
    // It is too far away here to be updated in every frame, and would not fall. The game does that from the next frame on.
    [[nodiscard]] static bool waitsForFrames(const mem::Memory& m, Seen& s, const Foe& foe, uint64_t now) noexcept {
        if (!thinned(m, foe.chr)) { s.frames = 0; return false; }
        everyFrame(m, foe.chr);
        if (!s.frames) s.frames = now;
        return now - s.frames < kFull;
    }
    // AP 0 is not the end: it has to fall, and be dead for the game.
    void falls(const mem::Memory& m, Seen& s, const Foe& foe, uint64_t now) {
        if (!foe.active || !s.downed) { s.stood = now; return; }
        const bool dead = fallen(m, foe.chr);
        if (dead && !s.died) s.died = now;
        if (!dead || now - s.died < kSinks) everyFrame(m, foe.chr);
        if (!s.stays && now - s.downed >= kStays) { s.stays = true; note(News::What::Stays, s, dead ? 'd' : 's'); }
        if (dead || foe.kind.chara >= 0 || isBoss(foe.kind) || isBossPart(foe.kind) || std::find(kOwnWay.begin(), kOwnWay.end(), foe.kind.model) != kOwnWay.end()) {
            s.stood = now;
            return;
        }
        if (now - s.stood < kStands || s.ended >= kTries) return;
        s.stood = now;
        ++s.ended;
        if (endNow(m, foe.chr)) note(News::What::Ended, s); else ++count.refused;
    }
    struct Told { Pilot by{}; std::array<float, 3> at{}; SharedPlaces::Sample measured{}; };
    // Whom an enemy follows here: the leader, else a friend who tells of it. Nothing: nobody does, or it is told of from here
    // and nobody who does so, too, goes first.
    [[nodiscard]] std::optional<Told> teller(const Key& k, Pilot self, bool tells, uint64_t now) const {
        SharedPlaces::Sample measured{};
        if (const auto p = leader ? told.end() : told.find(leads); p != told.end()) if (const auto at = p->second.where(k, now, &measured)) return Told{leads, *at, measured};
        for (const auto& [id, p] : told) {
            if ((!leader && id == leads) || (tells && (leader || id > self))) continue;
            if (const auto at = p.where(k, now, &measured)) return Told{id, *at, measured};
        }
        return {};
    }
    // An AC that has got AP. The game notes what an effect has given it, a kit is one. Where that cannot be read: its whole
    // AP is still the same and it has got much of it, but not all.
    void repair(const mem::Memory& m, const Frame& f, Seen& s, Foe& foe, const SharedDamage::Hits& hits, uint64_t now) {
        auto put = foe.ap - s.ap + hits.own + hits.friends;
        // It has really got more: a hit whose AP is seen one update later is no repair.
        bool own = foe.kind.chara >= 0 && s.most == foe.apMax && foe.ap > s.ap && put >= kLeastRepair && foe.ap < foe.apMax;
        if (const auto effect = foe.kind.chara >= 0 ? effectOn(m, foe.chr) : std::nullopt; effect && s.effect) {
            // The same note twice: a kit at the same AP as the one before, as at AP 1, where the script holds it.
            const bool fresh = *effect != *s.effect || (own && effect->gone <= -kLeastRepair && effect->before == s.ap && put <= -effect->gone);
            if (!fresh) own = false;                           // it was a script, or somebody else
            else if (effect->gone <= -kLeastRepair) {
                own = put >= -effect->gone / 2;                // else it is seen in its AP with the next update
                if (own) put = -effect->gone;
            }
            if (own || !fresh || effect->gone > -kLeastRepair || ++s.unseen > 5) { s.effect = effect; s.unseen = 0; }
        } else s.effect = effect;
        s.most = foe.apMax;
        count.repaired += own;
        const auto worth = own ? int32_t(std::lround(float(put) * std::clamp(f.factor ? f.factor(foe) : 1.f, 1.f, 10.f))) : 0;
        const auto want = damage.repair(s.key, foe.ap, own ? put : 0, worth, foe.apMax, now);
        if (want == foe.ap) return;
        if (const auto is = changeAp(m, foe, want)) foe.ap = *is; else { ++count.refused; damage.refused(s.key, foe.ap, want); }
    }
    // It has fallen for all, is held at AP 1 until the other one of the pair falls, and has used a kit there. That is lost. Whole
    // again is something else: another form.
    [[nodiscard]] static bool mendedWhileHeld(const mem::Memory& m, const Seen& s, const Foe& foe) noexcept {
        if (foe.kind.chara < 0 || foe.apMax != s.most || foe.ap >= foe.apMax) return false;
        const auto effect = effectOn(m, foe.chr);
        return effect && effect->gone <= -kLeastRepair && effect->before <= kHeld;
    }
    void find(const mem::Memory& m, const Frame& f) {
        for (const auto& e : enemies(m)) if (!known.contains(e.handle)) known[e.handle] = {e.chr, {e.handle, e.kind.npc, 0}, e.ap, false, 0, true, {}, e.apMax};
        if (f.copies.empty()) return;
        std::map<uint64_t, uint32_t> number;
        std::map<uint64_t, Key> keys;
        for (const auto& c : f.copies) { const auto n = ++number[c.original]; keys[c.handle] = {c.original, 0, c.number ? c.number : n}; }
        for (const auto chr : charactersOf(m, creatorSet(m))) {
            const auto e = read(m, chr);
            const auto k = e ? keys.find(e->handle) : keys.end();
            if (k == keys.end() || e->ap <= 0 || known.contains(e->handle)) continue;
            k->second.npc = e->kind.npc;
            known[e->handle] = {e->chr, k->second, e->ap, false, 0, false, {}, e->apMax};
        }
    }
    [[nodiscard]] static std::vector<mem::Vec3> pilots(const mem::Memory& m, const Frame& f) {
        std::vector<mem::Vec3> out;
        if (const auto p = mem::physicsPose(m, mem::localPlayer(m))) out.push_back(p->position);
        if (!f.friends.empty()) for (const auto chr : charactersOf(m, creatorSet(m))) {
            const auto h = mem::getOr(m, chr + off::Chr_Handle, mem::kNoHandle);
            if (std::find(f.friends.begin(), f.friends.end(), h) != f.friends.end()) if (const auto p = mem::physicsPose(m, chr)) out.push_back(p->position);
        }
        return out;
    }
    void lead(const mem::Memory& m, const Foe& f, const mem::Vec3& local, const std::array<float, 3>& at,
              const std::array<float, 3>& measured, const SharedPlaces::Sample& sample, Seen& s, uint64_t now) {
        const mem::Vec3 d{at[0] - f.position.x, at[1] - f.position.y, at[2] - f.position.z};
        const auto flat = std::hypot(d.x, d.z), all = std::hypot(flat, d.y);
        const mem::Vec3 raw{measured[0] - f.position.x, measured[1] - f.position.y, measured[2] - f.position.z};
        const float confirmed = std::hypot(raw.x, raw.y, raw.z);
        const bool flies = f.kind.chara >= 0 || isBoss(f.kind) || isBossPart(f.kind);
        const float limit = flies ? kLeap : kFar;
        const bool apart = all > limit && confirmed > limit;
        const bool first = !s.stepped || now - s.stepped > SharedPlaces::kOld;
        const bool placed = !first && apart && std::hypot(local.x - s.lastLocal.x, local.y - s.lastLocal.y, local.z - s.lastLocal.z)
                                               > limit + float(now - s.stepped);
        s.lastLocal = local;
        const auto dt = first ? 0.f : float(std::min<uint64_t>(now - s.stepped, 100));
        s.stepped = now;
        if (!apart || first) s.strayed = 0;
        else if (!s.strayed) s.strayed = now;
        // If it really cannot get there (a wall or another floor), recover.
        // Never use a predicted position for the actual relocation.
        const bool jump = apart && (first || placed || sample.reset || (s.strayed && now - s.strayed >= 1000));
        mem::Vec3 by = raw;
        if (!jump) {
            if (!dt || (flies ? all <= kNear : flat < kNear && std::fabs(d.y) < kStep)) return;
            if (flies) {
                const float fast = std::clamp((all - 25.f) / 35.f, 0.f, 1.f) *
                                   std::clamp((sample.speed - .10f) / .08f, 0.f, 1.f);
                const float rate = (1.f - fast) / kSlow + fast / 55.f;
                // The correction of an ordinary AC must not accelerate to
                // a boss's speed when a burst of missing reports ends.
                const float reach = std::clamp(2.f * sample.speed * dt, 4.f, 20.f);
                const float k = std::min(reach / all, (1 - std::exp(-dt * rate)) * (1 - kNear / all));
                by = {d.x * k, d.y * k, d.z * k};
            } else {
                const float k = coopplace::groundCorrection(all, dt);
                by = {d.x * k, std::fabs(d.y) >= kStep ? d.y * k : 0.f, d.z * k};
            }
        }
        if (changePlace(m, f, by, jump)) ++(jump ? count.put : count.moved), ++(jump ? s.put : s.moved);
        else ++count.refused;
    }
};
// For a check on one PC (AC6VR_COOP_ECHO_FELL=301,302, addon.cpp): a friend far ahead has brought these enemies of the map down
// already, and its PC tells it. Without a list of numbers nothing is read and nothing is told.
class EchoFell {
public:
    static constexpr uint64_t kTells = 500;                    // ms
    static constexpr uint32_t kTaken = 1'000'000;              // AP: more than any of them has
    explicit EchoFell(const wchar_t* option) {
        uint32_t n = 0, digits = 0;
        for (; option; ++option) {
            if (*option >= L'0' && *option <= L'9' && digits < 7) { n = n * 10 + uint32_t(*option - L'0'); ++digits; continue; }
            if (!digits || (*option && *option != L',')) { numbers.clear(); return; }
            numbers.push_back(n);
            if (!*option) return;
            n = digits = 0;
        }
    }
    [[nodiscard]] bool any() const noexcept { return !numbers.empty(); }
    // What that PC tells, now and then. `all`: the enemies that there are here.
    template<class Enemies> [[nodiscard]] std::optional<std::vector<uint8_t>> packet(const shared::Head& h, uint64_t now, const Enemies& all) {
        if (!any() || !h.load || now < next) return {};
        next = now + kTells;
        std::vector<Key> keys;
        for (const Foe& e : all()) if (keys.size() < shared::kMostDamage && std::find(numbers.begin(), numbers.end(), uint32_t(e.handle) & 0xFFFFF) != numbers.end()) keys.push_back({e.handle, e.kind.npc, 0});
        if (keys.empty()) return {};
        shared::Writer w;
        shared::begin(w, shared::kDamage, keys.size(), h);
        for (const auto& k : keys) { shared::put(w, k); w.put(kTaken); w.put(uint32_t(0)); w.put(uint8_t(0)); w.put(uint32_t(0)); }
        return std::move(w.bytes);
    }
private:
    std::vector<uint32_t> numbers;
    uint64_t next{};
};
}  // namespace ac6::coopfoes
