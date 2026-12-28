#pragma once
// The whole squad goes on together through a mission. Pure: no game memory, no Steam. docs/coop_catch_up.md
//
// Every PC plays the mission with its own script, and the script only looks at its own player: "in this area", "near this",
// "has used this". So a scene, a checkpoint or a boss began only for who was there. Now every PC tells how far the events of its
// script are (coop_catch_up_table.hpp: only the ways, those that the way on hangs on). Where a friend's is past what it asks of the
// player and the own one still waits there, that counts as met here, too (coop_catch_up_native.hpp), and the own script goes on by
// itself, step by step, in the game's own way: its scenes, fades, checkpoints and warps come with it, at the same time as there.
//
// Nobody is moved for that, however long he stays away. Only when something shuts (closing), who was not there when the last way it hangs on
// was opened, and is not inside by now, is set down on the path a friend has walked, inside, looking along it: where exactly,
// coop_catch_up_place.hpp says with the map of the moment. Not during a scene, not beside a friend who is in one, and not in the middle
// of a boost. Who is shot down is carried along as he is, onto the ground. Nothing of this brings a fade or a softening of its own.
//
// One who starts again takes the others with him, from the same checkpoint: a mission has one state for the squad. Not somebody who
// has won it already: his result and his pay are being written down.
//
// The tries have one number for the whole squad, round(): only a pilot who asks for a new try himself makes it higher, and who follows
// takes the number of the friend he follows as it is. When every PC counted for itself, a follower counted two for one restart, was
// ahead of the friend he had followed, and four PCs took each other back every nine seconds (2026-12-27). And whatever the numbers say,
// never two restarts for a friend in a row (kPlayed): the second time only the number is taken over. But for what the pilot of the host
// has chosen himself (`led`): that is done by everybody, as often as he likes. When the whole squad is down he is the only one who is
// asked (CoopAir::step). Who follows him says so, too: his word may be there before the host's.
//
// step(), packet(), keep(): one thread. hear() may come from another one. wanted(), forced(), running(), need(), settled(), again(), begun(), round(): the game's thread.
#include "coop_catch_up_place.hpp"
#include "coop_catch_up_table.hpp"
#include "coop_partner_stream.hpp"
#include <array>
#include <cmath>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace ac6::catchup {
inline constexpr uint8_t kCatchUp = 0x55, kVersion = 3;

enum class Again : uint8_t { no, beginning, checkpoint };
struct Facts {
    uint64_t self{};           // the own number in the squad
    int32_t mission{};
    int script{};              // 100 * XX + YY, 0 while no mission runs
    int32_t attempt{};         // the own script's count: up by one or two with a retry
    int32_t place{-1};         // of the checkpoint, -1 none
    uint32_t load{};           // another number for every world
    bool running{};            // the mission's body runs and nothing is decided yet
    bool resumed{};            // this world began at the checkpoint
    bool scene{};              // the game shows a scene or loads: nobody is moved now
    bool ground{};             // the AC stands on something
    std::optional<Vec3> at;    // the own AC, up or down
    bool down{};               // shot down, waiting for a friend
    bool boost{};              // in an assault boost or a quick boost
    bool won{};                // the mission is won: from here on it is only written down
    bool loading{};            // no world is there: the old one is gone, the next one is on its way
    bool lost{};               // the mission is failed
    Again asks{};              // the game has been asked for the same mission once more, and the old world still stands
    bool leads{};              // the host of the squad
};
// An event that runs, its line, and that it waits for what a player does. The game's line is the instruction it goes on with: one that
// waits at instruction 0 is at line 1. So instruction k has been done once the line is above k.
struct Now { uint16_t event{}, line{}; bool asks{}; };
struct Want { uint16_t event{}, line{}; };                   // what it asks before this line counts as met

