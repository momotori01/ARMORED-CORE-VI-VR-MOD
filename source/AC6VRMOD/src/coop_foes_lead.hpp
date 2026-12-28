#pragma once
// An enemy of the mission is flown by the leader's PC alone: an AC, a boss, one of those near the squad. On the others the
// same one does what it did there a moment ago: it asks for the same movement, boosts and attacks, aims at the same pilot
// and stands in the same place. docs/coop_game_link.md, chapter 5.
//
//   LeadLink   the leader's PC only reads its own game. The others put a Puppet (coop_partner_native.hpp) on the enemy, as
//              on the AC of a friend: of its controller only the last step, in which the AI asks for something, is ours. The
//              AI goes on looking around and knowing whether it fights (fit-foes-3, 2026-12-23), and the scripts of the
//              missions wait for that. AP, strain and hits stay with FoeLink. What goes over the network: coop_foes_wish.hpp.
//
// Nobody is told: it stands still, after kDeaf it gets its own AI back and FoeLink puts it near the leader's again, and it is
// flown again when the leader is heard. The leader says so when it flies one no longer: that one gets its own AI at once. One
// that does not take this gets it back for the rest of the mission. Whether the script lets its AI run is as on the leader's PC.
// Who does not lead does what the leader tells: a leader whose PC does not want this (`lead=0` in its AC6VR.coop.ini) tells nothing.
//
// update() on the game's thread, inside the update of the own AC. hear() and packets() may be called on another. Declare it
// static: the game may call through a Puppet for as long as the program runs.
#include "coop_foes_boss.hpp"
#include "coop_foes_link.hpp"
#include "coop_foes_mind.hpp"
#include "coop_foes_wish.hpp"
#include "coop_origin.hpp"
#include "coop_put_place.hpp"
#include <chrono>
#include <deque>

