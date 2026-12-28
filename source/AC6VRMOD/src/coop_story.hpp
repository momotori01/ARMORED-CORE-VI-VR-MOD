#pragma once
// The story on every PC of the squad (docs/coop_game_link.md chapter 5, BACKLOG 59).
//
// A pilot whose own save has the mission open and not done plays it as its next one, alone or with friends: the sortie
// says so (coop_sortie_native.hpp, Choice::replay = 0), and the game's own scripts write the clear, what opens after it
// and the flags of the story. For everybody else the sortie counts as a replay, and then the game itself keeps the
// clear (0x1410D4820) and every flag of 6000 to 6999 and 8000 to 8999 (0x140AD4DD0) out of the save.
// What is left for this part is the turns: five missions decide on the way how the story goes on, two of them by a
// question to the pilot. Only the host is asked, and that answer is everybody's. Before a mission is ended for all
// (coop_mission_news.hpp) the events that the script looks at are as they are on the host's PC. A guest whose own answer
// was another than the host's keeps nothing, unless the end for all has put that right. What is decided when the mission
// is over stays, also if the host begins it again: then the host takes over the turn by which a friend has won it.
// While the host is not heard the window stays closed and the script waits; then the guest goes home (coop_home.hpp).
// A host that is home already still tells its turn to who has not heard it (late()).
//
// Nothing of the game's code is changed. All on the presenting thread.
#include "coop_mission_news.hpp"
#include "coop_sortie_native.hpp"

