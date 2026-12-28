#pragma once
// The same enemies on every PC of a squad. Pure: no game memory, no Steam. docs/coop_game_link.md chapter 5.
//
// Every PC plays the mission with its own enemies, and the map gives the same enemy the same number everywhere. So
// nobody has to send an enemy, only what cannot be the same by itself:
//
//   SharedDamage  how much every pilot has taken off every enemy. Each PC counts the hits of its own pilot only and
//                 sends the sums; a sum that comes twice, late or not at all changes nothing in the end. The AP here is
//                 what is left after the hits of all. A friend's AC here shoots, too, but its hits are given back: the
//                 friend's own PC tells of them. The same for the shield of a boss, as SharedDamage(shared::kShield):
//                 a value that comes back by itself and that can be gone more than once.
//                 What nobody of the squad did (allies of the mission, falls, explosions) happens on every PC in its
//                 own measure: the largest sum of one PC counts, once, for all. So an enemy does not live on for one.
//                 The same for what an enemy AC repairs.
//   SharedPlaces  where the enemies are on the PC of one pilot, ten times a second: of the leader, and of the others those
//                 that the leader does not have out (FoeLink). The others lead their own enemies there. They walk and
//                 shoot by themselves everywhere.
//
// SharedDamage: step() on the game's thread, the rest on the present thread. It has its own lock.
#include "coop_partner_stream.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <compare>

#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