namespace ac6::coopfoes {
// Always: as long as there is one. Near: the ones closest to any pilot.
enum class Rank : uint8_t { No, Near, Always };
// Who is flown that way: mission (0: all) and NPC number. Only those that have been seen to work in the game:
// this AC began 145 of 152 attacks of the leader's, 2 m from it (fit-lead2-2055-ac, 2026-12-27).
struct Led { int32_t mission{}, npc{}; Rank rank{Rank::Always}; };
inline constexpr std::array<Led, 2> kLed{{{0, 10201000}, {0, 41000100}}};
// `all`, to check: 1 every AC, 2 every boss, too, 3 every enemy. The Ice Worm goes its own way (FoeLink::kOwnWay).
[[nodiscard]] inline Rank rankOf(int32_t mission, const Kind& k, unsigned all) noexcept {
    for (const auto& l : kLed) if ((!l.mission || l.mission == mission) && l.npc == k.npc) return l.rank;
    if (!all || k.model == 6250) return Rank::No;
    return k.chara >= 0 || (all >= 2 && isBoss(k)) ? Rank::Always : all >= 3 ? Rank::Near : Rank::No;
}
// A boss whose shield is up for as long as it has an effect. It loses that when the shield breaks and it staggers, and one motion,
// which its AI asks for some 25 s later, raises it again; so does the motion that its last part of the fight begins with (seen in
// fit-lead2-2055-boss, 2026-12-27). That part itself leaves no mark on the body: it is only what the AI asks for from then on.
// NPC number, effect; the request for that motion, and its number.
struct ShieldMark { int32_t npc{}, effect{}; uint8_t trigger{}, number{}; };
inline constexpr std::array<ShieldMark, 1> kShieldMarks{{{41000100, 41009000, 24, 0}}};
[[nodiscard]] constexpr const ShieldMark* shieldMarkOf(const Kind& k) noexcept { for (const auto& s : kShieldMarks) if (s.npc == k.npc) return &s; return nullptr; }
// Whether it has that effect now. Nothing: its list cannot be read.
[[nodiscard]] inline std::optional<bool> carries(const mem::Memory& m, uintptr_t chr, int32_t effect) noexcept {
    const auto list = mem::ptr(m, chr + off::Chr_Effects);
    uint64_t at{};
    if (!list || !mem::get(m, list + off::Effects_First, at)) return {};
    for (unsigned n = 0; at && n < 256; ++n) {
        int32_t id{};
        if (!mem::plausible(at) || !mem::get(m, uintptr_t(at), id)) return {};
        if (id == effect) return true;
        if (!mem::get(m, uintptr_t(at) + off::Effect_Next, at)) return {};
    }
    return false;
}
namespace off {
constexpr uint32_t Ctrl_Other = 0x6B8;                         // ChrCtrl: a controller that goes before its own, in a vehicle
constexpr uint32_t Ctl_Orders = 0x115, Ctl_Order = 0x118;      // the number of a scripted motion is asked for: byte, int
constexpr uint32_t Ctl_States[2] = {0xD0, 0xE0};               // float4: Wish::states
constexpr uint32_t Ctl_Faces[2] = {0x60, 0x70};                // float4, w 1: the point that some motions of an enemy turn to. Not for an AC
constexpr uint32_t Ctl_Told = 0x1D8;                           // int64, -1 at the end of every update
constexpr uint32_t Chr_InFull = 0x3E0;                          // int32: so many more updates it gets every frame, however far away it is
constexpr uint32_t Req_Numbers = 0x33410;                      // 34 bytes: Wish::numbers
}
// What its controller has asked for in its last update.
[[nodiscard]] inline std::optional<Wish> wishOf(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto c = cooppartner::controls(m, chr);
    const auto i = cooppartner::intent(m, chr);
    uint8_t orders{};
    if (!i || !c.controller) return {};
    auto w = Wish::of(*i);
    for (size_t n = 0; n < 2; ++n) if (!mem::get(m, c.controller + off::Ctl_States[n], w.states[n])) return {};
    if (!w.sane()) w.states = {w.move, w.move};
    if (!mem::get(m, c.request + off::Req_Numbers, w.numbers) || !mem::get(m, c.controller + off::Ctl_Orders, orders)) return {};
    if (orders && mem::get(m, c.controller + off::Ctl_Order, w.order)) w.bits[Wish::kOrderWord] = 1; else w.order = 0;
    for (size_t n = 0; n < Wish::kTriggers; ++n) if (!w.pulls(n)) w.numbers[n] = 0;
    return w;
}
// Those of them that cooppartner::ask() does not write. Inside an update of the controller, which has been emptied: what it
// asked for in the update before is in Req_Before by then.
inline bool askMore(const mem::Memory& m, const cooppartner::Controls& c, const Wish& w) noexcept {
    std::array<uint64_t, 5> before{};
    if (!mem::get(m, c.request + cooppartner::off::Req_Before, before)) return false;
    for (size_t i = 0; i < before.size(); ++i) before[i] &= ~(w.bits[i] & ~(i ? 0 : Wish::kHeld));
    return mem::put(m, c.request + cooppartner::off::Req_Before, before) && mem::put(m, c.request + off::Req_Numbers, w.numbers) &&
           mem::put(m, c.controller + off::Ctl_Told, int64_t{-1}) &&
           (!w.orders() || (mem::put(m, c.controller + off::Ctl_Order, w.order) && mem::put(m, c.controller + off::Ctl_Orders, uint8_t{1})));
}

// Which load of the leader's is the one that this PC plays, too: the rule of SharedMinds, but a leader who has just loaded
// it again while this PC was still in the try before is taken at its word at once.
class LeaderLoad {
public:
    void begin(bool sameMission, uint64_t now) noexcept {
        if (!sameMission) before = 0; else if (heard && !(second && now - since < SharedDamage::kTogether)) before = heard;
        started = now;
        heard = 0;
        second = false;
    }
    enum class Is : uint8_t { No, Same, New };                 // New: what was told until now is over
    // `sure`: both are known to play the same try of the squad.
    Is hear(uint64_t id, uint32_t load, uint64_t now, bool sure = false) noexcept {
        bool fresh = id != leader;
        if (fresh) { leader = id; heard = before = 0; second = false; }
        if (load == before && !sure && now - started < SharedDamage::kTogether) return Is::No;
        if (load != heard) {
            second = heard != 0;
            if (heard) { before = heard; started = now; }
            heard = load;
            since = now;
            fresh = true;
        }
        return fresh ? Is::New : Is::Same;
    }
private:
    uint64_t leader{}, started{}, since{};                     // since: when `heard` was heard first
    uint32_t heard{}, before{};
    bool second{};                                             // `heard` came after another one in this load here
};

class LeadLink {
public:
    static constexpr size_t kMost = 16, kMostNear = 10;        // at one time; of these the near ones. The others are as without this
    static constexpr float kNearIn = 250, kNearOut = 350;      // m to the nearest pilot: a near one is taken, and let go
    static constexpr size_t kLines = 128;                      // of one load
    static constexpr uint64_t kLook = 100;                     // ms: for new enemies
    static constexpr uint64_t kCalm = 33, kCalmNear = 66;      // ms between two moments with the same requests
    static constexpr uint64_t kOften = 50, kSeldom = 100, kNearly = 150;  // ms between two packets of one: up to three that are always flown, more of them, a near one
    static constexpr float kFar = 40;                          // m from where it should be, for kLong: it does not follow
    static constexpr uint64_t kLong = 5000;
    static constexpr float kLate = 12;                         // m from where it should be, for kWaits: put there at once
    static constexpr uint64_t kWaits = 1000, kAgain = 20000;   // ms; kTimes such puts within kAgain: it does not follow either
    static constexpr unsigned kTimes = 4;
    static constexpr uint64_t kBare = 1500, kRaise = 5000, kPress = 50;  // ms without the shield that the leader's has: it is told to raise it; again; how long
    static constexpr uint64_t kDeaf = 1500;                    // ms without a word of one: its own AI again until there is one
    static constexpr uint64_t kMute = 1000;                    // ms in which the leader could not read one: it is told no longer
    static constexpr uint64_t kGone = 2000, kGoneAgain = 200;  // ms for which that is said, and how often
    static constexpr double kRate = 20, kBurst = 2500;         // bytes per ms to one pilot, of all together; and at once
    static constexpr double kRound = 150;                      // ms in which each one is told of, however much there is: one that is lost is still no silence (WishPlayback::kSilence)
    using Clock = uint64_t (*)();
    struct Pilot { uint64_t id{}; uintptr_t chr{}; };          // the number on Steam, the AC on this PC; the own one, too
    struct Frame {
        int32_t mission{};
        uint32_t load{};                                       // as FoeLink::Frame, and 0 also in a film or a menu
        bool leader{};
        std::span<const Reinforcements::Replica> copies{};
        std::span<const Pilot> pilots{};
        std::function<Rank(const Foe&)> leads;                 // which ones. Asked on both sides
        bool ownScript{};                                      // whether its AI runs is up to the script here alone (LeadEcho)
        int32_t round{};                                       // which try of the squad this load is (CatchUp::round), 0: not known
    };
    // flown: told or followed; odd: given back; the furthest one. blind: led, and nothing can be read of what its AI asks for. shields: up (kShieldMarks). ms, most: what update() takes, of the last two seconds or so.
    struct Count { unsigned foes{}, flown{}, odd{}, blind{}, shields{}; float apart{}, ms{}, most{}; };