namespace ac6::coopstory {
inline constexpr uint8_t kTurn = 0x59, kVersion = 1;           // the first byte on the wire

struct Fork {
    int16_t mission{}, script{};
    std::array<int16_t, 3> events{};                           // of the script: done or not is what decides; 0 = none
    uint8_t first{};                                           // of these one has to be done, or nothing is decided yet
    int16_t flag{};                                            // the flag of the story that events[0] stands for, if nobody is asked
};
// From the scripts of all missions (machine 7005 of talk/m01_XX_YY_00, and the events that write a flag of the story).
inline constexpr std::array<Fork, 5> kForks{{
    {2020, 150, {2801, 2800, 0}, 3, 0},        // a question; 8101 or 8102
    {2025, 150, {2801, 2800, 0}, 3, 0},
    {2170, 460, {2923, 2927, 2928}, 3, 0},     // a question; 8103 or 8104, and it waits for ever for one of them
    {2100, 350, {2301, 0, 0}, 0, 8021},        // written by the script, after the end
    {5050, 880, {2112, 0, 0}, 0, 8020},        // written by the event itself, on the way
}};
[[nodiscard]] constexpr const Fork* fork(int mission) noexcept {
    for (const auto& f : kForks) if (f.mission == mission) return &f;
    return nullptr;
}

// The question in the middle of a mission: the script opens it (command 17), waits until it is closed, and takes the
// answer from the same place as the game's 0x140D219F0.
struct Question {
    static constexpr uint32_t kOpenKind = 0x4F3486C;           // int32: 15 from the moment it is asked until the script is through with it
    static constexpr uint32_t kMenus = 0x4E15530;              // -> +0x18: the open windows; +8 of these: what they share
    static constexpr uint32_t kAnswer = 0x1B4, kShown = 0xF4;
    uintptr_t windowsAt{}, sharedAt{};
    int32_t answer{}, shown{};                                 // answer: 1 or 2, else none yet
    [[nodiscard]] static std::optional<Question> asked(const mem::Memory& m) noexcept {
        int32_t kind{};
        if (!mem::get(m, m.base() + kOpenKind, kind) || kind != 15) return {};
        const auto menus = mem::ptr(m, m.base() + kMenus);
        const auto windows = menus ? mem::ptr(m, menus + 0x18) : 0;
        const auto shared = windows ? mem::ptr(m, windows + 8) : 0;
        Question q{windows, shared, 0, 0};
        if (!shared || !mem::get(m, windows + kAnswer, q.answer) || !mem::get(m, shared + kShown, q.shown)) return {};
        // What is there now has to look like this window's: no write into something else.
        return q.answer >= -1 && q.answer <= 2 && q.shown >= 0 && q.shown <= 0xFF ? std::optional(q) : std::nullopt;
    }
    [[nodiscard]] bool given() const noexcept { return !shown && (answer == 1 || answer == 2); }
    // The two missions' scripts note the first answer as events[1] and the second as events[0].
    [[nodiscard]] static constexpr uint8_t choice(uint8_t answer, uint8_t bits, const Fork& f) noexcept {
        return answer ? answer : !f.first ? uint8_t(0) : bits & 2 ? uint8_t(1) : bits & 1 ? uint8_t(2) : uint8_t(0);
    }
    // The answer (0: none yet), and the window closes: what the script does itself when it is through (0x140D830D0).
    bool give(const mem::Memory& m, int32_t a) const noexcept {
        return (answer == a || mem::put(m, windowsAt + kAnswer, a)) && (!shown || mem::put(m, sharedAt + kShown, int32_t{0}));
    }
};

// Is the host's last word only an old one? "Has not happened yet" is the end of it when the host has won, or is still heard. A
// host who has lost and loads the mission again may say nothing for a while: there its word stands, if its PC is on the line.
class HostLine {
public:
    static constexpr uint64_t kCut = 3000;                     // ms: its list comes several times a second
    // `lead`: the host, 0 when its lobby is gone. `quiet`: ms since its last word. `reached`: Steam still has it on the line.
    [[nodiscard]] bool cut(uint64_t lead, uint64_t quiet, bool reached, const coopnews::MissionNews& news) {
        if (lead) id = lead;
        if (news.wonBy(id)) return false;
        if (!lead || quiet < kCut) return !lead;
        const auto last = news.of(id);
        return !(reached && last && (!last->running || last->outcome == progress::Outcome::failed));   // lost, or between two worlds already
    }
private:
    uint64_t id{};
};

class Story {
public:
    static constexpr uint64_t kEvery = 500;                    // ms
    enum class Record : uint8_t { own, replay, unkept, refused };   // own: as the sortie began, and that is the next mission
    // Once a frame, before MissionFinish. `out`: on a sortie of the lobby. `leads`: this PC is its host. `won`: a friend has
    // won the mission (MissionNews::ended()). `cut`: HostLine::cut().
    void step(const mem::Memory& m, const progress::State& s, bool out, bool leads, uint64_t ms, bool won = false, bool cut = false) {
        now = ms;
        old = cut;
        if (s.loaded && s.mission == progress::garage) {
            keep(m, false);
            if (host && decided(mine)) past = mine;
            here = last = coming = 0; told = known = {}; mine = before = {}; taken = false; heard = 0;
            begin();
            host = leads;
            return;
        }
        // As the sortie began: the host's own way to Steam may break. Back from AC TEST the garage goes on being called 9100.
        host = leads || (host && (out || s.running || !s.loaded));
        if (!s.loaded) { here = 0; coming = out && s.mission > 0 ? s.mission : 0; keep(m, false); return; }   // between two worlds nothing of these is asked
        if (!s.running || !out) { here = 0; return; }
        const auto* f = fork(s.mission);
        if (last != s.mission) { last = s.mission; begin(); mine = before = past = {}; had = f && f->flag && flag(m, uint32_t(f->flag)); }
        if (here != s.mission) { here = s.mission; if (told.mission != here) told = known = {}; }
        if (s.load != load || mine.mission != here) {          // another try: a question comes again, and the last answer is none for it
            load = s.load;
            before = decided(mine) ? whole(mine) : Turn{};
            over = false;
            fixed = host && won && decided(before);            // won by a friend meanwhile: here it ends in a moment, by the turn of that try
            mine = fixed ? before : Turn{here, 0, 0};
            if (!won) { told = {}; if (f && !(bits(m, *f) & f->first)) known = {}; }
        }
        if (!f) { keep(m, false); return; }
        turn(m, *f, won);
        // What the save keeps of it is decided when the mission is over, whatever the host does after that.
        over |= s.outcome != progress::Outcome::open || flag(m, progress::flagOf(f->script, progress::common::over));
        if (!over) keep(m, differs(m, *f));
        else if (s.outcome == progress::Outcome::succeeded) agree(m, *f);
    }
    // The mission has asked, and the host has not answered yet.
    [[nodiscard]] bool waiting() const noexcept { return here && waits; }
    // Can the mission end here as it did for a friend? Not while the turn of the story is open: for the way home it is not won then.
    [[nodiscard]] bool settled() const noexcept { return host || !fork(here) || (told.mission == here && decided(told)); }
    // The host's, for all the others, when it is time for one.
    [[nodiscard]] std::optional<std::vector<uint8_t>> packet() {
        if (!here || !host || !fork(here) || (now < next && mine == sent)) return {};
        next = now + kEvery;
        sent = mine;
        return pack(mine);
    }
    // The host's, for the friends whose news say that they still fly the mission that is won here, and over
    // (MissionNews::answers()): they may have missed it while their line was dead.
    [[nodiscard]] std::optional<std::vector<uint8_t>> late() {
        const auto& t = past.mission ? past : mine;
        return host && decided(t) ? std::optional(pack(t)) : std::nullopt;
    }
    // From the host, over a connection that proves it. False: not one of these.
    bool hear(std::span<const uint8_t> bytes) {
        cooppartner::motion::Reader r(bytes);
        uint8_t kind{}, version{};
        uint32_t n{};
        Turn t;
        if (!r.get(kind) || kind != kTurn || !r.get(version) || version != kVersion || !r.get(n) || !r.get(t.mission) || !r.get(t.bits) || !r.get(t.answer) ||
            !r.empty() || !fork(t.mission) || t.bits > 7 || t.answer > 2) return false;
        // Also while the mission loads here, for the first time or once more: the others may be through before this world stands.
        if (host || t.mission != (here ? here : last ? last : coming) || (heard && int32_t(n - heard) <= 0)) return true;   // not for now, or overtaken
        heard = n;
        told = t;
        if (decided(t)) known = t;
        return true;
    }
    // A friend has won and the own script is to follow: is the turn of the story the host's here? Puts it there.
    [[nodiscard]] bool settle(const mem::Memory& m) {
        const auto* f = fork(here);
        if (!f) return here != 0;
        if (host && !fixed) return !f->first || (bits(m, *f) & f->first);
        if (!host && (told.mission != here || !decided(told))) return false;
        const auto t = whole(host ? mine : told);
        for (size_t i = 0; i < f->events.size(); ++i)
            if (f->events[i] && !coopnews::putFlag(m, progress::flagOf(f->script, f->events[i]), t.bits >> i & 1)) return false;
        keep(m, false);                                        // the same turn now: before the script writes the clear
        return true;
    }
    // As the sortie began.
    [[nodiscard]] bool leads() const noexcept { return host; }
    // What the save will keep of the sortie this PC is on, for the log.
    [[nodiscard]] Record record(const mem::Memory& m) const noexcept {
        const auto r = replay(m);
        return taken ? Record::unkept : r == 0 ? Record::own : r == 1 ? Record::replay : Record::refused;
    }
    unsigned answered{};                                       // how often the host's answer was put in
private:
    struct Turn {
        int32_t mission{};
        uint8_t bits{}, answer{};
        bool operator==(const Turn&) const = default;
    };
    // Is it known by this which turn the story takes?
    [[nodiscard]] static bool decided(const Turn& t) noexcept { const auto* f = fork(t.mission); return f && (!f->first || t.answer || (t.bits & f->first)); }
    // With the event that the answer leads to, when the script has not noted it yet.
    [[nodiscard]] static Turn whole(Turn t) noexcept {
        if (const auto* f = fork(t.mission); f && f->first && t.answer && !(t.bits & f->first)) t.bits |= t.answer == 1 ? 2 : 1;
        return t;
    }
    [[nodiscard]] std::vector<uint8_t> pack(const Turn& t) {
        cooppartner::motion::Writer w;
        w.put(kTurn); w.put(kVersion); w.put(++count); w.put(int32_t(t.mission)); w.put(t.bits); w.put(t.answer);
        return w.bytes;
    }
    [[nodiscard]] static bool flag(const mem::Memory& m, uint32_t id) noexcept {
        const auto flags = progress::Flags::open(m);
        return flags && flags->get(m, id).value_or(false);
    }
    [[nodiscard]] static uint8_t bits(const mem::Memory& m, const Fork& f) noexcept {
        const auto flags = progress::Flags::open(m);
        uint8_t b{};
        if (flags) for (size_t i = 0; i < f.events.size(); ++i) if (f.events[i] && flags->get(m, progress::flagOf(f.script, f.events[i])).value_or(false)) b |= uint8_t(1u << i);
        return b;
    }
    void begin() noexcept { asking = waits = over = fixed = had = false; }
    void turn(const mem::Memory& m, const Fork& f, bool won) {
        const auto q = Question::asked(m);
        waits = false;
        if (host && !fixed) {
            mine.bits = bits(m, f);
            // The flag stays in the save when the mission is tried again, whatever its event does then.
            if (f.flag && replay(m) == 0 && flag(m, uint32_t(f.flag))) mine.bits |= 1;
            // What stood there before the window was up is of another question.
            if (q && q->shown) { asking = true; mine.answer = 0; }
            else if (q && asking && q->given()) mine.answer = uint8_t(q->answer);
            else if (!q) asking = false;
            // A friend has won by the answer of the try before, and here the question is still to come, or open.
            if (!won || !f.first || decided(mine) || !decided(before)) return;
            mine = before;
            fixed = true;
        }
        if (!q) return;
        // A guest's window closes at once: the script waits on, without one, until the host's answer is there.
        const int32_t want = Question::choice(host ? mine.answer : told.answer, host ? mine.bits : told.bits, f);
        if (q->shown || q->answer != want) {
            if (!q->give(m, want)) return;
            if (want && !host) ++answered;
        }
        waits = !want;
    }
    // Another answer than the host's: than the last one that was told for this try.
    [[nodiscard]] bool differs(const mem::Memory& m, const Fork& f) const noexcept {
        const auto own = Question::choice(0, bits(m, f), f);
        return !host && own && own != Question::choice(known.answer, known.bits, f);
    }
    // Won here, by the own script or for all: the flag that nobody was asked for is the host's, before the clear goes into the
    // save. What was there before the sortie is not taken away.
    void agree(const mem::Memory& m, const Fork& f) const noexcept {
        const auto& t = host ? mine : told;
        if (!f.flag || (host && !fixed) || t.mission != here || replay(m) != 0) return;
        // What has happened here may have happened there as well, after the last word.
        if (const bool on = (t.bits | (old && !host ? bits(m, f) : 0)) & 1; on || !had) (void)coopnews::putFlag(m, uint32_t(f.flag), on);
    }
    [[nodiscard]] static uintptr_t replayAt(const mem::Memory& m) noexcept {
        const auto game = mem::ptr(m, m.base() + coopsortie::rva::GameMan);
        return game ? game + coopsortie::off::Game_Replay : 0;
    }
    [[nodiscard]] static int replay(const mem::Memory& m) noexcept {   // 0, 1; -1: not readable
        uint8_t b{};
        const auto at = replayAt(m);
        return at && mem::get(m, at, b) && b <= 1 ? b : -1;
    }
    void keep(const mem::Memory& m, bool lost) noexcept {
        if (lost == taken) return;
        if (lost && replay(m) != 0) return;                    // a replay anyway
        if (const auto at = replayAt(m); at && mem::put(m, at, uint8_t(lost ? 1 : 0))) taken = lost;
    }
    int32_t here{};                                            // the mission that runs, 0 = none
    uint32_t load{}, count{}, heard{};
    int32_t last{};                                            // the mission this is about, also while it loads
    int32_t coming{};                                          // the first one of a sortie, while it loads
    uint64_t now{}, next{};
    Turn mine, told, sent;
    Turn known;                                                // of a guest: the last of the host's that decided something
    Turn before, past;                                         // of the host: in the try before this one, and in the mission it has come home from
    bool host{};
    bool over{};                                               // the mission is over here, in this try
    bool fixed{};                                              // of the host: `mine` is the turn by which a friend has won
    bool had{};                                                // the fork's flag was in the save before this sortie
    bool taken{};                                              // made a replay by keep()
    bool old{};                                                // the host's last word is an old one
    bool asking{}, waits{};
};
}  // namespace ac6::coopstory