class CatchUp {
public:
    static constexpr uint64_t kEvery = 500, kSoon = 100, kFresh = 5000, kBoost = 3000, kQuiet = 2000, kTogether = 60000;   // ms
    static constexpr uint64_t kLoose = 3000, kBegun = 10000, kFade = 300;   // a wall that hangs on no way just came; the setting up of a mission; the old world
    static constexpr uint64_t kBegan = 1000;                            // ms a mission has run until the world counts as the one of that try
    static constexpr uint64_t kPlayed = 60000;                          // ms in a mission after which a restart for a friend is no longer the last thing that happened
    static constexpr uint64_t kGoes = 15000;                            // ms after it was asked for that the old world still runs: nothing comes of it
    static constexpr uint64_t kStay = 2000;                             // ms a script waits at least before nobody is in a zone any more
    static constexpr uint64_t kTurn = 2500;                             // ms one waits to hear where those before him came down
    static constexpr float kStep = 8, kReached = 15;                    // m: between two marks; "is there, too"
    static constexpr size_t kMarks = 8, kPath = 96;
    static constexpr uint32_t kAway = ~0u;
    static constexpr int32_t kMostRounds = 100000;
    static constexpr uint16_t kDone = 0xFFFF;                           // as a line: through with it
    explicit CatchUp(const Table* t = nullptr) : table(t) {}

