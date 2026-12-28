#pragma once
// What the scripts of a mission ask of the own pilot alone, answered for the whole squad. Pure: no game memory, no
// Steam. docs/coop_game_link.md chapter 5.
//
// Every PC plays the mission with its own script. In 19 missions a script waits until "the own AC has hit it"
// (3[23]), and it knows only the hits on this PC: who is down, out of ammunition or far away would stay behind the
// others for good. So everybody tells
//   - what the own pilot has hit, and how long ago: for a second that is a hit on every PC
//   - which of the events with such a question are over: who still waits in one of them need not hit any more. That stays
//     so when a friend has finished the mission and is back in the garage, or has left: nobody else may be there to hit it
// And of the one fight with an ending that can be missed (the Ice Worm):
//   - who is a stage behind the others (coop_foes_link.hpp opens its shield at once then)
//   - that the last chance is over. It ends the mission as failed only when it is over for everybody.
//
// A number of an event is the id of the flag that the game sets when the event is over. It holds the map, too.
// hit() and lost() on the game's thread, the rest on any. It has its own lock.
#include "coop_partner_stream.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <ctime>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <span>
#include <vector>

namespace ac6::coopscript {
inline constexpr uint8_t kHelp = 0x56, kVersion = 1;           // the first two bytes of the packet
// The mission and the load of who has sent such a packet, for others who have to know them (coop_foes_link.hpp).
struct Where { int32_t mission{}; uint32_t load{}; };
[[nodiscard]] inline std::optional<Where> whereOf(std::span<const uint8_t> bytes) {
    cooppartner::motion::Reader r(bytes);
    uint8_t kind{}, version{};
    uint32_t n{};
    Where w;
    if (!r.get(kind) || kind != kHelp || !r.get(version) || version != kVersion || !r.get(n) || !r.get(w.mission) || !r.get(w.load) || !w.load) return {};
    return w;
}
// A fight in stages: the events that end them, in order, and the one that ends the mission as failed when its state comes.
// boss: its model. lies: a state that it has from its fall until it gets up, or goes on to the next stage. rises: one that comes
// then. Only as long as it lies there it can go on to the next stage. until: one that comes with the fall; it gets up when that is over.
struct Stages { int32_t mission; std::array<uint32_t, 3> done; uint32_t lost; int32_t state, boss, lies, rises, until; };
inline constexpr std::array<Stages, 1> kStages{{{3230, {2106802840, 2106802841, 2106802842}, 2106802965, 3230080, 6250, 62502003, 62502013, 62502001}}};

// What the pilot is told while ScriptHelp::waitsForFriends(), and its number on coopnotice::board().
inline constexpr uint32_t kWaiting = 0x40000000;
[[nodiscard]] inline std::wstring waiting(bool ja) { return ja ? L"部隊の戦闘が終わるのを待っています。" : L"Waiting for the squad to finish the fight."; }

class ScriptHelp {
public:
    using Pilot = uint64_t;
    static constexpr uint64_t kEvery = 500, kSoon = 50;        // ms between two packets; when there is something new
    static constexpr uint64_t kTwice = 400;                    // ms in which that is told again and again: the line loses some
    static constexpr uint64_t kFresh = 1000;                   // a friend's hit counts so long
    static constexpr uint64_t kWait = 120000;                  // so long a lost fight waits for the friends at most, and again from each of their stages on
    static constexpr uint64_t kSilent = 16000;                 // nothing heard for so long: that one is not waited for. Without its host a PC goes home after 15 s
    static constexpr uint64_t kSay = 3000;                     // a wait longer than this is told to the pilot
    static constexpr uint64_t kTogether = 20000;               // in which all of a squad have loaded the mission again
    static constexpr uint64_t kLook = 100;                     // between two looks at the flags
    static constexpr size_t kMostHits = 40, kMostDone = 60;    // one datagram
    struct Count { unsigned helpedByHit{}, helpedByDone{}, held{}, released{}, tooLate{}; bool operator==(const Count&) const = default; };

