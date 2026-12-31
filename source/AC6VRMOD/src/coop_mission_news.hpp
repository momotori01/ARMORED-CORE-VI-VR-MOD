#pragma once
// How far the mission is on every PC of the squad. Every PC plays the mission with its own script (coop_foes_shared.hpp
// keeps the enemies the same); what the others have to know is how it ended and that a boss fight began.
// docs/coop_game_link.md chapter 5.
//
//   MissionNews    what a PC tells, twice a second and at every change: not events but how things stand, so a lost packet
//                  costs nothing. Pure: the numbers come from mission_progress.hpp.
//   MissionFinish  won by one is won by all. The own script gets a while to see it by itself, then the flag every
//                  mission's script asks for is set, and the game ends the mission as won in its own way.
//
// All on one thread, but hear() may be called on another.
#include "coop_partner_stream.hpp"
#include "mission_progress.hpp"
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

namespace ac6::coopnews {
inline constexpr uint8_t kNews = 0x54, kVersion = 1;           // the first byte; 0x51 to 0x53 belong to the enemies
inline constexpr uint8_t kPast = 0x5D;                         // the answer to a friend who still flies the mission that was won here
using progress::Outcome;
struct Facts {
    int32_t mission{};
    uint32_t load{};                                           // of that PC; changes with every load
    bool running{};
    Outcome outcome{};
    std::array<int32_t, 3> bosses{-1, -1, -1};                 // the names on the gauges, -1 none
    bool operator==(const Facts&) const = default;
    [[nodiscard]] static Facts of(const progress::State& s) {
        // The outcome of a mission stays in State until the next one has begun: here it goes with the mission's body.
        const auto outcome = s.running || s.outcome == Outcome::abandoned ? s.outcome : Outcome::open;
        return {s.mission, s.load, s.running, outcome, {s.bosses[0].name, s.bosses[1].name, s.bosses[2].name}};
    }
    [[nodiscard]] bool fights(int32_t name) const noexcept { return std::find(bosses.begin(), bosses.end(), name) != bosses.end(); }
};
struct Word {
    enum class What : uint8_t { boss, succeeded, failed, abandoned, again };
    uint64_t pilot{};
    What what{};
    int32_t number{};                                          // boss: its name; the others: the mission
    bool operator==(const Word&) const = default;
};
[[nodiscard]] constexpr const char* name(Word::What w) noexcept {
    switch (w) {
    case Word::What::boss: return "boss";           case Word::What::succeeded: return "succeeded";
    case Word::What::failed: return "failed";       case Word::What::abandoned: return "abandoned";
    default: return "again";
    }
}

// The only missions that go on into another one without the garage: one sortie, two missions.
[[nodiscard]] constexpr bool goesOn(int32_t from, int32_t to) noexcept { return to == 4200 && (from == 4030 || from == 4035); }

class MissionNews {
public:
    static constexpr uint64_t kEvery = 500;                    // ms
    static constexpr uint64_t kOwnWay = 5000, kOld = 120000;   // ms after a friend has won: the own script first; then never mind
    // Every frame, with how things stand here.
    void step(const Facts& now, uint64_t ms) {
        const std::scoped_lock hold(lock);
        if (now.mission != own.mission) {
            // On the same sortie: who was faster may have won that one already.
            const bool on = goesOn(own.mission, now.mission);
            if (!on) since = ms;
            // Out on the next sortie: who flies that mission now is not behind on the last one, also if it is the same mission.
            if (!on && now.mission != progress::garage) past = {};
            for (auto& [id, p] : pilots) {
                const bool ahead = on && p.facts.mission == now.mission && p.facts.outcome == Outcome::succeeded && p.told >= since;
                p.forgetWin();
                if (!ahead) continue;
                p.wonAt = ms;
                p.wins = true;
                if (words.size() < 64) words.push_back({id, Word::What::succeeded, now.mission});
            }
        }
        if (now.outcome == Outcome::succeeded && now.mission != progress::garage && past.load != now.load) past = {now.mission, now.load, ms};
        if ((now.running && now.load != past.load) || ms - past.at >= kOld) past = {};      // the next one is flown here
        if (now != own) { own = now; ++count; next = 0; }
        time = ms;
    }
    // For all the others, when it is time for one.
    [[nodiscard]] std::optional<std::vector<uint8_t>> packet() {
        const std::scoped_lock hold(lock);
        if (!own.load || time < next) return {};
        next = time + kEvery;
        cooppartner::motion::Writer w;
        w.put(kNews);
        w.put(kVersion);
        w.put(count);
        w.put(own.mission);
        w.put(own.load);
        w.put(uint8_t(own.running));
        w.put(uint8_t(own.outcome));
        for (const auto b : own.bosses) w.put(b);
        return w.bytes;
    }
    // To whom, and what: the friends whose news say that they still fly the mission that is won here, and over. They heard
    // nothing of it while their line was dead, and this PC is not in that mission any more.
    [[nodiscard]] std::vector<std::pair<uint64_t, std::vector<uint8_t>>> answers() {
        const std::scoped_lock hold(lock);
        std::vector<std::pair<uint64_t, std::vector<uint8_t>>> out;
        for (const auto id : std::exchange(behind, {})) {
            if (!past.load) break;
            cooppartner::motion::Writer w;
            w.put(kPast);
            w.put(kVersion);
            w.put(past.mission);
            w.put(past.load);
            w.put(uint32_t(time - past.at));
            out.push_back({id, w.bytes});
        }
        return out;
    }
    // A packet that `id` sent, over a connection that proves it. False: not one of these.
    bool hear(uint64_t id, std::span<const uint8_t> bytes) {
        if (!bytes.empty() && bytes[0] == kPast) return hearPast(id, bytes);
        cooppartner::motion::Reader r(bytes);
        uint8_t kind{}, version{}, running{}, outcome{};
        uint32_t n{};
        Facts f;
        if (!r.get(kind) || kind != kNews || !r.get(version) || version != kVersion || !r.get(n) || !r.get(f.mission) || !r.get(f.load) ||
            !r.get(running) || running > 1 || !r.get(outcome) || outcome > uint8_t(Outcome::abandoned)) return false;
        for (auto& b : f.bosses) if (!r.get(b) || b < -1) return false;
        if (!r.empty() || !f.load) return false;
        f.running = running != 0;
        f.outcome = Outcome(outcome);
        const std::scoped_lock hold(lock);
        auto [at, fresh] = pilots.try_emplace(id);
        auto& p = at->second;
        if (!fresh && int32_t(n - p.count) < 0) return true;   // overtaken on the way
        const auto was = std::exchange(p.facts, f);
        p.count = n;
        p.told = time;
        // As long as the own mission stands as won, the own news say it.
        if (past.load && f.running && f.outcome == Outcome::open && f.mission == past.mission && (!own.running || own.load != past.load) &&
            std::find(behind.begin(), behind.end(), id) == behind.end()) behind.push_back(id);
        const bool here = own.running && f.mission == own.mission;
        const bool same = f.mission == own.mission;            // also while it loads here
        const auto say = [&](Word::What w, int32_t number) { if (words.size() < 64) words.push_back({id, w, number}); };
        if (here) for (const auto b : f.bosses) if (b > 0 && (fresh || !was.fights(b)) && !own.fights(b)) say(Word::What::boss, b);
        if (f.outcome == Outcome::succeeded) {
            if (f.load != p.won) {                             // each win counts once, and only for who is in that mission
                p.won = f.load;
                if (same) { p.wonAt = time; p.wins = true; say(Word::What::succeeded, f.mission); }
            }
        } else if (here && f.outcome == Outcome::failed && (fresh || was.outcome != f.outcome || was.load != f.load)) say(Word::What::failed, f.mission);
        if (f.outcome == Outcome::abandoned && !fresh && was.outcome != f.outcome && own.running && was.mission == own.mission) say(Word::What::abandoned, was.mission);
        if (here && !fresh && was.mission == f.mission && was.load != f.load) say(Word::What::again, f.mission);
        return true;
    }
    void forget(uint64_t id) { const std::scoped_lock hold(lock); pilots.erase(id); }
    // Of those who are no longer in the squad.
    template<class Ids> void keep(const Ids& all) {
        const std::scoped_lock hold(lock);
        // Who has won this mission and is gone since has won it for all the same.
        std::erase_if(pilots, [&](const auto& p) { return !p.second.wins && std::find(all.begin(), all.end(), p.first) == all.end(); });
    }
    // What the friends' news said since the last call.
    [[nodiscard]] std::vector<Word> said() { const std::scoped_lock hold(lock); return std::exchange(words, {}); }
    // A friend has won the mission this PC is still in, and the own script did not see it by itself.
    [[nodiscard]] bool won() const {
        const std::scoped_lock hold(lock);
        return own.running && own.outcome == Outcome::open &&
               std::any_of(pilots.begin(), pilots.end(), [&](const auto& p) { return p.second.wins && time - p.second.wonAt >= kOwnWay && time - p.second.wonAt < kOld; });
    }
    // The same from the first moment on, however it is here, and however long this PC needs for it by itself.
    [[nodiscard]] bool ended() const {
        const std::scoped_lock hold(lock);
        return std::any_of(pilots.begin(), pilots.end(), [](const auto& p) { return p.second.wins; });
    }
    // The same of one friend.
    [[nodiscard]] bool wonBy(uint64_t id) const {
        const std::scoped_lock hold(lock);
        const auto at = pilots.find(id);
        return at != pilots.end() && at->second.wins;
    }
    [[nodiscard]] std::optional<Facts> of(uint64_t id) const {
        const std::scoped_lock hold(lock);
        const auto at = pilots.find(id);
        return at == pilots.end() ? std::nullopt : std::optional(at->second.facts);
    }
    // Of a friend whose news say that it flies the own mission, and that it is open there: ms since the last of them came.
    // They go on in a film and in a menu, where nothing else is heard of it.
    [[nodiscard]] std::optional<uint64_t> aloft(uint64_t id) const {
        const std::scoped_lock hold(lock);
        const auto at = pilots.find(id);
        if (at == pilots.end() || !own.running) return {};
        const auto& p = at->second;
        if (!p.facts.running || p.facts.mission != own.mission || p.facts.outcome != Outcome::open) return {};
        return time - std::min(time, p.told);
    }
    // Its news say that it has lost or given up the own mission, or is in its garage, and it has not won: no help comes from there.
    [[nodiscard]] bool home(uint64_t id) const {
        const std::scoped_lock hold(lock);
        const auto at = pilots.find(id);
        if (at == pilots.end() || !own.running || own.mission == progress::garage) return false;
        const auto& p = at->second;
        return !p.wins && (p.facts.mission == progress::garage || p.facts.outcome == Outcome::failed || p.facts.outcome == Outcome::abandoned);
    }
private:
    struct Past { int32_t mission{}; uint32_t load{}; uint64_t at{}; };
    bool hearPast(uint64_t id, std::span<const uint8_t> bytes) {
        cooppartner::motion::Reader r(bytes);
        uint8_t kind{}, version{};
        int32_t mission{};
        uint32_t load{}, ago{};
        if (!r.get(kind) || !r.get(version) || version != kVersion || !r.get(mission) || !r.get(load) || !r.get(ago) || !r.empty() || !load) return false;
        const std::scoped_lock hold(lock);
        // Not a win from before this PC went out to that mission.
        if (mission != own.mission || own.mission == progress::garage || time - since < ago) return true;
        auto& p = pilots[id];
        if (p.wins) return true;                               // heard before in another mission, where it did not count: it does now
        p.won = load;
        p.wonAt = time;
        p.wins = true;
        if (words.size() < 64) words.push_back({id, Word::What::succeeded, mission});
        return true;
    }
    struct Pilot {
        Facts facts;
        uint32_t count{}, won{};                               // won: the load of the last win
        uint64_t wonAt{}, told{};                              // told: the last news of it
        bool wins{};
        void forgetWin() noexcept { wins = false; if (facts.outcome == Outcome::succeeded) won = facts.load; }
    };
    mutable std::mutex lock;
    Facts own;
    std::map<uint64_t, Pilot> pilots;
    std::vector<Word> words;
    std::vector<uint64_t> behind;                              // who is to be answered
    Past past;                                                 // the last mission won here, load 0: none
    uint32_t count{};
    uint64_t next{}, time{}, since{};                          // since: when this PC went out to this mission, or to the one before it that goes on into it
};

// One event flag, as the game's own writer 0x140B08500 does it: one bit of a heap object. False: not there, or not taken.
[[nodiscard]] inline bool putFlag(const mem::Memory& m, uint32_t id, bool on) noexcept {
    const auto f = progress::Flags::open(m);
    const auto at = f ? f->group(m, id / f->per) : 0;
    const auto manager = mem::ptr(m, m.base() + progress::rva::EventFlagMan);
    const auto byte = at + id % 1000 / 8;
    const uint8_t bit = uint8_t(0x80u >> (id % 1000 & 7));
    uint8_t was{}, is{}, changed{};
    if (!at || !mem::get(m, byte, was) || !mem::get(m, manager + 0x60, changed) || changed > 1) return false;
    const uint8_t want = on ? was | bit : was & uint8_t(~bit);
    if (want == was) return true;
    if (!mem::put(m, byte, want) || !mem::get(m, byte, is) || is != want) return false;
    (void)mem::put(m, manager + 0x60, uint8_t(1));             // "a flag has changed"
    return true;
}

// What a script still waits for once its mission is over (machine 7021): one of its own events, most of them the end of the
// last enemy. For who is far behind that event has not even begun, and the script would stand there for good, the mission
// over and never ended (2030, 12-24). One row for every place that waits: of these events one has to be done.
// By the numbers of the scripts. Not here: 150 and 460, where it is the turn of the story (coop_story.hpp).
struct Last {
    int script{};
    std::array<int16_t, 3> events{};                           // 0 = none
};
inline constexpr std::array<Last, 23> kLast{{
    {100, {2820}}, {180, {2220, 2221, 2222}}, {250, {2753}}, {260, {2904}}, {370, {2218, 2613}}, {390, {2010, 2006}},
    {470, {2390, 2391, 2392}}, {470, {2360}}, {530, {2735}}, {640, {2224}}, {680, {2973}}, {680, {2975}}, {680, {2010}},
    {750, {2708}}, {760, {2350}}, {760, {2330}}, {780, {2860}}, {780, {2861}}, {780, {2032}},
    {810, {3500, 3501, 3502}}, {810, {2910}}, {890, {2891}}, {1020, {2530, 2531}},
}};
// The own machine is there and not destroyed (who lies in standby has 1 AP).
[[nodiscard]] inline bool ownUp(const mem::Memory& m) noexcept {
    int32_t ap{};
    const auto data = mem::module(m, mem::localPlayer(m), mem::off::Mod_Data);
    return data && mem::get(m, data + 0x278, ap) && ap > 0;
}
// The first of a row is put as done where none of them is.
inline void putLast(const mem::Memory& m, int script) noexcept {
    std::optional<progress::Flags> f;
    for (const auto& row : kLast) {
        if (row.script != script || (!f && !(f = progress::Flags::open(m)))) continue;
        if (std::none_of(row.events.begin(), row.events.end(), [&](int e) { return e && f->get(m, progress::flagOf(script, e)).value_or(false); }))
            (void)putFlag(m, progress::flagOf(script, row.events[0]), true);
    }
}

// Flag 5051. The script of every mission (all 60, AC TEST too; talk/m01_XX_YY_00, machine 0x7FFFFFFA) waits for its own
// end and for this flag, which nothing in the game sets. Once it has seen the flag it does not look at it again. The next
// mission's script does, as soon as it starts, and only the garage's takes the flag away: two missions follow each other
// without the garage (4030, 4200), and after "again" there is none either. So the flag is on for the moment only that the
// script needs.
class MissionFinish {
public:
    static constexpr uint32_t kFlag = 5051;
    // ms from the flag to the end. The script takes the flag at once, but the end waits for what is still to be said:
    // 2.2 s in AC TEST, 11.6 s in mission 7970.
    static constexpr uint64_t kPatience = 60000;
    static constexpr uint64_t kOwnEnd = 5000;                  // ms that an own script has for its last event, once it is over
    // The same when it was over by itself before a friend's win was heard of. It may be over as lost, too, and says so within ten
    // seconds; or as won, and then its own last event is still to come: the Ice Worm's takes 17 s, and came never on two of
    // three PCs (BACKLOG 231). After this time it is neither.
    static constexpr uint64_t kOwnLate = 25000;
    enum class State : uint8_t { idle, set, ended, refused, own };
    // own: a mission whose script keeps a turn of the story in the save, and it is not known here yet which one the host
    // has taken (coop_story.hpp). The own script goes on; asked again in every frame.
    // Every frame. `won`: MissionNews::won(). `settled`: asked at that moment, the turn of the story is the host's.
    State step(const mem::Memory& m, const progress::State& s, bool won, uint64_t ms) { return step(m, s, won, ms, [] { return true; }); }
    template<class Settled> State step(const mem::Memory& m, const progress::State& s, bool won, uint64_t ms, Settled&& settled) {
        if (state == State::set) {
            if (s.outcome != Outcome::open || !s.running) state = State::ended;
            else {
                const auto f = progress::Flags::open(m);
                if (!f || !s.script || !f->get(m, progress::flagOf(s.script, progress::common::over)).value_or(false)) overAt = ms;
                else if (ms - overAt >= (early ? kOwnLate : kOwnEnd) && ownUp(m)) putLast(m, s.script);
                if (ms - since >= kPatience) state = State::refused;
            }
        }
        if (s.load != load) { load = s.load; state = State::idle; }                 // another world
        if (mine && state != State::set) mine = !put(m, false);                     // until it is off, however long that takes
        if (state == State::idle && !mine && won && s.running && s.loaded && s.outcome == Outcome::open && s.mission != progress::garage) {
            if (!settled()) return State::own;
            mine = true;                                       // also if it fails half way
            state = put(m, true) ? State::set : State::refused;
            since = overAt = ms;
            const auto f = progress::Flags::open(m);
            early = f && s.script && f->get(m, progress::flagOf(s.script, progress::common::over)).value_or(false);
        }
        return state;
    }
private:
    uint32_t load{};
    uint64_t since{}, overAt{};                                // overAt: the last moment at which it was not over yet
    State state{};
    bool early{};                                              // it was over by itself before the flag was put: as won, or as lost
    bool mine{};
    [[nodiscard]] static bool put(const mem::Memory& m, bool on) noexcept { return putFlag(m, kFlag, on); }
};
}  // namespace ac6::coopnews