    // `reset`: found in the first update() without one. Before that the code of the game may not be there yet.
    explicit LeadLink(Clock clock, cooppartner::Puppet::Reset reset = nullptr) : clock(clock), reset(reset) {}
    LeadLink(const LeadLink&) = delete;
    LeadLink& operator=(const LeadLink&) = delete;

    void update(const mem::Memory& m, const Frame& f, uint64_t now) {
        const std::scoped_lock all(whole);
        const Watch watch{*this, std::chrono::steady_clock::now()};
        if (!f.load) {                                         // a scene, a menu, or something loads: they stand
            const std::scoped_lock hold(lock);
            playing = false;
            return;
        }
        if (f.load != load || f.mission != mission) {
            for (auto& a : mates) a.puppet.forget();           // they went with their map
            const std::scoped_lock hold(lock);
            leaders.begin(f.mission == mission, now);
            mission = f.mission;
            load = f.load;
            began = now;
            for (auto& a : mates) a.clear();
            records.clear();
            lines.clear();                                     // of the try before: they fly on their own until the first word
            gone.clear();
            odd.clear();
            looked = 0;
        } else if (f.leader != leader) for (auto& a : mates) if (a.chr) let(m, a);
        {
            const std::scoped_lock hold(lock);
            memory = &m;
            leader = f.leader;
            playing = true;
            round = f.round;
            ownScript = f.ownScript;
            pilots.clear();
            for (const auto& p : f.pilots) if (const auto h = cooppartner::handleOf(m, p.chr)) pilots.push_back({p.id, p.chr, h});
        }
        if (!looked || now - looked >= kLook) { looked = now; find(m, f, now); }
        for (auto& a : mates) if (a.chr) {
            if (f.leader) note(m, a, now); else follow(m, a, now);
        }
    }
    // For every other pilot, the leader's PC only.
    [[nodiscard]] std::vector<std::vector<uint8_t>> packets(uint64_t now) {
        const std::scoped_lock hold(lock);
        std::vector<std::vector<uint8_t>> out;
        if (!leader || !load) return out;
        const auto many = std::count_if(mates.begin(), mates.end(), [](const Mate& a) { return a.told && a.rank == Rank::Always; });
        budget = std::min(kBurst, budget + kRate * double(now - std::min(now, counted)));
        counted = now;
        std::vector<std::vector<uint8_t>> all;
        const auto put = [&](std::vector<uint8_t> l) { budget -= double(l.size()); all.push_back(std::move(l)); };
        for (auto g = gone.begin(); g != gone.end();) {
            if (now - std::min(now, g->second.since) >= kGone || std::any_of(mates.begin(), mates.end(), [&](const Mate& a) { return a.told && a.key == g->first; })) { g = gone.erase(g); continue; }
            if (!g->second.sent || now - g->second.sent >= kGoneAgain) { g->second.sent = now; put(wishwire::bytesOf({g->first, true})); }
            ++g;
        }
        // The ones that have waited longest first, for what it takes. With too much to tell, the long ones are told shorter.
        const size_t most = share();
        struct Due { double late{}; uint64_t every{}; Mate* mate{}; };
        std::vector<Due> due;
        for (auto& a : mates) {
            const auto every = a.rank == Rank::Near ? kNearly : many > 3 ? kSeldom : kOften;
            const double late = a.sent ? double(now - std::min(now, a.sent)) / double(every) : 1e9;
            if (a.told && late >= 1) due.push_back({late, every, &a});
        }
        std::stable_sort(due.begin(), due.end(), [](const Due& a, const Due& b) { return a.late > b.late; });
        for (const auto& d : due) {
            if (budget <= 0) break;
            // Lost twice in a row is made up for, too, as long as there is room for all.
            if (auto l = records[d.mate->key].line(d.mate->key, d.mate->stand, uint32_t(std::max<uint64_t>(WishRecorder::kRepeat, 2 * d.every + 50)), most, d.mate->stood); !l.empty()) { d.mate->sent = now; put(std::move(l)); }
        }
        return wishwire::pack({mission, load}, all, round);
    }
    bool hear(uint64_t id, bool fromLeader, std::span<const uint8_t> bytes, uint64_t now) {
        if (!fromLeader || bytes.empty() || bytes[0] != wishwire::kPacket) return false;
        const auto p = wishwire::decode(bytes);
        const std::scoped_lock hold(lock);
        if (!p || leader || !load || p->head.mission != mission) return false;
        // Another try than the one that is played here, before or after it: another world, with other places in it.
        const bool known = round && p->round;
        if (known && p->round != round) return false;
        const auto is = leaders.hear(id, p->head.load, now, known);
        if (is == LeaderLoad::Is::No) return false;
        if (is == LeaderLoad::Is::New) lines.clear();
        bool good = true;
        for (const auto& l : p->lines) {
            if (l.over) { lines.erase(l.key); continue; }
            auto e = lines.find(l.key);
            if (e == lines.end()) {
                if (lines.size() >= kLines) {                  // the word that one is over can be lost: the one that was silent longest
                    const auto old = std::min_element(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.second.since() < b.second.since(); });
                    if (now - std::min(now, old->second.since()) <= kGone) { good = false; continue; }
                    lines.erase(old);
                }
                e = lines.try_emplace(l.key).first;
            }
            good &= e->second.receive(l, now);
        }
        return good;
    }
    // FoeLink leaves the place of these alone.
    [[nodiscard]] bool flies(uintptr_t chr) const {
        const std::scoped_lock hold(lock);
        return chr && std::any_of(mates.begin(), mates.end(), [&](const Mate& a) { return a.chr == chr && a.flown; });
    }
    [[nodiscard]] Count counts() const {
        const std::scoped_lock hold(lock);
        Count c{0, 0, unsigned(odd.size()), 0, 0, work.told[0], work.told[1]};
        for (const auto& a : mates) {
            c.foes += a.chr != 0;
            c.blind += leader && a.chr && !a.told;
            c.shields += a.shielded;
            c.flown += leader ? a.told : a.flown;
            if (a.flown) c.apart = std::max(c.apart, a.apart);
        }
        return c;
    }
private:
    struct Mate {
        Key key;
        uintptr_t chr{};
        uint64_t handle{};
        Rank rank{};
        bool ac{}, flies{};                                    // ac: no other enemy; flies: an AC or a boss
        const ShieldMark* mark{};                              // for one that has such a shield
        bool shielded{};                                       // it is up, on either side
        // On the leader's PC.
        Stand stand;
        std::optional<Wish> last;
        uint32_t stood{};                                      // when `stand` was, as the moments count
        uint64_t noted{}, sent{};
        bool told{};
        // On the others.
        cooppartner::Puppet puppet;
        cooppartner::Controls controls;
        bool flown{};                                          // the puppet is on it
        unsigned tries{};
        uint64_t steered{}, strayed{};                         // strayed: since when it is too far away
        uint64_t bare{}, raised{};                             // since when it is without the shield that the leader's has; told to raise it
        std::optional<std::array<float, 3>> track;             // a boss: where the leader's was in the last update, on the map
        mem::Vec3 rest{};                                      // and how far from there it still is here
        std::optional<float> facing;                           // a boss: the leader's heading in the last update
        float turned{};                                        // and how far from that it still is here
        uint64_t late{}, putFirst{};                           // since when it is kLate away; the first of the times it was put
        unsigned puts{};
        float apart{};
        bool wrote{true}, script{true};                        // whether its AI runs: what stands there, what the script here wants
        cooppartner::Found found;                              // what it has locked, on either side
        void clear() {
            key = {}; chr = handle = 0; rank = Rank::No; ac = flies = shielded = false; mark = nullptr; bare = raised = 0; track.reset(); rest = {}; facing.reset(); turned = 0;
            stand = {}; last.reset(); stood = 0; noted = sent = 0; told = flown = false;
            controls = {}; tries = 0; steered = strayed = late = putFirst = 0; puts = 0; apart = 0; wrote = script = true; found = {};
        }
    };
    struct Known { uint64_t id{}; uintptr_t chr{}; uint64_t handle{}; };
    struct Work { double all{}, most{}; unsigned times{}; std::array<float, 2> told{}; };
    struct Watch {
        LeadLink& of;
        std::chrono::steady_clock::time_point from;
        ~Watch() {
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
            const std::scoped_lock hold(of.lock);
            auto& w = of.work;
            w.all += ms; w.most = std::max(w.most, ms);
            if (++w.times >= 120) w = {0, 0, 0, {float(w.all / w.times), float(w.most)}};
        }
    };
    const Clock clock;
    cooppartner::Puppet::Reset reset;                          // by the thread of update() only
    std::mutex whole;                                          // update() alone. Never inside a Puppet
    mutable std::mutex lock;                                   // everything that act(), hear() and packets() use, too
    const mem::Memory* memory{};
    std::array<Mate, kMost> mates;
    std::map<Key, WishRecorder> records;                       // these two for as long as the load: their numbers only go up
    std::map<Key, WishPlayback> lines;
    struct Gone { uint64_t since{}, sent{}; };
    std::map<Key, Gone> gone;                                  // the leader has told them, and tells them no longer
    std::vector<Key> odd;                                      // back to their own AI until the next load
    std::vector<Known> pilots;
    LeaderLoad leaders;
    int32_t mission{}, round{};
    uint32_t load{};
    uint64_t looked{}, began{}, counted{};                     // began: this load, from when its moments count
    double budget{kBurst};                                     // bytes that may go now
    bool leader{}, playing{};
    bool ownScript{};                                          // by the thread of update() only
    Work work;                                                 // with `lock`