    // Every frame. `done(n)`: is event n of the running script done here?
    template<class Done> void step(const Facts& f, uint64_t ms, Done&& done) {
        const std::scoped_lock hold(lock);
        time = ms;
        const bool world = f.load != own.load || f.mission != own.mission || f.attempt != own.attempt || f.script != own.script || f.running != own.running;
        rounds(f, ms);
        if (world) {
            row = f.running && table ? table->of(f.script) : nullptr;
            ways.clear(), runs.clear(), want.clear(), path.clear(), marks = order = 0;
            seenShut.assign(row ? row->closing.size() : 0, false), seenWarp.assign(row ? row->scenes.size() : 0, false);
            shut = false, readyAt = looseAt = 0, since = ms, lastWay = ms;
            for (auto& [id, p] : pilots) p.old.clear();                       // those rounds were in the world before
            next = 0;
        }
        const bool begins = world;
        own = f;
        if (f.running && ms - since >= kBegan) ran = f.load;
        if (f.running && ms - since >= kPlayed) alone = 0;
        if (!row) return;
        if (f.at && sane(*f.at) && (path.empty() || apart(path.back().at, *f.at) >= kStep)) {
            path.push_back({*f.at, f.ground, ++marks});
            if (path.size() > kMarks) path.erase(path.begin());
        }
        // The ways that came to their end here since the last look. What nobody met for him, he did himself.
        for (const auto n : row->ways) {
            auto& w = ways[n];
            if (w.done || !done(int(n))) continue;
            w.done = true, next = 0;
            if (begins) { w.mark = marks; continue; }
            lastWay = ms, alone = 0;
            if (!w.away) w.mark = marks;
            if (!w.order) w.order = ++order;
        }
        const auto past = [&](int event, int line, bool was) {
            if (done(event)) return true;
            const auto r = runs.find(uint16_t(event));
            return r == runs.end() ? was : int(r->second.line) > line;
        };
        // Something shuts. Outside is who was not there himself when the last of the ways it hangs on opened; who came along since then may be on either side.
        for (size_t i = 0; i < row->closing.size(); ++i) {
            const auto& c = row->closing[i];
            const bool now = past(c.event, c.line, seenShut[i]);
            if (now && !seenShut[i] && !begins) shuts(c, ms);
            seenShut[i] = now;
        }
        for (size_t i = 0; i < row->scenes.size(); ++i) {                 // the game itself puts everybody down
            const auto& c = row->scenes[i];
            const bool now = past(c.event, c.line, seenWarp[i]);
            if (now && !seenWarp[i] && !begins) {
                for (auto& [n, w] : ways) if (w.order) w.forced = false;
                arrive(marks), lastWay = ms, path.clear();
                for (auto& [id, p] : pilots) p.path.clear();
            }
            seenWarp[i] = now;
        }
        // A wall that came by itself a moment before a friend's way did, while he was not there.
        if (!shut && looseAt && ms - looseAt < kLoose) if (const auto n = newest(); n && ways[*n].when >= looseAt) gate = *n, shut = true, readyAt = 0;
        want.clear();
        for (const auto& [id, p] : pilots) if (with(p)) for (const auto& [n, e] : p.ways) {
            if (!row->isWay(n) || ways[n].done) continue;
            if (const auto o = p.old.find(n); o != p.old.end() && o->second == e.line) continue;      // still in the round that is over here
            const auto r = runs.find(n);
            const auto out = ours::leaves(row->script, n);                    // everybody leaves a zone himself: nobody is ahead by that
            const auto line = out ? std::min(e.line, out) : e.line;
            if (line != kDone && (r == runs.end() || r->second.line >= line)) continue;
            if (e.line == kDone) lastWay = ms;
            const auto same = std::find_if(want.begin(), want.end(), [&](const Want& w) { return w.event == n; });
            if (same == want.end()) want.push_back({n, line});
            else same->line = std::max(same->line, line);
        }
        if (!shut && f.at) for (auto& [n, w] : ways) if (w.away)          // he has come along by himself
            for (const auto& [id, p] : pilots) if (with(p) && beside(p, *f.at, n)) { w.away = false, w.mark = marks, next = 0; break; }
        // The same mission begun again from another checkpoint than the others': with them, once the script is as far as theirs.
        if (!shut && f.resumed && ms - since < kTogether && ms - lastWay >= kQuiet) if (const auto n = newest())
            for (const auto& [id, p] : pilots) if (with(p) && !p.waits && p.place >= 0 && p.place != f.place) { gate = *n, shut = true, readyAt = 0; break; }
        // Not in a scene, not in the middle of a boost, unless it does not end, and not while there is nobody to go to. What was found before that is out of date.
        const bool wants = shut && f.at && !f.scene && !pilots.empty();
        if (!wants) readyAt = 0;
        else if (!readyAt) readyAt = ms ? ms : 1;
    }
    [[nodiscard]] std::optional<std::vector<uint8_t>> packet() {
        const std::scoped_lock hold(lock);
        if (!own.load || time < next) return {};
        next = time + kEvery, sent = time;
        cooppartner::motion::Writer w;
        std::vector<std::pair<uint16_t, Entry>> out;                      // the ways that are through or on their way
        if (row) for (const auto& [n, x] : ways) {
            const auto r = runs.find(n);
            if (x.done || (r != runs.end() && r->second.line)) out.push_back({n, {x.done ? kDone : r->second.line, x.away || (!x.order && !x.done) ? kAway : x.mark}});
        }
        const auto n = uint8_t(std::min(out.size(), Table::kMostWays)), k = uint8_t(row ? path.size() : 0);
        w.put(kCatchUp), w.put(kVersion), w.put(++count), w.put(own.mission), w.put(own.load), w.put(mine), w.put(coming ? coming : mine), w.put(own.place);
        const bool here = row && own.at && sane(*own.at);
        w.put(uint8_t((row ? 1 : 0) | (shut ? 2 : 0) | (own.resumed ? 4 : 0) | (here ? 8 : 0) | (own.scene ? 16 : 0) | (how == Again::checkpoint ? 32 : 0) | (led ? 64 : 0))), w.put(n), w.put(k), w.put(marks);
        if (here) w.put(own.at->x), w.put(own.at->y), w.put(own.at->z), w.put(uint8_t(own.ground));
        for (size_t i = 0; i < k; ++i) w.put(path[i].at.x), w.put(path[i].at.y), w.put(path[i].at.z), w.put(uint8_t(path[i].ground));
        for (size_t i = 0; i < n; ++i) w.put(out[i].first), w.put(out[i].second.line), w.put(out[i].second.mark);      // mark: how far he was on his path then
        return w.bytes;
    }
    // False: not one of these.
    bool hear(uint64_t id, std::span<const uint8_t> bytes) {
        cooppartner::motion::Reader r(bytes);
        uint8_t kind{}, version{}, flags{}, n{}, k{};
        uint32_t c{};
        Pilot p;
        if (!r.get(kind) || kind != kCatchUp || !r.get(version) || version != kVersion || !r.get(c) || !r.get(p.mission) || !r.get(p.load) || !r.get(p.round) || !r.get(p.call) ||
            !r.get(p.place) || !r.get(flags) || flags > 127 || p.round < 0 || p.call < p.round || p.call > kMostRounds || !r.get(n) || n > Table::kMostWays || !r.get(k) || k > kMarks || !r.get(p.marks) || !p.load || p.marks < k) return false;
        if (flags & 8) {
            Mark m;
            uint8_t g{};
            if (!r.get(m.at.x) || !r.get(m.at.y) || !r.get(m.at.z) || !r.get(g) || g > 1 || !sane(m.at)) return false;
            m.ground = g != 0, p.now = m;
        }
        std::vector<Mark> path_;
        for (uint8_t i = 0; i < k; ++i) {
            Mark m;
            uint8_t g{};
            if (!r.get(m.at.x) || !r.get(m.at.y) || !r.get(m.at.z) || !r.get(g) || g > 1 || !sane(m.at)) return false;
            m.ground = g != 0, m.index = p.marks - k + 1 + i;
            path_.push_back(m);
        }
        for (uint8_t i = 0; i < n; ++i) {
            uint16_t x{};
            Entry e;
            if (!r.get(x) || !r.get(e.line) || !r.get(e.mark) || x >= 5000 || (e.mark > p.marks + 1 && e.mark != kAway) || (!p.ways.empty() && x <= p.ways.rbegin()->first)) return false;
            p.ways.emplace_hint(p.ways.end(), x, e);
        }
        if (!r.empty()) return false;
        p.running = flags & 1, p.waits = flags & 2, p.resumed = flags & 4, p.scene = flags & 16, p.kept = flags & 32, p.led = flags & 64, p.count = c;
        const std::scoped_lock hold(lock);
        auto [at, fresh] = pilots.try_emplace(id);
        auto& was = at->second;
        if (!fresh && int32_t(c - was.count) <= 0 && time - was.heard < kFresh) return true;   // overtaken on the way, or twice; later he has started the game anew
        const bool same = !fresh && was.mission == p.mission && was.load == p.load && was.running == p.running;
        p.first = !fresh && was.mission == p.mission && was.first ? was.first : p.call;
        p.heard = time;
        if (same) {
            p.path = std::move(was.path);
            for (const auto& [n, line] : was.old) if (const auto e = p.ways.find(n); e != p.ways.end() && e->second.line == line) p.old.emplace(n, line);
        }
        for (const auto& m : path_) if (p.path.empty() || int32_t(m.index - p.path.back().index) > 0) p.path.push_back(m);
        if (p.path.size() > kPath) p.path.erase(p.path.begin(), p.path.end() - kPath);
        was = std::move(p);
        return true;
    }
    template<class Ids> void keep(const Ids& all) {
        const std::scoped_lock hold(lock);
        // Who has just left still shows the way inside to one who was shut out.
        std::erase_if(pilots, [&](const auto& p) { return std::find(all.begin(), all.end(), p.first) == all.end() && !(shut && time - p.second.heard < kFresh); });
    }
    // The own events in which a friend is further, and how far. For the game's thread, every frame.
    [[nodiscard]] std::pair<int, std::vector<Want>> wanted() const { const std::scoped_lock hold(lock); return {row ? int(row->script) : 0, want}; }
    // The own events that are not to find yet that he has left the zone. He never was in there, but a friend is, and what hangs on it
    // (it is on as long as somebody is in there) would come and go within a frame.
    [[nodiscard]] std::vector<uint16_t> stays() const {
        const std::scoped_lock hold(lock);
        std::vector<uint16_t> all;
        if (row) for (const auto& [n, w] : ways) if (const auto out = ours::leaves(row->script, n); out && w.forced && !w.done) {
            const auto stands = [&, n = n](const auto& p) {
                const auto e = p.second.ways.find(n);
                return with(p.second) && e != p.second.ways.end() && e->second.line == out && e->second.mark != kAway;
            };
            if (time - w.when < kStay || std::any_of(pilots.begin(), pilots.end(), stands)) all.push_back(n);
        }
        return all;
    }
    // What way n asked of the player at this line was taken as met: the pilot was not there.
    void forced(int n, int line) {
        const std::scoped_lock hold(lock);
        if (!row || !row->isWay(n)) return;
        auto& w = ways[uint16_t(n)];
        if (w.done || (w.forced && w.at == line)) return;
        w.forced = w.away = true, w.at = line, w.mark = kAway, w.order = ++order, w.when = time, lastWay = time;
    }
    // Which events to look at, for running(): the table does not change.
    [[nodiscard]] const Row* watched() const { const std::scoped_lock hold(lock); return time - since < kFade ? nullptr : row; }
    // The events of the table that run now. One that has gone on from where it waited for the player, and nobody met it for him: he was there.
    void running(const Row* of, std::span<const Now> all) {
        const std::scoped_lock hold(lock);
        if (!row || of != row || time - since < kFade) return;
        for (auto r = runs.begin(); r != runs.end();) if (std::none_of(all.begin(), all.end(), [&](const Now& n) { return n.event == r->first; })) {
            if (row->isWay(r->first)) ways[r->first].at = -1, over(r->first);  // the next one of that number begins anew
            r = runs.erase(r);
        } else ++r;
        for (const auto& n : all) {
            auto& r = runs[n.event];
            if (n.line != r.line && row->isWay(n.event)) {
                auto& w = ways[n.event];
                if (n.line < r.line && w.at > int(n.line)) w.at = -1;           // begun again: that was the round before
                if (n.line < r.line) over(n.event);
                // Two in a row may have been met for him since the last look.
                const auto out = ours::leaves(row->script, n.event);            // who was never in there has left it, too
                if (r.asks && n.line > r.line && !w.done && !(w.forced && w.at >= int(r.line)) && !(out && r.line >= out)) w.forced = w.away = false, w.mark = marks, w.order = ++order;
                next = std::min(next, sent + kSoon);
            }
            r = {n.line, n.asks};
        }
    }
    // Whether the own AC is to be set down inside now, and the places for it: for isInside() and choose() (coop_catch_up_place.hpp).
    [[nodiscard]] Need need() const {
        const std::scoped_lock hold(lock);
        Need n;
        if (!readyAt || !own.at || (own.boost && time - readyAt < kBoost)) return n;
        n.asked = true, n.down = own.down, n.own = *own.at;
        n.patience = time - readyAt >= room::kLate ? 2 : time - readyAt >= room::kPatience ? 1 : 0;
        // Several are shut out at the same moment, and none knows yet where the others go: by turns, the lowest number first. The next one sees where
        // he came down. Who does not come in for a while only has a place left free.
        bool first = false;
        for (const auto& [id, p] : pilots) if (with(p) && id < own.self) n.before += p.waits, first |= p.waits || inside(p, gate) == kAway;
        if (first && time - readyAt < kTurn) return {};
        places(n);
        return n;
    }
    // He was set down there, or he was inside already.
    void settled(const std::optional<Move>& to) {
        const std::scoped_lock hold(lock);
        if (shut) arrive(to && own.at && apart(*own.at, to->at) >= kStep ? marks + 1 : marks);       // the first mark he makes there
    }
    // A friend has begun the mission again, and this PC has not yet: until begun(). Only in the world the try before ran in, or was lost in:
    // in the next one, which comes up before its script says that it runs, the own new try is on its way already.
    [[nodiscard]] Again again() const { const std::scoped_lock hold(lock); return own.loading || own.load != ran || coming ? Again::no : restart; }
    // The game does it now.
    void begun() {
        const std::scoped_lock hold(lock);
        ++alone;
        if (!coming && asked > mine) leave(asked, restart != Again::no ? restart : how), led = askedLed;      // else the picture's thread has seen it sooner
    }
    // Which try of the squad the world `load` is: the same number on all PCs that play the same one. 0: not known (yet), or no mission.
    // It may still change in the same world, for one who came later and only then hears of the others.
    [[nodiscard]] int32_t round(uint32_t load) const { const std::scoped_lock hold(lock); return load && load == counted ? mine : 0; }
    [[nodiscard]] bool isBehind() const { const std::scoped_lock hold(lock); return newest().has_value(); }
    [[nodiscard]] size_t doneHere() const { const std::scoped_lock hold(lock); return size_t(std::count_if(ways.begin(), ways.end(), [](const auto& w) { return w.second.done; })); }
private:
    struct Mark { Vec3 at; bool ground{}; uint32_t index{}; };
    struct Entry { uint16_t line{}; uint32_t mark{kAway}; };                  // a friend's way: how far; his newest mark when he went through, kAway: he did not
    struct Run { uint16_t line{}; bool asks{}; };
    struct Way {
        bool done{}, forced{}, away{};                                        // through; the last thing it asked was taken as met; and he has not come along yet
        int at{-1};                                                           // the line of that
        uint32_t mark{kAway}, order{};                                        // the own newest mark then; the how manyeth it was, 0: before this world
        uint64_t when{};                                                      // taken as met
    };
    struct Pilot {
        int32_t mission{}, place{-1};
        int32_t round{}, call{}, first{};                                     // of his world; of the one he is on his way to, else the same; the first one heard of him
        uint32_t load{}, count{}, marks{};
        bool running{}, waits{}, resumed{}, scene{}, kept{}, led{};           // waits: is to be set down himself; kept: `call` is from the checkpoint; led: the host has chosen it
        uint64_t heard{};
        std::optional<Mark> now;                                              // where he is
        std::vector<Mark> path;
        std::map<uint16_t, Entry> ways;
        std::map<uint16_t, uint16_t> old;                                     // how far he was in an event when it was over here, or began again here
    };
    // In the same try of the same mission. After a retry the lists say again what is done from there; until both PCs are there,
    // the numbers differ.
    bool with(const Pilot& p) const noexcept { return p.running && p.mission == own.mission && time - p.heard < kFresh && mine && p.round == mine; }
    void leave(int32_t to, Again from) noexcept { coming = to, how = from, left = own.load, leftAt = time, met = true, restart = Again::no, next = 0; }
    // Which try this is, and whether a friend has begun another one. `own` is still what the look before has seen.
    void rounds(const Facts& f, uint64_t ms) {
        if (f.mission != own.mission) mine = coming = asked = most = 0, counted = left = 0, alone = 0, met = led = askedLed = false, how = restart = Again::no;
        for (const auto& [id, p] : pilots) if (p.mission == f.mission) most = std::max(most, p.call);
        // Asked for by the pilot himself, or by begun() a moment before. Two at the same moment say the same number: it is made up when the old world is left.
        if (f.asks != Again::no && own.asks == Again::no && mine && !coming && f.load == counted) {
            const bool his = restart == Again::no;
            leave(his ? std::max(mine, most) + 1 : asked, f.asks);
            left = f.load, led = his ? f.leads : askedLed;
            if (his) alone = 0;
        }
        if (coming && f.load == left && f.running && !f.loading && ms - leftAt >= kGoes) coming = 0, next = 0;
        // The script's "begun" goes and comes once more in the old world before that is gone: only another world counts.
        if (f.running && f.load != counted) {
            if (coming && f.load != left) mine = coming, coming = 0;
            else if (!mine) mine = 1, how = f.resumed ? Again::checkpoint : Again::beginning;
            counted = f.load, next = 0;
        }
        most = std::max(most, std::max(mine, coming));
        if (f.lost) alone = 0;
        restart = Again::no;
        if (!mine || coming || f.won || f.loading || f.load != counted) return;
        const Pilot* top{};
        for (const auto& [id, p] : pilots) if (p.mission == f.mission && ms - p.heard < kFresh) {
            if (f.running && p.round == mine && p.call == mine) met = true;
            if (p.call > mine && (!top || p.call > top->call || (p.call == top->call && p.led && !top->led))) top = &p;
        }
        if (!top) return;
        const auto from = top->kept ? Again::checkpoint : Again::beginning;
        // Who has just come, who hears of him for the first time, and who has done so a moment ago and nothing has come of it yet: he is at the
        // beginning, too, or the catching up brings him along. Else this PC goes there as well.
        if (f.lost || (met && top->call > top->first && (top->led || !alone))) restart = from, asked = top->call, askedLed = top->led;
        else if (f.running) mine = top->call, how = from, met = true, led = top->led, next = 0;
    }
    // From which mark on he was through that way himself; kAway: his script is, but he was not there.
    static uint32_t inside(const Pilot& p, uint16_t way) noexcept { const auto g = p.ways.find(way); return g == p.ways.end() ? kAway : g->second.mark; }
    // The mark he had made last when the way opened is up to a step before the place itself: it may be outside.
    static bool from(const Mark& m, uint32_t index) noexcept { return index != kAway && int32_t(m.index - index) > 0; }
    // The way he was not there for that opened last.
    std::optional<uint16_t> newest() const {
        const std::pair<const uint16_t, Way>* best{};
        for (const auto& w : ways) if (w.second.away && (!best || w.second.order > best->second.order)) best = &w;
        return best ? std::optional(best->first) : std::nullopt;
    }
    // An event that is over here, or begins again: a friend who is slower is still in the same round of it, and that is no way he is ahead by.
    void over(uint16_t n) { for (auto& [id, p] : pilots) if (const auto e = p.ways.find(n); e != p.ways.end() && e->second.line != kDone) p.old[n] = e->second.line; }
    void arrive(uint32_t mark) { for (auto& [n, w] : ways) if (w.away) w.away = false, w.mark = mark; next = 0, readyAt = 0, shut = false; }
    void shuts(const Shut& c, uint64_t ms) {
        std::optional<uint16_t> last;
        for (const auto n : c.gates) if (const auto& w = ways[n]; w.order && (!last || w.order > ways[*last].order)) last = n;
        if (c.gates.empty()) looseAt = ms - since >= kBegun ? ms : 0, last = newest();
        if (!last || !ways[*last].forced) return;                             // he went through it himself
        if (!shut || ways[*last].order >= ways[gate].order) gate = *last;
        shut = true, readyAt = 0;
    }
    // On the path of one who is through, or beside him, and not on the part of it that lies before.
    static bool beside(const Pilot& p, const Vec3& at, uint16_t way) noexcept {
        const auto g = inside(p, way);
        const Mark* close{};
        for (const auto& m : p.path) if (!close || apart(m.at, at) < apart(close->at, at)) close = &m;
        if (g != kAway && p.now && (!close || apart(p.now->at, at) < apart(close->at, at))) return apart(p.now->at, at) < kReached;
        return close && from(*close, g) && apart(close->at, at) < kReached;
    }
    // The newest steps inside first, then right beside a friend, then what they flew over; the friend's own way on is the heading.
    // The same order on every PC, so that several who are behind do not come down on each other.
    void places(Need& n) const {
        std::vector<Spot> flown;
        for (const auto& [id, p] : pilots) {
            if (!with(p) || p.scene) continue;                                // one in a scene is about to be somewhere else
            const auto g = inside(p, gate);
            if (g == kAway) continue;                                         // not one who was outside himself then
            const auto& w = p.path;
            size_t looks = 0;
            const auto heading = [&](const Vec3& a, const Vec3& b, Spot& s) { const float dx = b.x - a.x, dz = b.z - a.z, d = std::hypot(dx, dz); s.yaw = std::atan2(dx, dz), s.turn = d > 1 && d < 100; };
            for (size_t i = w.size(); i-- > 0;) {
                if (!from(w[i], g)) { if (w[i].index != g) n.outside.push_back(w[i].at); continue; }
                n.inside.push_back(w[i].at);
                Spot s{w[i].ground ? Spot::Kind::walked : Spot::Kind::flown, w[i].at};
                heading(i + 1 < w.size() ? w[i].at : i ? w[i - 1].at : w[i].at, i + 1 < w.size() ? w[i + 1].at : w[i].at, s);
                s.next = i + 1 < w.size() ? w[i + 1].at : p.now ? p.now->at : w[i].at, s.to = id;
                if (free(s.at, n.patience) && looks++ < room::kLooks) (w[i].ground ? n.spots : flown).push_back(s);
            }
            if (!p.now) continue;
            n.inside.push_back(p.now->at);
            Spot s{Spot::Kind::beside, p.now->at};
            if (!w.empty()) heading(w.size() > 1 && apart(w.back().at, p.now->at) < 2 ? w[w.size() - 2].at : w.back().at, p.now->at, s);
            s.next = p.now->at, s.to = id;
            for (int k = 0; k < 8; ++k) {                                     // behind him first
                const float a = (s.turn ? s.yaw : 0) + 3.14159265f + float(k % 2 ? -(k + 1) / 2 : k / 2) * .78539816f;
                s.at = {p.now->at.x + room::kBeside * std::sin(a), p.now->at.y, p.now->at.z + room::kBeside * std::cos(a)};
                if (free(s.at, n.patience)) flown.push_back(s);
            }
        }
        std::stable_partition(flown.begin(), flown.end(), [](const Spot& s) { return s.kind == Spot::Kind::beside; });
        n.spots.insert(n.spots.end(), flown.begin(), flown.end());
    }
    bool free(const Vec3& at, int patience) const noexcept {
        return std::none_of(pilots.begin(), pilots.end(), [&](const auto& p) {
            const auto here = p.second.now ? &p.second.now->at : p.second.path.empty() ? nullptr : &p.second.path.back().at;
            return with(p.second) && here && apart(*here, at) < room::kApart[patience];
        });
    }
    mutable std::mutex lock;
    Facts own;
    const Row* row{};
    const Table* table{};
    std::map<uint16_t, Way> ways;                                             // of this mission's script
    std::map<uint16_t, Run> runs;                                             // the events of the table that run
    std::vector<bool> seenShut, seenWarp;                                     // as in the row
    std::vector<Want> want;
    std::vector<Mark> path;
    std::map<uint64_t, Pilot> pilots;
    Again restart{};
    int32_t mine{}, coming{}, asked{}, most{};                                // the try of the own world; of the next one, 0 none on its way; the friend's to begin again for; the highest heard of
    uint32_t counted{}, left{};                                               // the world `mine` is of; the one that is being left
    uint64_t leftAt{};
    unsigned alone{};                                                         // restarts for friends since the mission went on, was lost, or the pilot asked himself
    bool met{};                                                               // has been in one try with a friend
    bool led{}, askedLed{};                                                   // `coming`, or else `mine`, and `asked`: chosen by the host's pilot himself
    Again how{};                                                              // from where `coming`, or else `mine`, began
    uint32_t count{}, marks{}, order{}, ran{};                                // ran: the world the mission ran in last
    uint64_t time{}, next{}, sent{}, since{}, lastWay{}, readyAt{}, looseAt{};   // readyAt: since when he may be set down, 0 no
    uint16_t gate{};
    bool shut{};                                                              // he is to be set down inside, or is there already: behind `gate`
};
}  // namespace ac6::catchup