namespace ac6::coopfoes {
// An enemy of the map, or a copy that every PC makes of it: number 1, 2, ...
struct Key {
    uint64_t original{};
    int32_t npc{};
    uint32_t copy{};
    auto operator<=>(const Key&) const = default;
};
namespace shared {
inline constexpr uint8_t kDamage = 0x51, kPlaces = 0x52, kShield = 0x53;  // the first byte; other packets of the squad have others
inline constexpr uint8_t kLeft = 0x5F;                         // what those who have left had done
inline constexpr size_t kMostDamage = 41, kMostPlaces = 30, kMostLeft = 32;    // one datagram
inline constexpr int32_t kMostAp = 100'000'000;
inline constexpr size_t kMostFoes = 512;                       // of one load that others may tell of: no map has that many
using cooppartner::motion::Reader;
using cooppartner::motion::Writer;
struct Head { int32_t mission{}; uint32_t load{}; };
inline void begin(Writer& w, uint8_t kind, size_t n, const Head& h) { w.put(kind); w.put(uint8_t(n)); w.put(h.mission); w.put(h.load); }
inline void put(Writer& w, const Key& k) { w.put(k.original); w.put(k.npc); w.put(uint8_t(k.copy)); }
[[nodiscard]] inline bool get(Reader& r, Key& k) {
    uint8_t copy{};
    if (!r.get(k.original) || !r.get(k.npc) || !r.get(copy) || k.npc <= 0) return false;
    k.copy = copy;
    return true;
}
// The number of entries, and the head.
[[nodiscard]] inline std::optional<unsigned> open(Reader& r, uint8_t kind, size_t most, Head& h) {
    uint8_t is{}, n{};
    if (!r.get(is) || is != kind || !r.get(n) || !n || n > most || !r.get(h.mission) || !r.get(h.load) || !h.load) return {};
    return n;
}
}  // namespace shared

class SharedDamage {
public:
    using Pilot = uint64_t;
    enum class By { Own, Friend, Other };                      // Other: falls, explosions, allies and other enemies
    static constexpr uint64_t kTogether = 20000;               // ms in which all of a squad have loaded the mission again
    static constexpr uint64_t kTwice = 400;                    // ms in which a change is told again and again: the line loses some
    static constexpr uint64_t kOver = 600;                     // ms after it fell here in which the friends' last hits on it still come
    // kDamage or kShield. `times`: only how often it breaks counts, not what has been taken off.
    explicit SharedDamage(uint8_t which = shared::kDamage, bool times = false) : kind(which), timesOnly(times) {}
    // The mission was loaded (again): every enemy has its whole AP. `load` never repeats on this PC and is not 0.
    void begin(int32_t mission, uint32_t load, uint64_t now) {
        const std::scoped_lock hold(lock);
        head = {mission, load};
        // Who went on to another load shortly before this PC left its own one is in the new try already: all begin again, and it was
        // the first. Long before that it had an error, alone: then it may still be in the try before. `clock` is of the last word there.
        for (auto& [id, p] : pilots) p.ahead = p.turned && clock < p.turned + kTogether, p.before = p.ahead ? 0 : p.load, p.turned = 0;
        started = clock = now;
        foes.clear();
        for (auto& [id, p] : pilots) p.left = false;
        next = nextLeft = {};
        sent = stirred = sentLeft = 0;
        dirty = false;
    }
    // One enemy in one update of the game. The AP it gets now, if that is not the one it has. `floor`: the script lets
    // it have no less for now; what the others have done beyond that waits until it does.
    [[nodiscard]] std::optional<int32_t> step(const Key& k, int32_t ap, By by, uint64_t now, int32_t floor = 0) {
        const std::scoped_lock hold(lock);
        auto& f = foes[k];
        const auto lost = f.known ? std::max(0, f.ap - std::max(ap, 0)) : 0;
        return settle(f, ap, by == By::Own ? Hits{lost, 0} : by == By::Friend ? Hits{0, lost} : Hits{}, by == By::Other ? lost : 0, now, floor);
    }
    // The same, when every hit is known: what the own pilot and the friends' ACs here have taken off since the last update.
    // What is beyond that nobody of the squad did. A hit and the AP it took may be seen one update apart, either one first.
    struct Hits { int32_t own{}, friends{}; };
    [[nodiscard]] std::optional<int32_t> step(const Key& k, int32_t ap, const Hits& by, uint64_t now, int32_t floor = 0) {
        const std::scoped_lock hold(lock);
        auto& f = foes[k];
        Hits old = f.early, fresh{std::max(by.own, 0), std::max(by.friends, 0)}, sure;
        const auto match = [&](int32_t lost, Hits& left) {     // what remains of it
            const auto own = std::min(lost, left.own), friends = std::min(lost - own, left.friends);
            left = {left.own - own, left.friends - friends};
            sure = {sure.own + own, sure.friends + friends};
            return lost - own - friends;
        };
        if (!f.known) {                                        // out and hit in the same update: no AP from before tells of it
            sure = std::exchange(fresh, {});
            f.spent = sure.own + sure.friends;
            return settle(f, ap, sure, 0, now, floor);
        }
        // First what cannot wait any longer: the hits of the update before, and the AP of the update before.
        auto lost = match(f.known ? std::max(0, f.ap - std::max(ap, 0)) : 0, old);
        auto other = match(f.open, fresh);
        lost = match(lost, fresh);
        lost -= std::min(lost, std::exchange(f.spent, 0));     // the AP of those hits, seen only now
        f.open = ap > 0 ? lost : 0;
        if (ap <= 0) other += lost;
        f.early = fresh;
        return settle(f, ap, sure, other, now, floor);
    }
    // An enemy AC repairs itself: `put` is what the game has given it here just now, `worth` what that has to be. The largest
    // sum of one PC counts for all, once: with the first one that does it. `most`: its whole AP. Returns the AP it gets now.
    [[nodiscard]] int32_t repair(const Key& k, int32_t ap, int32_t put, int32_t worth, int32_t most, uint64_t now) {
        const std::scoped_lock hold(lock);
        clock = std::max(clock, now);
        auto& f = foes[k];
        const auto add = [&](uint32_t& sum, uint64_t to) { sum = uint32_t(std::min<uint64_t>(shared::kMostAp, to)); stir(f, now); };
        if (worth > 0) add(f.healed, uint64_t(f.healed) + uint32_t(worth));
        uint64_t all = f.healed;
        each(f, now, [&](const Part& p) { all = std::max(all, p.healed); });
        const auto more = all > f.whole ? int64_t(all - f.whole) : 0;
        f.whole = std::max(all, f.whole);
        if (ap <= 0) {                                         // it was down before this was known: it stays down, for the friends, too
            if (more) { add(f.rest, std::max(uint64_t(f.rest), rest(f, now)) + uint64_t(more)); f.taken += uint64_t(more); }
            return ap;
        }
        auto next = int64_t(ap) - put + more;
        if (more && next > most) {                             // not beyond the whole. What the friends have done before goes with it
            const auto open = due(f, now);
            if (open > f.taken) f.taken += std::min<uint64_t>(open - f.taken, uint64_t(next - most));
            next = most;
        }
        next = std::max<int64_t>(1, next);
        if (f.known && next != ap) f.ap = int32_t(std::clamp<int64_t>(int64_t(f.ap) + more, next, std::max<int64_t>(most, next)));
        return int32_t(next);
    }
private:
    struct Foe;
    // `by`: whose the AP was that is gone here. `other`: nobody's of the squad.
    [[nodiscard]] std::optional<int32_t> settle(Foe& f, int32_t ap, const Hits& by, int32_t other, uint64_t now, int32_t floor) {
        clock = std::max(clock, now);
        const int32_t was = ap;
        const bool stood = f.known && f.ap > 0;
        if (timesOnly) other = 0;
        const auto add = [&](uint32_t& sum, uint64_t to) { sum = uint32_t(std::min<uint64_t>(shared::kMostAp, to)); stir(f, now); };
        // Destroyed here is destroyed: it cannot be given back.
        if (const auto mine = by.own + (ap > 0 ? 0 : by.friends); mine > 0) add(f.own, uint64_t(f.own) + uint32_t(mine));
        if (other > 0) {
            add(f.rest, uint64_t(ap > 0 ? f.rest : std::max(uint64_t(f.rest), rest(f, now))) + uint32_t(other));
            f.taken += uint32_t(other);
        }
        if (ap > 0) ap += by.friends;
        const auto all = due(f, now);
        if (ap > 0) {
            if (all > f.taken) {
                const auto more = std::min<uint64_t>(all - f.taken, uint32_t(std::max(0, ap - std::max(0, floor))));
                ap -= int32_t(more);
                f.taken = floor > 0 ? f.taken + more : all;
            } else if (all < f.taken) {                        // the same happened on another PC, and is off already
                ap = int32_t(std::min<uint64_t>(shared::kMostAp, uint32_t(ap) + (f.taken - all)));
                f.taken = all;
            }
        } else if (kind == shared::kShield) f.taken = all;     // broken: what was shot at it meanwhile is not kept for the next one
        else if (stood || !f.known) f.taken = std::max(f.taken, all);  // more than it had: not kept for its next form
        if (kind == shared::kShield) {
            // Broken for one is broken for all: who missed one, because it was not up again yet, breaks with the next.
            const auto most = breaks(f, now);
            if (ap > 0 && floor <= 0 && most > f.broken) { ap = 0; f.taken = all; f.broken = most; stir(f, now); }
            else if (ap <= 0 && stood && f.broken < 255) { ++f.broken; stir(f, now); }
        }
        if (ap <= 0) f.late = 0;
        else if (f.late) {                                     // counted already, and not written then
            const auto to = int64_t(ap) + f.late;
            ap = int32_t(std::clamp<int64_t>(to, std::max(0, std::min(ap, floor)), shared::kMostAp));
            f.late = ap > 0 ? std::min<int64_t>(0, to - ap) : 0;
        }
        if (ap <= 0 && f.open > 0 && kind == shared::kDamage && !timesOnly) {  // the friends' part has brought it down before it was known whose this was
            add(f.rest, std::max(uint64_t(f.rest), rest(f, now)) + uint32_t(f.open));
            f.taken += uint32_t(f.open);
        }
        if (ap <= 0) f.open = 0;
        if (ap <= 0 && (stood || !f.known)) f.fell = now;
        f.known = true;
        f.ap = ap;
        return ap != was ? std::optional(ap) : std::nullopt;
    }
public:
    // Other AP than before without a hit: more durability, a repair.
    void set(const Key& k, int32_t ap) {
        const std::scoped_lock hold(lock);
        auto& f = foes[k];
        f.known = true;
        f.ap = ap;
        f.late = 0;
    }
    // The game did not take the AP of the last step() or repair(): it still has `ap`. The next step() asks for it again.
    void refused(const Key& k, int32_t ap, int32_t want) {
        const std::scoped_lock hold(lock);
        auto& f = foes[k];
        f.ap = ap;
        f.late = want <= 0 ? -2ll * shared::kMostAp : f.late + want - ap;
    }
    // For every other pilot, when it is time: what has changed in the last second at once, everything else in turn. A change is
    // told every 50 ms for a while, and nothing else with it when there is no newer one.
    [[nodiscard]] std::optional<std::vector<uint8_t>> packet(uint64_t now) {
        const std::scoped_lock hold(lock);
        const bool again = !dirty && stirred && now < stirred + kTwice;
        if (!head.load || (sent && now - sent < (dirty || again ? 50u : 500u))) return {};
        std::vector<const Entry*> out;
        for (const auto& e : foes) if (e.second.tells() && now < e.second.changed + 1000 && out.size() < shared::kMostDamage) out.push_back(&e);
        const auto fresh = out.size();
        auto at = foes.upper_bound(next);
        for (size_t n = 0; !again && n < foes.size() && out.size() < shared::kMostDamage; ++n, ++at) {
            if (at == foes.end()) at = foes.begin();
            next = at->first;
            if (at->second.tells() && std::find(out.begin(), out.begin() + ptrdiff_t(fresh), &*at) == out.begin() + ptrdiff_t(fresh)) out.push_back(&*at);
        }
        if (out.empty()) return {};
        shared::Writer w;
        shared::begin(w, kind, out.size(), head);
        for (const auto* e : out) { shared::put(w, e->first); w.put(e->second.own); w.put(e->second.rest); w.put(e->second.broken); if (kind == shared::kDamage) w.put(e->second.healed); }
        sent = now;
        dirty = false;
        return std::move(w.bytes);
    }
    // From `id`, over a connection that proves it. False: not one of these, broken, or from another mission. `past`: shields
    // that broke there broke long ago. They are counted here, and nothing breaks for them now.
    bool hear(Pilot id, std::span<const uint8_t> bytes, uint64_t now, bool past = false) {
        shared::Reader r(bytes);
        shared::Head h;
        const auto n = shared::open(r, kind, shared::kMostDamage, h);
        struct In { Key key; uint32_t own{}, rest{}, healed{}; uint8_t broken{}; };
        std::vector<In> in;
        for (unsigned i = 0; n && i < *n; ++i) {
            In e;
            if (!shared::get(r, e.key) || !r.get(e.own) || !r.get(e.rest) || !r.get(e.broken) || e.own > uint32_t(shared::kMostAp) ||
                e.rest > uint32_t(shared::kMostAp) || (e.broken && kind != shared::kShield) ||
                (kind == shared::kDamage && (!r.get(e.healed) || e.healed > uint32_t(shared::kMostAp)))) return false;
            in.push_back(e);
        }
        if (!n || !r.empty()) return false;
        const std::scoped_lock hold(lock);
        if (!head.load || h.mission != head.mission || !id) return false;
        clock = std::max(clock, now);
        if (!arrives(id, h.load, now)) return false;
        for (const auto& e : in) {
            if (foes.size() >= shared::kMostFoes && !foes.contains(e.key)) continue;
            auto& f = foes[e.key];
            const bool waits = breaks(f, now) > f.broken;      // for a friend's that has just broken
            auto& s = f.heard[id];
            s.now = std::max(s.now, e.own);
            s.rest = std::max(s.rest, e.rest);
            s.healed = std::max(s.healed, e.healed);
            s.broken = std::max(s.broken, e.broken);
            if (past && !waits) f.broken = std::max(f.broken, breaks(f, now));
            if (kind != shared::kShield && f.known && f.ap <= 0 && now < f.fell + kOver) f.taken = std::max(f.taken, due(f, now));  // hits of the last moment, beyond its AP
        }
        return true;
    }
    // What those who have left had done, as far as it counts here, twice a second and in turn: who has missed the last of it, or has
    // loaded since, hears it from the others.
    [[nodiscard]] std::optional<std::vector<uint8_t>> leavers(uint64_t now) {
        const std::scoped_lock hold(lock);
        if (!head.load || (sentLeft && now - sentLeft < 500)) return {};
        std::vector<Pilot> gone;
        for (const auto& [id, p] : pilots) if (p.left) gone.push_back(id);
        if (gone.empty()) return {};
        sentLeft = now;
        struct Of { Key key; Pilot id{}; Part part; };
        std::vector<Of> out;
        auto at = foes.upper_bound(nextLeft);
        for (size_t n = 0; n < foes.size() && out.size() + gone.size() <= shared::kMostLeft; ++n, ++at) {
            if (at == foes.end()) at = foes.begin();
            nextLeft = at->first;
            for (const auto& [id, s] : at->second.heard) if (std::find(gone.begin(), gone.end(), id) != gone.end())
                if (const auto p = part(id, s, now); p.own || p.rest || p.healed) out.push_back({at->first, id, p});
        }
        if (out.empty()) return {};
        shared::Writer w;
        shared::begin(w, shared::kLeft, out.size(), head);
        for (const auto& o : out) {
            shared::put(w, o.key);
            w.put(o.id);
            for (const auto sum : {o.part.own, o.part.rest, o.part.healed}) w.put(uint32_t(std::min<uint64_t>(shared::kMostAp, sum)));
        }
        return std::move(w.bytes);
    }
    // From `id`, of others. False as in hear(), and as long as it may be in the try before: it says so again. `self`: this pilot,
    // who may have been away for a moment and knows best himself.
    bool hearLeavers(Pilot id, std::span<const uint8_t> bytes, uint64_t now, Pilot self) {
        shared::Reader r(bytes);
        shared::Head h;
        const auto n = shared::open(r, shared::kLeft, shared::kMostLeft, h);
        struct In { Key key; Pilot of{}; Told told; };
        std::vector<In> in;
        for (unsigned i = 0; n && i < *n; ++i) {
            In e;
            if (!shared::get(r, e.key) || !r.get(e.of) || !e.of || !r.get(e.told.own) || !r.get(e.told.rest) || !r.get(e.told.healed) ||
                std::max({e.told.own, e.told.rest, e.told.healed}) > uint32_t(shared::kMostAp)) return false;
            in.push_back(e);
        }
        if (!n || !r.empty() || kind != shared::kDamage) return false;
        const std::scoped_lock hold(lock);
        if (!head.load || h.mission != head.mission || !id) return false;
        clock = std::max(clock, now);
        if (!arrives(id, h.load, now) || !counts(id, now)) return false;
        for (const auto& e : in) {
            if (e.of == self || (foes.size() >= shared::kMostFoes && !foes.contains(e.key))) continue;
            auto& f = foes[e.key];
            if (f.heard.size() >= kMostPilots && !f.heard.contains(e.of)) continue;
            if (pilots.size() < 2 * kMostPilots || pilots.contains(e.of)) pilots[e.of].left = true;  // and tells of it in turn
            auto& t = f.heard[e.of].told;
            t = {std::max(t.own, e.told.own), std::max(t.rest, e.told.rest), std::max(t.healed, e.told.healed)};
            if (f.known && f.ap <= 0) f.taken = std::max(f.taken, due(f, now));  // it is down here, too: not kept for its next form
        }
        return true;
    }
    // The load that `id` is in, from another packet of it: here nobody tells anything before the first hit. Else that one,
    // still from the try before, would be taken off the enemies of the new one.
    void meet(Pilot id, const shared::Head& h, uint64_t now) {
        const std::scoped_lock hold(lock);
        if (!head.load || h.mission != head.mission || !id) return;
        clock = std::max(clock, now);
        (void)arrives(id, h.load, now);
    }
    // A friend has left. What it has done stays done, and its load is kept: when it comes back without loading, its sums
    // go on from there. Only sums of the try before, which wait for its load here, will never count.
    void forget(Pilot id) {
        const std::scoped_lock hold(lock);
        const auto p = pilots.find(id);
        if (p != pilots.end()) p->second.turned = 0;           // when it comes back, that is no common restart
        if (p != pilots.end() && stale(p->second, clock)) for (auto& [k, f] : foes) f.heard.erase(id);
        else if (p != pilots.end()) p->second.left = true;
    }
    // How many friends are still taken to be in the try before: nothing they have said counts until that ends.
    [[nodiscard]] unsigned waiting(uint64_t now) const {
        const std::scoped_lock hold(lock);
        return unsigned(std::count_if(pilots.begin(), pilots.end(), [&](const auto& p) { return p.second.sums && stale(p.second, now); }));
    }
    [[nodiscard]] uint32_t own(const Key& k) const { const std::scoped_lock hold(lock); const auto f = foes.find(k); return f == foes.end() ? 0 : f->second.own; }
    // A shield that is broken here only to follow the friends: they hear nothing of it.
    void opened(const Key& k, uint64_t now) {
        const std::scoped_lock hold(lock);
        auto& f = foes[k];
        f.known = true;
        f.ap = 0;
        f.taken = due(f, now);
        f.broken = std::max(f.broken, breaks(f, now));
    }
    [[nodiscard]] unsigned broken(const Key& k) const { const std::scoped_lock hold(lock); const auto f = foes.find(k); return f == foes.end() ? 0 : f->second.broken; }
private:
    static constexpr size_t kMostPilots = 16;                  // that one enemy may be told of
    struct Told { uint32_t own{}, rest{}, healed{}; };
    // Of one friend: before, restBefore: in the loads it has left behind. told: all of that, as the others say it of one who has left.
    struct Sum {
        uint64_t before{};
        uint32_t now{}, rest{}, restBefore{}, healed{}, healedBefore{};
        uint8_t broken{};
        Told told;
        void again(bool keep) noexcept {
            if (keep) { before += now; restBefore = std::max(rest, restBefore); healedBefore = std::max(healed, healedBefore); }
            now = rest = healed = 0;
            broken = 0;
        }
    };
    struct Foe {
        int32_t ap{};
        uint32_t own{}, rest{}, healed{};                      // taken off by the own pilot since the load; by nobody of the squad; repaired here
        uint64_t taken{}, changed{}, whole{};                  // the part of due() that is off already; the part of the repairs that is on
        uint64_t fell{};                                       // when it came to 0 here
        Hits early;                                            // hits whose AP is not seen yet
        int32_t open{};                                        // AP whose hit is not seen yet
        int32_t spent{};                                       // hits of the first update, counted without its AP
        int64_t late{};                                        // what a refused write has still to change
        std::map<Pilot, Sum> heard;
        uint8_t broken{};                                      // a shield: how often
        bool known{};
        [[nodiscard]] bool tells() const noexcept { return own || rest || broken || healed; }
    };
    using Entry = std::map<Key, Foe>::value_type;
    // left: since this PC has loaded.
    struct Friend { uint32_t load{}, last{}, before{}; bool sums{}, left{}; uint64_t told{}, turned{}; bool ahead{}; };  // told: when it was heard last. turned: since when it is in another load, this PC in the same
    const uint8_t kind;
    const bool timesOnly;
    mutable std::mutex lock;
    std::map<Key, Foe> foes;
    std::map<Pilot, Friend> pilots;
    shared::Head head;
    Key next, nextLeft;
    uint64_t started{}, sent{}, sentLeft{}, clock{}, stirred{};  // clock: the latest time anybody has told; stirred: the last change
    bool dirty{};