    // Every frame. `load`: another number after every load, 0 none yet, and while the next world loads. `over`: is that event over here?
    template<class Over> void step(int32_t mission, uint32_t load, uint64_t now, const Over& over) {
        const std::scoped_lock hold(lock);
        if (load != own.load || mission != own.mission) {
            own = {};
            own.mission = mission;
            own.load = load;
            watched.clear();
            past.clear();
            company.store(!friends.empty(), std::memory_order_relaxed);
            started = now;
            boss.store(0, std::memory_order_relaxed);
            timed.store(false, std::memory_order_relaxed);
            lostAt = wentOn = 0;
            sent = look = stirred = 0;
            for (auto& [id, p] : friends) p.before = p.load;
            for (const auto& s : kStages) if (s.mission == mission) watched.insert(watched.end(), s.done.begin(), s.done.end());
        }
        clock = now;
        if (!load) return;
        if (now < look) return;                                // a flag is a walk through a tree
        look = now + kLook;
        for (const auto e : watched) if (!has(own.done, e) && own.done.size() < kMostDone && over(e)) { own.done.push_back(e); dirty = true; }
    }
    // For all the others, when it is time.
    [[nodiscard]] std::optional<std::vector<uint8_t>> packet(uint64_t now) {
        const std::scoped_lock hold(lock);
        if (!own.load || (sent && now - sent < (dirty || (stirred && since(now, stirred) < kTwice) ? kSoon : kEvery))) return {};
        std::erase_if(own.hits, [&](const auto& h) { return since(now, h.second.at) > 2 * kFresh; });
        cooppartner::motion::Writer w;
        w.put(kHelp);
        w.put(kVersion);
        w.put(++count);
        w.put(own.mission);
        w.put(own.load);
        w.put(uint8_t(own.lost));
        w.put(uint8_t(std::min(own.hits.size(), kMostHits)));
        w.put(uint8_t(own.done.size()));
        size_t n = 0;
        for (const auto& [entity, h] : own.hits) if (n++ < kMostHits) { w.put(entity); w.put(uint16_t(std::min<uint64_t>(since(now, h.at), 0xFFFF))); }
        for (const auto e : own.done) w.put(e);
        sent = now;
        if (dirty) stirred = now;
        dirty = false;
        return std::move(w.bytes);
    }
    // From `id`, over a connection that proves it. False: not one of these.
    bool hear(Pilot id, std::span<const uint8_t> bytes, uint64_t now) {
        cooppartner::motion::Reader r(bytes);
        uint8_t kind{}, version{}, lost{}, hits{}, done{};
        uint32_t n{};
        Side in;
        if (!id || !r.get(kind) || kind != kHelp || !r.get(version) || version != kVersion || !r.get(n) || !r.get(in.mission) || !r.get(in.load) ||
            !in.load || !r.get(lost) || lost > 1 || !r.get(hits) || hits > kMostHits || !r.get(done) || done > kMostDone) return false;
        for (unsigned i = 0; i < hits; ++i) {
            int32_t entity{};
            uint16_t ago{};
            if (!r.get(entity) || !r.get(ago)) return false;
            if (ago < kFresh) in.hits[entity] = {now - std::min<uint64_t>(now, ago)};
        }
        for (unsigned i = 0; i < done; ++i) {
            uint32_t e{};
            if (!r.get(e)) return false;
            in.done.push_back(e);
        }
        if (!r.empty()) return false;
        in.lost = lost != 0;
        const std::scoped_lock hold(lock);
        auto [at, fresh] = friends.try_emplace(id);
        auto& f = at->second;
        if (!fresh && int32_t(n - f.count) <= 0) return true;  // overtaken on the way
        if (in.mission != own.mission) remember(f, now);       // it has gone on: what it had done here stays done
        f.count = n;
        f.load = in.load;
        f.heard = now;
        if (here(f, now)) for (const auto e : in.done) if (has(watched, e) && !has(f.side.done, e)) wentOn = now;
        for (const auto& [entity, h] : f.side.hits) if (f.side.load == in.load) { auto& mine = in.hits[entity]; mine.at = std::max(mine.at, h.at); }
        f.side = std::move(in);
        return true;
    }
    // Of those who are no longer in the squad.
    template<class Ids> void keep(const Ids& all) {
        const std::scoped_lock hold(lock);
        std::erase_if(friends, [&](const auto& f) {
            const bool left = std::find(all.begin(), all.end(), f.first) == all.end();
            if (left) remember(f.second, clock);
            return left;
        });
        // A failure that was held back is asked for again, also when nobody is left.
        company.store(!friends.empty() || !past.empty() || own.lost || own.late, std::memory_order_relaxed);
    }