    // The bytes one line may have, so that all of them fit into one round: the short ones whole, the others alike.
    [[nodiscard]] size_t share() const {
        std::vector<size_t> want;
        for (const auto& a : mates) if (a.told) { const auto r = records.find(a.key); want.push_back(r == records.end() ? 0 : r->second.wants()); }
        std::sort(want.begin(), want.end());
        double left = kRate * kRound;
        for (size_t i = 0; i < want.size(); ++i) {
            const double each = left / double(want.size() - i);
            if (double(want[i]) > each) return std::min(size_t(each), WishRecorder::kMostLine);
            left -= double(want[i]);
        }
        return WishRecorder::kMostLine;
    }

    struct Candidate { Foe foe; Key key; Rank rank{}; float away{}; };
    // Whether the leader tells of it, and has done so just now. With `lock`.
    [[nodiscard]] bool isTold(const Key& k, uint64_t now) const {
        const auto l = lines.find(k);
        return l != lines.end() && l->second.latest() && (ownScript || now - std::min(now, l->second.since()) <= kDeaf);
    }
    void find(const mem::Memory& m, const Frame& f, uint64_t now) {
        std::vector<mem::Vec3> squad;
        for (const auto& p : f.pilots) if (const auto at = cooppartner::placeOf(m, p.chr)) squad.push_back({(*at)[0], (*at)[1], (*at)[2]});
        std::vector<Candidate> is;
        const auto add = [&](const Foe& e, const Key& k) {
            const auto rank = e.active && hostile(e.team) && f.leads ? f.leads(e) : Rank::No;
            if (rank == Rank::No) return;
            float away = squad.empty() ? 0 : 1e9f;
            for (const auto& p : squad) away = std::min(away, std::hypot(e.position.x - p.x, e.position.y - p.y, e.position.z - p.z));
            is.push_back({e, k, rank, away});
        };
        for (const auto& e : enemies(m)) add(e, {e.handle, e.kind.npc, 0});
        if (!f.copies.empty()) {                               // the same keys as FoeLink's
            std::map<uint64_t, uint32_t> number;
            std::map<uint64_t, Key> keys;
            for (const auto& c : f.copies) { const auto n = ++number[c.original]; keys[c.handle] = {c.original, 0, c.number ? c.number : n}; }
            for (const auto chr : charactersOf(m, creatorSet(m))) {
                const auto e = read(m, chr);
                const auto k = e ? keys.find(e->handle) : keys.end();
                if (k == keys.end() || e->ap <= 0) continue;
                k->second.npc = e->kind.npc;
                add(*e, k->second);
            }
        }
        // First the ones that are always flown, then the nearest.
        std::stable_sort(is.begin(), is.end(), [](const Candidate& a, const Candidate& b) { return a.rank != b.rank ? a.rank > b.rank : a.away < b.away; });
        // Down, off the map, or taken back by the script, which may let it out again. Or far away from everybody by now.
        for (auto& a : mates) if (a.chr) {
            const auto c = std::find_if(is.begin(), is.end(), [&](const Candidate& x) { return x.foe.chr == a.chr && x.foe.handle == a.handle; });
            if (c == is.end() || (f.leader && c->rank == Rank::Near && c->away > kNearOut)) let(m, a);
        }
        for (auto& a : mates) if (a.chr && a.mark) shield(m, a, now);
        const auto close = [&] { return size_t(std::count_if(mates.begin(), mates.end(), [](const Mate& a) { return a.chr && a.rank == Rank::Near; })); };
        for (const auto& c : is) {
            if (std::find(odd.begin(), odd.end(), c.key) != odd.end() || std::any_of(mates.begin(), mates.end(), [&](const Mate& a) { return a.chr == c.foe.chr; })) continue;
            if (!f.leader) {                                   // the ones that the leader tells of
                const std::scoped_lock hold(lock);
                if (!isTold(c.key, now)) continue;
            } else if (c.rank == Rank::Near && (c.away > kNearIn || close() >= kMostNear)) continue;
            auto room = std::find_if(mates.begin(), mates.end(), [](const Mate& a) { return !a.chr; });
            if (room == mates.end()) {
                if (!f.leader || c.rank != Rank::Always) break;
                room = std::find_if(mates.begin(), mates.end(), [](const Mate& a) { return a.rank == Rank::Near; });
                if (room == mates.end()) break;
                let(m, *room);
            }
            const std::scoped_lock hold(lock);
            room->key = c.key; room->chr = c.foe.chr; room->handle = c.foe.handle; room->rank = c.rank;
            room->ac = mem::getOr(m, c.foe.chr, uint64_t{}) == m.base() + mem::rva::PlayerInsVtable;
            room->mark = shieldMarkOf(c.foe.kind);
            room->flies = room->ac || c.foe.kind.chara >= 0 || isBoss(c.foe.kind) || isBossPart(c.foe.kind);
        }
    }
    // Whether its shield is up, and since when it is not although the leader's is.
    void shield(const mem::Memory& m, Mate& a, uint64_t now) {
        const auto has = carries(m, a.chr, a.mark->effect);
        if (!has) return;
        const std::scoped_lock hold(lock);
        a.shielded = *has;
        const auto l = leader ? lines.end() : lines.find(a.key);
        const auto p = l == lines.end() ? std::nullopt : l->second.latest();
        if (!p || !p->shielded || *has) a.bare = 0; else if (!a.bare) a.bare = now;
    }
    [[nodiscard]] static uintptr_t runsAt(const mem::Memory& m, uintptr_t chr) noexcept {
        const auto ctrl = mem::ptr(m, chr + mem::off::Chr_ChrCtrl);
        return ctrl ? ctrl + off::Ctrl_Runs : 0;
    }
    // The leader's PC: what its AI has asked for in the last update.
    void note(const mem::Memory& m, Mate& a, uint64_t now) {
        const auto w = wishOf(m, a.chr);
        const auto at = cooppartner::placeOf(m, a.chr);
        const auto yaw = coopplace::heading(m, a.chr);
        const auto runs = runsAt(m, a.chr);
        if (!w || !at || !yaw || mem::getOr(m, a.chr + off::Chr_Handle, mem::kNoHandle) != a.handle) {
            const std::scoped_lock hold(lock);
            if (a.told && now - a.noted > kMute) drop(a, now);
            return;
        }
        const auto aim = cooppartner::aimOf(m, a.chr, [this](uint64_t handle) {
            for (const auto& p : pilots) if (p.handle == handle) return std::pair(p.id, p.chr);
            return std::pair(uint64_t{}, uintptr_t{});
        }, a.found, now);
        if (coopplace::moves(m)) return;                       // the game moves its origin: the next update again
        const auto map = coopplace::Origin(m).map({(*at)[0], (*at)[1], (*at)[2]});
        const std::scoped_lock hold(lock);
        a.stand = {{map.x, map.y, map.z}, *yaw, aim.value_or(Aim{}), !runs || (mem::getOr(m, runs, uint8_t{1}) & 1), a.shielded};
        if (!a.stand.sane()) { if (a.told) drop(a, now); return; }
        a.told = true;
        a.stood = uint32_t(now - began);
        if (a.stand.runs) inFull(m, a.chr);
        if (a.last && a.last->bits == w->bits && a.last->numbers == w->numbers && a.last->order == w->order && now - a.noted < (a.rank == Rank::Near ? kCalmNear : kCalm)) return;
        records[a.key].add(uint32_t(now - began), *w);
        a.last = *w;
        a.noted = now;
    }
    void drop(Mate& a, uint64_t now) { a.told = false; gone.insert_or_assign(a.key, Gone{now, 0}); }  // with `lock`
    // The others: from the first word of the leader to the last.
    void follow(const mem::Memory& m, Mate& a, uint64_t now) {
        bool told{};
        {
            const std::scoped_lock hold(lock);
            told = isTold(a.key, now);
        }
        if (!told) return let(m, a);
        if (!a.puppet.attached()) {
            if (mem::getOr(m, a.chr + off::Chr_Handle, mem::kNoHandle) != a.handle) {  // another one has its place in memory by now
                const std::scoped_lock hold(lock);
                return a.clear();
            }
            const auto runs = runsAt(m, a.chr);
            uint8_t bits{};
            if (!runs || !mem::get(m, runs, bits)) return;
            if (mem::ptr(m, mem::ptr(m, a.chr + mem::off::Chr_ChrCtrl) + off::Ctrl_Other)) return;  // somebody else drives it for now
            a.controls = cooppartner::controls(m, a.chr);
            if (!reset) reset = cooppartner::Puppet::gameReset(m);
            if (!a.puppet.attach(m, a.chr, reset)) { if (++a.tries >= 3) give(m, a); return; }
            a.wrote = a.script = bits & 1;
            a.puppet.follow([this, &a] { return act(a); });
            const std::scoped_lock hold(lock);
            a.flown = true;
            return;
        }
        bool stray{};
        {
            const std::scoped_lock hold(lock);
            if (a.apart <= kFar) a.strayed = 0; else if (!a.strayed) a.strayed = now;
            stray = (a.strayed && now - a.strayed >= kLong) || a.puts >= kTimes;
        }
        if (stray) return give(m, a);
        script(m, a);
    }
    // Whether the script lets it run is said once, by each PC's own script, and at another moment than at the leader's.
    void script(const mem::Memory& m, Mate& a) {
        bool want{};
        {
            const std::scoped_lock hold(lock);
            const auto l = lines.find(a.key);
            const auto p = l == lines.end() ? std::nullopt : l->second.latest();
            if (!p) return;
            want = p->runs;
            if (!want) a.apart = 0;                            // nothing is updated then
        }
        // find() is up to kLook old: something else may be there by now.
        const auto ctrl = mem::getOr(m, a.chr + off::Chr_Handle, mem::kNoHandle) == a.handle ? cooppartner::ctrlOf(m, a.chr) : 0;
        const auto at = ctrl ? ctrl + off::Ctrl_Runs : 0;
        uint8_t bits{};
        if (!at || !mem::get(m, at, bits)) return;
        if (ownScript) {
            want = bits & 1;
            const std::scoped_lock hold(lock);
            if (!want) a.apart = 0;                            // nothing is updated then
        }
        if (bool(bits & 1) != a.wrote) a.script = bits & 1;    // the one here has just spoken
        a.wrote = bool(bits & 1) == want || mem::put(m, at, uint8_t((bits & ~1) | want)) ? want : bool(bits & 1);
        if (want) inFull(m, a.chr);
    }
    // The game updates the enemies that are far from its own pilot in every 2nd, 5th or 30th frame only (0x1409860E0). The ones
    // told here may be near another pilot. This counts down by itself, once per update: nothing to give back.
    static void inFull(const mem::Memory& m, uintptr_t chr) noexcept {
        constexpr int32_t kUpdates = 3;
        if (mem::getOr(m, chr + off::Chr_InFull, kUpdates) < kUpdates) (void)mem::put(m, chr + off::Chr_InFull, kUpdates);
    }
    // It is let go: awake, if the script here or the leader's wants that. A script that wakes what is awake already is not
    // seen, and it says so only once: put to sleep now, the AC might never wake again.
    static void letScript(const mem::Memory& m, Mate& a) {
        const auto at = a.puppet.attached() ? runsAt(m, a.chr) : 0;
        uint8_t bits{};
        if (!at || !mem::get(m, at, bits) || bool(bits & 1) != a.wrote) return;  // the script has spoken since
        if (a.script && !a.wrote) (void)mem::put(m, at, uint8_t(bits | 1));
    }
    // Its own AI again, if it is still there.
    void let(const mem::Memory& m, Mate& a) {
        if (mem::getOr(m, a.chr + off::Chr_Handle, mem::kNoHandle) == a.handle) { letScript(m, a); a.puppet.release(m); }
        else a.puppet.forget();
        const std::scoped_lock hold(lock);
        if (a.told) drop(a, clock());
        a.clear();
    }
    void give(const mem::Memory& m, Mate& a) {
        const auto key = a.key;
        let(m, a);
        const std::scoped_lock hold(lock);
        odd.push_back(key);
    }
    // One update of its controller, on the thread of the game that does it. None of our locks is held around a Puppet's.
    cooppartner::Intent act(Mate& a) {
        const auto now = clock();
        WishPlayback::Shown s;
        cooppartner::Target target;
        bool plays{};
        const std::scoped_lock hold(lock);
        const auto& m = *memory;
        if (const auto l = lines.find(a.key); l != lines.end()) s = l->second.step(now);
        plays = playing && s.stand;
        if (!plays) {
            a.steered = a.late = 0;
            a.track.reset();
            a.facing.reset();
            a.apart = 0;
            cooppartner::aimAtNothing(m, a.chr);
            (void)askMore(m, a.controls, {});
            return {};
        }
        steer(m, a, *s.stand, now, s.relocated);
        const auto& aim = s.stand->aim;
        if (aim.at == cooppartner::Aim::At::Thing) target = {a.found.get(m, aim.who, now), true};
        else if (aim.at == cooppartner::Aim::At::Pilot) for (const auto& p : pilots) if (p.id == aim.who) target = {p.chr, true};
        (void)cooppartner::aimAt(m, a.chr, aim, target);
        if (std::array<float, 4> p{}; !a.ac && target.chr && mem::get(m, a.chr + cooppartner::off::Chr_AimPoint, p) && cooppartner::within({p[0], p[1], p[2]}, 1e6f)) {
            p[3] = 1;                                          // the game has a point of its own for this: near enough
            for (const auto to : off::Ctl_Faces) (void)mem::put(m, a.controls.controller + to, p);
        }
        // Its shield broke on this PC alone, or the word of the motion that raises it was lost. Nobody asks for that here again.
        if (constexpr auto word = Wish::kTriggerWord; a.mark && a.bare && now - a.bare >= kBare && !s.wish.bits[word]) {
            if (now - a.raised >= kRaise) a.raised = now;
            if (now - a.raised < kPress) { s.wish.bits[word] = 1ull << a.mark->trigger; s.wish.numbers[a.mark->trigger] = a.mark->number; }
        }
        (void)askMore(m, a.controls, s.wish);
        // The Puppet writes the move there, which is right for nearly all of them: after it.
        if (s.wish.states[0] != s.wish.move || s.wish.states[1] != s.wish.move)
            a.puppet.afterwards([&m, to = a.controls.controller, states = s.wish.states] { for (size_t n = 0; n < 2; ++n) (void)mem::put(m, to + off::Ctl_States[n], states[n]); });
        return s.wish.intent();
    }
    // An AC as Squadron::steer: a part of the way to where the leader has it, in every update, all of it when it is far off or
    // does not come nearer, and its heading. A boss as ride() has it. Other enemies retain their own ground contact.
    static void steer(const mem::Memory& m, Mate& a, const Stand& want, uint64_t now, bool relocated) {
        constexpr float kTurned = .35f;                        // radians
        const bool following = a.steered && now - a.steered <= WishPlayback::kSilence;
        const auto passed = a.steered ? float(now - a.steered) : 0.f;
        const auto dt = a.steered ? float(std::min<uint64_t>(now - a.steered, 100)) : 0.f;
        a.steered = now;
        const auto is = coopplace::now(m, a.chr);
        const auto yaw = coopplace::heading(m, a.chr);
        if (a.flies || (yaw && std::fabs(std::remainder(want.yaw - *yaw, 6.2831853f)) > kTurned)) (void)coopplace::face(m, a.chr, want.yaw);
        if (a.flies && !a.ac && yaw) turn(m, a, want.yaw, *yaw, passed);
        if (!is) return;
        const auto to = coopplace::Origin(m).here(want.at);
        if (coopplace::moves(m)) return;                       // with what was read above
        const mem::Vec3 off{to[0] - is->x, to[1] - is->y, to[2] - is->z};
        a.apart = std::hypot(off.x, off.y, off.z);
        if (!std::isfinite(a.apart)) return;
        if (a.apart <= kLate) a.late = 0; else if (!a.late) a.late = now;
        const bool rides = a.flies && !a.ac;
        if (rides) ride(a, want.at, off, passed);
        if (a.apart < .02f) return;
        const bool stuck = a.flies && a.late && now - a.late >= kWaits;
        if (stuck) {
            a.late = 0;
            if (!a.puts || now - a.putFirst > kAgain) { a.puts = 0; a.putFirst = now; }
            ++a.puts;
        }
        // A boss can overshoot by 80 m if it braked during packet loss.
        // Let ride() retire that error. Keep the reset for actual teleports,
        // first placement, a stuck AC and a different part of the map.
        const bool reset = !following || relocated || a.apart > (rides ? 220.f : 100.f);
        const bool jump = stuck || (a.apart > (a.flies ? FoeLink::kLeap : FoeLink::kFar) && reset);
        if (rides && !jump) {
            (void)coopplace::shift(m, a.chr, {off.x + a.rest.x, off.y + a.rest.y, off.z + a.rest.z}, false);
            return;
        }
        a.rest = {};
        if (a.flies || jump) {
            const float k = jump ? 1.f : coopplace::flightCorrection(a.apart, dt);
            if (!(k > 0)) return;
            (void)coopplace::shift(m, a.chr, {off.x * k, off.y * k, off.z * k}, jump);
            return;
        }
        const float flat = std::hypot(off.x, off.z);
        if (flat < FoeLink::kNear && std::fabs(off.y) < FoeLink::kStep) return;
        const float k = coopplace::groundCorrection(a.apart, dt);
        if (!(k > 0)) return;
        (void)coopplace::shift(m, a.chr, {off.x * k, std::fabs(off.y) >= FoeLink::kStep ? off.y * k : 0.f, off.z * k}, false);
    }
    // A boss flies at up to 670 m/s, climbs for seconds, and its body does neither by what it is asked for alone: a part of the way
    // in every update left it 5 to 50 m behind (fit-lead2-2055-boss). So it goes where the leader's went, exactly. Only what it is
    // off by at first, and a step in that way, as after a hole in the line, are made good little by little: a.rest.
    static void ride(Mate& a, const std::array<float, 3>& at, const mem::Vec3& off, float passed) {
        constexpr float kFades = 150, kFastest = WishPlayback::kFastest, kSlack = .5f;  // ms; m per ms; m
        if (!a.track) a.rest = {-off.x, -off.y, -off.z};
        else if (const mem::Vec3 step{at[0] - (*a.track)[0], at[1] - (*a.track)[1], at[2] - (*a.track)[2]}; std::hypot(step.x, step.y, step.z) > kFastest * passed + kSlack)
            a.rest = {a.rest.x - step.x, a.rest.y - step.y, a.rest.z - step.z};
        const float k = std::exp(-passed / kFades);
        a.rest = {a.rest.x * k, a.rest.y * k, a.rest.z * k};
        a.track = at;
    }
    // Its heading in the same way. In a big move the game lets the body turn slowly, or not at all, whatever face() asks for: it was up to 101 degrees
    // off (fit-lead3-2055-boss). What is written to its heading the game takes, and turns on from there (docs/coop_game_link.md, 5).
    // While a place is lost the heading stands still, unlike the place, and then comes all at once: a.turned.
    static void turn(const mem::Memory& m, Mate& a, float want, float is, float passed) {
        constexpr float kFades = 150, kFastest = .0075f, kSlack = .02f;  // ms; radians per ms, 430 degrees a second: 420 was the most seen; radians
        const auto near_ = [](float x) { return std::remainder(x, 6.2831853f); };
        if (!a.facing) a.turned = near_(is - want);
        else if (const float step = near_(want - *a.facing); std::fabs(step) > kFastest * passed + kSlack) a.turned = near_(a.turned - step);
        a.turned *= std::exp(-passed / kFades);
        a.facing = want;
        const float by = near_(want + a.turned - is);
        std::array<float, 4> q{};
        const auto body = mem::module(m, a.chr, mem::off::Mod_Physics);
        if (!std::isfinite(by) || std::fabs(by) < .002f || !body || !mem::get(m, body + mem::off::Phys_Orientation, q)) return;
        if (const float n = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]; !(n > .9f && n < 1.1f)) return;
        const float s = std::sin(by / 2), c = std::cos(by / 2);  // about the upright: a body that leans goes on leaning
        (void)mem::put(m, body + mem::off::Phys_Orientation, std::array<float, 4>{c * q[0] + s * q[2], c * q[1] + s * q[3], c * q[2] - s * q[0], c * q[3] - s * q[1]});
    }
};