    void stir(Foe& f, uint64_t now) noexcept { f.changed = stirred = now; dirty = true; }
    // A word of `id`. False: from the load before its last.
    [[nodiscard]] bool arrives(Pilot id, uint32_t load, uint64_t now) {
        auto& p = pilots[id];
        if (load != p.load) {
            // The friend has loaded it again and counts from nothing. What was taken off here before stays off.
            if (p.sums && load == p.last) return false;        // an old packet
            // One taken for ahead that loads soon after was in the try before all the time: what it did there comes off again.
            const bool old = stale(p, now) || (p.ahead && now < started + kTogether);
            p.ahead = false;
            for (auto& [k, f] : foes) if (auto s = f.heard.find(id); s != f.heard.end()) s->second.again(!old);
            p.turned = p.load && !old ? std::max<uint64_t>(now, 1) : 0;
            p.last = p.load;
            p.load = load;
        }
        p.sums = true;
        p.told = now;
        return true;
    }

    // After a common restart the sums of a friend who has not loaded yet belong to the try before. Who still says the
    // same load much later was not part of a restart: only the own PC has loaded again. Who loads says nothing (FoeLink::
    // packets), so a slow one is not taken for that.
    bool stale(const Friend& p, uint64_t now) const { return p.load == p.before && (now < started + kTogether || p.told < started + kTogether); }
    bool counts(Pilot id, uint64_t now) const { const auto p = pilots.find(id); return p == pilots.end() || !stale(p->second, now); }
    // What one friend has done to it that counts here: by its own words, and for one who has left by those of the others.
    struct Part { uint64_t own{}, rest{}, healed{}; };
    Part part(Pilot id, const Sum& s, uint64_t now) const {
        Part p{s.told.own, s.told.rest, s.told.healed};
        if (counts(id, now)) p = {std::max(p.own, s.before + s.now), std::max({p.rest, uint64_t(s.rest), uint64_t(s.restBefore)}), std::max({p.healed, uint64_t(s.healed), uint64_t(s.healedBefore)})};
        return p;
    }
    template<class Call> void each(const Foe& f, uint64_t now, const Call& call) const { for (const auto& [id, s] : f.heard) call(part(id, s, now)); }
    // What nobody of the squad did: the most that one PC has seen.
    uint64_t rest(const Foe& f, uint64_t now) const {
        uint64_t most = f.rest;
        each(f, now, [&](const Part& p) { most = std::max(most, p.rest); });
        return most;
    }
    uint8_t breaks(const Foe& f, uint64_t now) const {
        uint8_t most = 0;
        for (const auto& [id, s] : f.heard) if (counts(id, now)) most = std::max(most, s.broken);
        return most;
    }
    // All that has to be off here beside the own pilot's part.
    uint64_t due(const Foe& f, uint64_t now) const {
        uint64_t all = rest(f, now);
        each(f, now, [&](const Part& p) { all += p.own; });
        return all;
    }
};

class SharedPlaces {
public:
    static constexpr uint64_t kEvery = 100, kOld = 1000, kTogether = SharedDamage::kTogether;
    // This PC has loaded the mission again. The other one may still tell of the try before for a while. One that has begun
    // again while this PC was still in its last try is in the new one already.
    void begin(uint64_t now) { before = ahead ? 0 : load; ahead = false; began = now; seen.clear(); newest = 0; }
    // The load that the other one is in, from any packet of it. False: what it tells is of the try before.
    bool meet(uint32_t its, uint64_t now) {
        if (!its || its == left) return false;                 // an old packet
        if (its != load) { ahead = load && load != before; left = load; load = its; seen.clear(); newest = 0; }
        return load != before || now - began >= kTogether;
    }
    struct Foe { Key key; std::array<float, 3> at{}; };        // at: on the map (coop_origin.hpp)
    // The leader's PC: the enemies, the most important ones first.
    [[nodiscard]] std::optional<std::vector<uint8_t>> packet(std::span<const Foe> all, int32_t mission, uint32_t loaded, uint64_t now) {
        if (all.empty() || !loaded || (sent && now - sent < kEvery)) return {};
        sent = now;
        const auto n = std::min(all.size(), shared::kMostPlaces);
        shared::Writer w;
        shared::begin(w, shared::kPlaces, n, {mission, loaded});
        w.put(uint32_t(now));
        for (size_t i = 0; i < n; ++i) { shared::put(w, all[i].key); w.put(all[i].at); }
        return std::move(w.bytes);
    }
    // The others.
    bool hear(std::span<const uint8_t> bytes, int32_t mission, uint64_t now) {
        shared::Reader r(bytes);
        shared::Head h;
        uint32_t when{};
        const auto n = shared::open(r, shared::kPlaces, shared::kMostPlaces, h);
        if (!n || !r.get(when)) return false;
        std::vector<Foe> in(*n);
        for (auto& f : in) {
            if (!shared::get(r, f.key) || !r.get(f.at)) return false;
            for (const float v : f.at) if (!std::isfinite(v) || std::fabs(v) > 1e6f) return false;
        }
        if (!r.empty() || h.mission != mission || !meet(h.load, now)) return false;
        if (newest && int32_t(when - newest) <= 0) return false;
        newest = when;
        for (const auto& f : in) {
            if (seen.size() >= shared::kMostFoes && !seen.contains(f.key)) continue;
            auto& s = seen[f.key];
            const auto dt = float(when - s.when);
            const bool follows = s.heard && dt > 0 && dt < 1000;
            // Faster than 1 km/s: it has been put elsewhere. The ground
            // follower can distinguish a new track from accumulated drift.
            const bool flies = follows && std::hypot(f.at[0] - s.at[0], f.at[1] - s.at[1], f.at[2] - s.at[2]) < dt;
            s.reset = !flies;
            for (size_t i = 0; i < 3; ++i) s.speed[i] = flies ? (f.at[i] - s.at[i]) / dt : 0;
            s.at = f.at;
            s.when = when;
            s.heard = now;
        }
        return true;
    }
    // Where it is at the leader's by now. Nothing: not told lately.
    struct Sample { std::array<float, 3> at{}; float speed{}; bool reset{}; };
    [[nodiscard]] std::optional<std::array<float, 3>> where(const Key& k, uint64_t now, Sample* measured = nullptr) const {
        const auto s = seen.find(k);
        if (s == seen.end() || now - s->second.heard > kOld) return {};
        auto at = s->second.at;
        // A fast boss can cover more than the entire warp threshold
        // between reports. A prediction alone must never relocate it.
        const auto& v = s->second.speed;
        const float speed = std::hypot(v[0], v[1], v[2]);
        if (measured) *measured = {at, speed, s->second.reset};
        const float ms = float(std::min<uint64_t>(now - s->second.heard, 2 * kEvery));
        const float ahead = speed * ms > 20.f ? 20.f / speed : ms;
        for (size_t i = 0; i < 3; ++i) at[i] += v[i] * ahead;
        return at;
    }
    void clear() { seen.clear(); load = 0; newest = 0; sent = 0; }
private:
    struct Seen { std::array<float, 3> at{}, speed{}; uint32_t when{}; uint64_t heard{}; bool reset{}; };
    std::map<Key, Seen> seen;
    uint32_t load{}, newest{}, left{}, before{};               // its load, the one it had until then, and the one of the try before
    uint64_t sent{}, began{};
    bool ahead{};                                              // it has loaded again since this PC has
};
}  // namespace ac6::coopfoes