    // A script asks whether the own AC has just hit `entity`, in the event `event` (0: not known). `own`: what the game found.
    [[nodiscard]] bool hit(uint32_t event, int32_t entity, bool own_, uint64_t now) {
        const std::scoped_lock hold(lock);
        if (!own.load) return own_;
        if (event && !has(watched, event) && watched.size() < kMostDone) watched.push_back(event);
        if (own_) {
            auto& h = own.hits[entity];
            if (since(now, h.at) > kFresh / 4) dirty = true;         // the first of a burst is told at once
            h.at = now;
            return true;
        }
        for (const auto& [id, f] : friends) if (here(f, now)) {
            if (event && has(f.side.done, event)) { ++tally.helpedByDone; return true; }
            const auto h = f.side.hits.find(entity);
            if (h != f.side.hits.end() && since(now, h->second.at) < kFresh) { ++tally.helpedByHit; return true; }
        }
        if (event && has(past, event)) { ++tally.helpedByDone; return true; }
        return false;
    }
    // A stage would end now, but its boss does not lie there any more: not before the next time (coop_script_hook.hpp). From now
    // on that is looked at until the mission is over, whoever leaves.
    void tooLate() {
        const std::scoped_lock hold(lock);
        if (!own.late) { own.late = true; ++tally.tooLate; }
        company.store(true, std::memory_order_relaxed);
    }
    // Where the boss was the last time, and whether its state `until` was ever seen in this load.
    std::atomic<uintptr_t> boss{};
    std::atomic<bool> timed{};
    // A script asks whether the state is there that ends the mission as failed. It is true no earlier than for all.
    [[nodiscard]] bool lost(uint64_t now, bool own_) {
        const std::scoped_lock hold(lock);
        if (own_ && !own.lost) { own.lost = dirty = true; lostAt = now; ++tally.held; }
        if (!own.lost) return false;
        const bool waits = waiting(now);
        if (!waits && !own.told) { own.told = true; ++tally.released; }
        return !waits;
    }
    // The own last chance is over and the friends' is not, for some time now: the pilot should know why nothing happens.
    [[nodiscard]] bool waitsForFriends(uint64_t now) const {
        const std::scoped_lock hold(lock);
        return own.lost && !own.told && since(now, lostAt) >= kSay && waiting(now);
    }
    // The friends are a stage further on.
    [[nodiscard]] bool behind(uint64_t now) const {
        const std::scoped_lock hold(lock);
        for (const auto& s : kStages) if (s.mission == own.mission) for (const auto e : s.done) if (!has(own.done, e)) {
            if (has(past, e)) return true;
            for (const auto& [id, f] : friends) if (here(f, now) && has(f.side.done, e)) return true;
        }
        return false;
    }
    // Is there anybody to ask, or something left of those who were? Cheap, for every condition of every script.
    [[nodiscard]] bool alone() const noexcept { return !company.load(std::memory_order_relaxed); }
    [[nodiscard]] Count counts() const { const std::scoped_lock hold(lock); return tally; }
private:
    struct Hit { uint64_t at{}; };
    struct Side {
        int32_t mission{};
        uint32_t load{};
        bool lost{}, told{}, late{};
        std::map<int32_t, Hit> hits;
        std::vector<uint32_t> done;
    };
    struct Friend { Side side; uint32_t count{}, load{}, before{}; uint64_t heard{}; };
    mutable std::mutex lock;
    Side own;
    std::vector<uint32_t> watched;                             // events with a question to the own pilot, met on this map
    static constexpr size_t kPast = 200;                       // more than any mission has of them
    std::vector<uint32_t> past;                                // over for friends who are not in this mission any more
    std::map<Pilot, Friend> friends;
    Count tally;
    uint64_t started{}, sent{}, look{}, lostAt{}, wentOn{}, clock{}, stirred{};  // wentOn: a friend has ended an event that is watched here; stirred: something new was told first
    uint32_t count = uint32_t(std::time(nullptr)) * 64;        // of the packets: goes on after the game was started anew
    bool dirty{};
    std::atomic<bool> company{};

    [[nodiscard]] static uint64_t since(uint64_t now, uint64_t at) noexcept { return now > at ? now - at : 0; }  // two threads
    [[nodiscard]] static bool has(const std::vector<uint32_t>& all, uint32_t e) { return std::find(all.begin(), all.end(), e) != all.end(); }
    [[nodiscard]] bool waiting(uint64_t now) const {
        if (since(now, std::max(lostAt, wentOn)) >= kWait) return false;
        // Won by one of the squad, whether it is still here or not: the word of that ends it as won (coop_mission_news.hpp).
        for (const auto& s : kStages) if (s.mission == own.mission) {
            if (has(past, s.done.back())) return true;
            for (const auto& [id, f] : friends) if (here(f, now) && has(f.side.done, s.done.back())) return true;
        }
        return std::any_of(friends.begin(), friends.end(), [&](const auto& f) {
            return here(f.second, now) && !f.second.side.lost && since(now, f.second.heard) < kSilent; });
    }
    void remember(const Friend& f, uint64_t now) {
        if (own.load && here(f, now)) for (const auto e : f.side.done) if (past.size() < kPast && !has(past, e)) past.push_back(e);
    }
    // In the same mission, and not still in the try before (coop_foes_shared.hpp, SharedDamage::stale).
    [[nodiscard]] bool here(const Friend& f, uint64_t now) const {
        return f.side.mission == own.mission && !(f.load == f.before && (now < started + kTogether || f.heard < started + kTogether));
    }
};
}  // namespace ac6::coopscript