// To check all of it on one PC: of an enemy that there are two of (AC6VR_COOP_FOES=2) the second one is flown after the
// first, a little later and beside it. Nothing goes over the network. `back`: the other way round. The mission's own one flies
// after the one that was added, as on a friend's PC; the script here goes on putting it to sleep and waking it. When the added
// one has fallen, the other is not given back (ownScript): it stands, and can be brought down while it is still flown from outside.
class LeadEcho {
public:
    static constexpr float kBeside = 15, kBesideBig = 120;     // m; of a boss: nearer, the bursts of the one break the shield of the other
    static constexpr int32_t kBig = 40000000;                  // NPC numbers from here on: no AC, no small machine
    static constexpr uint64_t kLate = 100;                     // ms on the way
    explicit LeadEcho(LeadLink::Clock clock, cooppartner::Puppet::Reset reset = nullptr, bool back = false) : first(clock, reset), second(clock, reset), back(back) {}
    // As LeadLink::update; `leader` does not matter.
    void update(const mem::Memory& m, LeadLink::Frame f, uint64_t now) {
        if (f.load != load) { load = f.load; way.clear(); }
        const auto leads = f.leads;
        const auto among = [&](const Foe& foe, uint64_t Reinforcements::Replica::*which) {
            return std::any_of(f.copies.begin(), f.copies.end(), [&](const auto& c) { return c.*which == foe.handle; }) ? leads ? leads(foe) : Rank::Always : Rank::No;
        };
        f.leader = true;
        f.leads = [&](const Foe& foe) { return among(foe, back ? &Reinforcements::Replica::handle : &Reinforcements::Replica::original); };
        first.update(m, f, now);
        for (auto& b : first.packets(now)) way.push_back({now + kLate, std::move(b)});
        for (; !way.empty() && way.front().first <= now; way.pop_front()) if (auto p = wishwire::decode(way.front().second)) {
            std::vector<std::vector<uint8_t>> all;
            for (auto& l : p->lines) {
                const auto c = std::find_if(f.copies.begin(), f.copies.end(), [&](const auto& x) { return x.original == l.key.original; });
                if (c == f.copies.end()) continue;
                const auto number = c->number ? c->number : 1; // as LeadLink::find has it
                if (back && (l.over || l.key.copy != number)) continue;
                l.key.copy = back ? 0 : number;
                l.stand.at[0] += l.key.npc >= kBig ? kBesideBig : kBeside;
                all.push_back(wishwire::bytesOf(l));
            }
            for (const auto& b : wishwire::pack(p->head, all)) (void)second.hear(1, true, b, now);
        }
        f.leader = false;
        f.ownScript = back;
        f.leads = [&](const Foe& foe) { return among(foe, back ? &Reinforcements::Replica::original : &Reinforcements::Replica::handle); };
        second.update(m, f, now);
    }
    [[nodiscard]] LeadLink::Count counts() const { auto c = second.counts(); c.blind = first.counts().blind; return c; }
    [[nodiscard]] LeadLink::Count led() const { return first.counts(); }
private:
    LeadLink first, second;
    const bool back;
    std::deque<std::pair<uint64_t, std::vector<uint8_t>>> way;
    uint32_t load{};
};
}  // namespace ac6::coopfoes
