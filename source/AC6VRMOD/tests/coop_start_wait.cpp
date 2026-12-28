// A squad begins a mission together: two to four PCs, each with the mission's news of today (0x54) and the packet of the wait (0x5E), and a
// line between them that loses, doubles, delays and reorders. What has to come out is written here in the words of BACKLOG 203, not taken
// from the header: 30 s at the longest, counted from the own film.
#include "coop_mission_news.hpp"
#include "coop_start_wait.hpp"
#include "start_hold.hpp"
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace ac6;
namespace cw = coopwait;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"coop start wait line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
constexpr int kMission = 2010, kGarage = 9001;
constexpr uint64_t kLongest = 30000, kFrame = 11;
enum class Version { now, before, ancient };                   // before: without the wait and its packet. ancient: tells nothing of its mission

struct Pc {
    uint64_t id{}, clock{};                                    // clock: every PC counts from another moment
    Version version{};
    coopnews::MissionNews news;
    cw::StartWait wait;
    progress::State s;
    bool out{}, lobby = true, line = true;                     // out: on the sortie of the squad
    uint64_t worldAt{}, filmAt{}, overAt{}, runsAt{}, endsAt{};   // the course of the try, 0: not planned
    bool film{}, middle{};                                     // middle: a film of the middle of the mission
    bool scripted = true;                                      // the script says that its body runs
    uint64_t over{}, start{};                                  // when the film was over, and when the AC could be started
    bool held{}, freed{};
    unsigned tries{};
    std::vector<std::string> log;
    [[nodiscard]] bool controls() const { return s.loaded && !film && !middle; }
    // The world goes now; `load`, `way`, `length`: until the next one is there, until its film begins, and the film.
    void go(uint64_t ms, int mission, uint64_t load, uint64_t way, uint64_t length) {
        s.mission = mission;
        s.loaded = false;
        endsAt = s.running ? ms + std::min<uint64_t>(900, load / 2) : 0;   // the script of the old try runs on for a second
        worldAt = ms + load, filmAt = worldAt + way, overAt = filmAt + length, runsAt = overAt + 100;
        if (mission == kGarage) filmAt = overAt = runsAt = 0, out = false;
        film = middle = false;
        over = start = 0;
        ++tries;
    }
    void update(uint64_t ms) {
        const auto due = [&](uint64_t& at) { if (!at || ms < at) return false; at = 0; return true; };
        if (due(endsAt)) s.running = false;
        if (due(worldAt)) { s.loaded = true; ++s.load; s.running = false; held = freed = false; }
        if (due(filmAt)) film = true;
        if (due(overAt)) { film = false; over = ms; }
        if (due(runsAt)) if (scripted) { s.running = true; s.outcome = progress::Outcome::open; }
    }
    [[nodiscard]] bool said(const char* part) const {
        return std::any_of(log.begin(), log.end(), [&](const auto& l) { return l.find(part) != std::string::npos; });
    }
};
struct Party {
    std::vector<std::unique_ptr<Pc>> pc;
    std::mt19937 dice{203};
    double lost{}, twice{};
    uint64_t slow = 20, ms = 5000;
    struct Letter { uint64_t at; size_t from, to; std::vector<uint8_t> bytes; };
    std::vector<Letter> way;
    explicit Party(size_t n) {
        for (size_t i = 0; i < n; ++i) {
            pc.push_back(std::make_unique<Pc>());
            auto& p = *pc.back();
            p.id = 0x1000 + i;
            p.clock = 700000 * i;
            p.s.load = uint32_t(5000 * (i + 1));
            p.s.mission = kGarage;
            p.s.loaded = true;
        }
        run(1000);
    }
    Pc& operator[](size_t i) { return *pc[i]; }
    [[nodiscard]] size_t size() const { return pc.size(); }
    void post(size_t from, size_t to, std::span<const uint8_t> b) {
        std::uniform_real_distribution<> d(0, 1);
        for (int k = 0; k < (d(dice) < twice ? 2 : 1); ++k)
            if (d(dice) >= lost) way.push_back({ms + 5 + uint64_t(d(dice) * double(slow)), from, to, {b.begin(), b.end()}});
    }
    void frame() {
        ms += kFrame;
        for (size_t i = way.size(); i-- > 0;)
            if (way[i].at <= ms) {
                const auto l = std::move(way[i]);
                way.erase(way.begin() + std::ptrdiff_t(i));
                auto& to = *pc[l.to];
                if (!to.line || !to.lobby) continue;
                (void)to.news.hear(pc[l.from]->id, l.bytes);
                const bool mine = to.wait.hear(pc[l.from]->id, l.bytes);
                CHECK(mine == (l.bytes[0] == 0x5E));
            }
        for (size_t i = 0; i < pc.size(); ++i) {
            auto& p = *pc[i];
            if (!p.line) continue;                             // that program is gone
            p.update(ms);
            std::vector<uint64_t> others;
            std::vector<size_t> places;
            if (p.out && p.lobby) for (size_t k = 0; k < pc.size(); ++k)
                if (k != i && pc[k]->out && pc[k]->lobby) others.push_back(pc[k]->id), places.push_back(k);
            const auto now = ms + p.clock;
            p.news.step(coopnews::Facts::of(p.s), now);
            p.news.keep(others);
            if (const auto b = p.news.packet(); b && p.version != Version::ancient) for (const auto k : places) post(i, k, *b);
            if (p.version != Version::now) { if (p.s.running && !p.start) p.start = ms; continue; }
            const cw::Here here{p.s.mission, p.s.load, p.s.loaded, p.s.running, p.controls(), p.film || p.middle, 0};
            p.wait.step(here, others, [&](uint64_t id) -> std::optional<cw::Told> {
                const auto f = p.news.of(id);
                if (!f) return {};
                return cw::Told{f->mission, f->load, f->running, f->outcome == progress::Outcome::succeeded || f->outcome == progress::Outcome::abandoned};
            }, now);
            if (const auto b = p.wait.packet()) for (const auto k : places) post(i, k, *b);
            for (const auto& w : p.wait.said()) p.log.push_back(cw::line(w, [](uint64_t id) { return id; }));
            watch(p, !others.empty());
        }
    }
    // What holds in every frame of every case.
    void watch(Pc& p, bool squad) {
        const bool waits = p.wait.waits();
        if (p.s.mission == kGarage) { CHECK(!waits); return; }
        if (!p.s.loaded) return;
        if (waits) { CHECK(!p.freed); p.held = true; }         // once it is over, it is over for this world
        else if (p.held) p.freed = true;
        if (squad && !p.freed) CHECK(waits);                   // from the first picture of the world on
        if (p.over && waits) CHECK(ms - p.over <= kLongest + (p.scripted ? 200 : 3200));
        if (!p.start && p.over && !waits && ms >= p.over + 100) p.start = ms;
    }
    void run(uint64_t t) { for (const auto end = ms + t; ms < end;) frame(); }
    // Out together: as on 12-26, 1.6 s of load, 6 s until the film begins, and the film. `late`: ms more for that PC before its film.
    void sortie(const std::vector<uint64_t>& late, uint64_t length = 12000, int mission = kMission) {
        for (size_t i = 0; i < size(); ++i) {
            pc[i]->out = true;
            pc[i]->go(ms, mission, 1600, 6000 + (i < late.size() ? late[i] : 0), length);
        }
    }
    void again(size_t i, uint64_t way, uint64_t length) { pc[i]->go(ms, kMission, 4000, way, length); }
    void home() { for (auto& p : pc) p->go(ms, kGarage, 1500, 0, 0); run(4000); }
};

// Everybody could start within `apart` of each other.
void together(Party& r, uint64_t apart, int line) {
    uint64_t first = ~0ull, last = 0;
    for (auto& p : r.pc) if (p->line && p->out && p->version == Version::now) {
        if (!p->start) { std::fprintf(stderr, "line %d: %llX never\n", line, (unsigned long long)p->id); std::exit(1); }
        first = std::min(first, p->start), last = std::max(last, p->start);
    }
    if (last - first > apart) { std::fprintf(stderr, "line %d: %llu ms apart\n", line, (unsigned long long)(last - first)); std::exit(1); }
}
void about(uint64_t is, uint64_t wanted, uint64_t by, int line) {
    if (is + 20 >= wanted && is <= wanted + by) return;
    std::fprintf(stderr, "line %d: %llu, wanted %llu to %llu\n", line, (unsigned long long)is, (unsigned long long)wanted, (unsigned long long)(wanted + by));
    std::exit(1);
}

// The host alone, one friend alone, or all the friends begin their film later: 0, 19 and 40 s.
void late(size_t n, unsigned who, uint64_t by, double lost, uint64_t slow) {
    Party r(n);
    r.lost = lost, r.twice = lost, r.slow = slow;
    std::vector<uint64_t> late(n);
    for (size_t i = 0; i < n; ++i) if (who >> i & 1) late[i] = by;
    r.sortie(late);
    r.run(75000);
    const uint64_t line = lost > 0 ? 2500 : 250;
    uint64_t soon = ~0ull, last = 0;
    for (auto& p : r.pc) soon = std::min(soon, p->over), last = std::max(last, p->over);
    CHECK(last - soon >= by && last - soon < by + 30);
    if (by <= kLongest) {
        for (auto& p : r.pc) about(p->start, last + 100, line, __LINE__);
        together(r, line, __LINE__);
        for (auto& p : r.pc) CHECK(p->said("all there, waited for=") && !p->said("the longest") && p->said("begun mission=2010 start=0 load=1"));
    } else {
        // Those who are there have waited 30 s and go together; who comes later goes at once.
        for (size_t i = 0; i < n; ++i) about(r[i].start, (who >> i & 1 ? last : soon + kLongest) + 100, line, __LINE__);
        for (size_t i = 0; i < n; ++i) if (!(who >> i & 1)) CHECK(r[i].said("the longest, without=") || r[i].said("who does not wait any more"));
    }
    // Nobody is held again, whatever the friends do in the mission.
    r.run(20000);
    for (auto& p : r.pc) CHECK(p->freed && !p->wait.waits());
    r.home();
    for (auto& p : r.pc) CHECK(!p->wait.waits());
    // And the next sortie, the same mission: nothing of the last one counts for it.
    r.sortie({0, 7000});
    r.run(45000);
    for (auto& p : r.pc) about(p->start, r[1].over + 100, line, __LINE__);
}
void oneAfterAnother() {
    // There at 0, 12 and 40 s, and one at 5: the first has waited long enough at 30, and those who are there go with him.
    Party r(4);
    r.sortie({0, 12000, 40000, 5000});
    r.run(75000);
    for (const size_t i : {0, 1, 3}) about(r[i].start, r[0].over + kLongest + 100, 250, __LINE__);
    about(r[2].start, r[2].over + 100, 50, __LINE__);
    CHECK(r[0].said("begun mission=2010 start=0 load=1") && r[0].said(" waits for=1001,1002,1003"));
    CHECK(r[0].said("1003 is there after=5") && r[0].said("1001 is there after=12") && r[0].said("over after=300") && r[0].said("the longest, without=1002"));
    CHECK(r[1].said(" with 1000, who does not wait any more, without=1002"));
    // The same with a bad line.
    Party q(4);
    q.lost = q.twice = .3, q.slow = 200;
    q.sortie({0, 12000, 40000, 5000});
    q.run(75000);
    for (const size_t i : {0, 1, 3}) about(q[i].start, q[0].over + kLongest + 100, 2500, __LINE__);
}
void oneLeaves(size_t n) {
    const size_t x = n - 1;
    std::vector<uint64_t> slow(n);
    slow[x] = 40000;
    {   // out of the lobby while they wait for him
        Party r(n);
        r.sortie(slow);
        while (!r[0].over) r.frame();
        r.run(8000);
        CHECK(r[0].wait.waits());
        r[x].lobby = false;
        const auto at = r.ms;
        r.run(500);
        for (size_t i = 0; i < x; ++i) { about(r[i].start, at, 50, __LINE__); CHECK(r[i].said("has left after=79") && r[i].said("over after=79")); }
        r.run(40000);
        CHECK(r[x].start && !r[x].wait.waits());               // and he plays on by himself
        about(r[x].start, r[x].over + 100, 50, __LINE__);
    }
    {   // back in the garage, and still in the lobby
        Party r(n);
        r.sortie(slow);
        while (!r[0].over) r.frame();
        r.run(5000);
        r[x].go(r.ms, kGarage, 1500, 0, 0);
        r[x].out = true;                                       // the table of the lobby has him on the sortie for a while longer
        const auto at = r.ms;
        r.run(1000);
        for (size_t i = 0; i < x; ++i) { about(r[i].start, at, 250, __LINE__); CHECK(r[i].said("is in the garage after=49")); }
    }
    {   // his program is gone, long before their film is over: nobody waits at all. The lobby knows it only after 20 s.
        Party r(n);
        r.sortie(slow);
        r.run(5000);
        r[x].line = false;
        r.run(20000);
        for (size_t i = 0; i < x; ++i) about(r[i].start, r[i].over + 100, 50, __LINE__);
    }
    {   // the same, just before: ten seconds after his last word
        Party r(n);
        r.sortie(slow);
        while (!r[0].over) r.frame();
        r[x].line = false;
        const auto at = r.ms;
        r.run(20000);
        bool said = false;                                     // by the one who notices it first; the others go with him
        for (size_t i = 0; i < x; ++i) { about(r[i].start, at + 9400, 800, __LINE__); said |= r[i].said("is not heard any more after="); }
        CHECK(said);
    }
    {   // all of them: who is left alone goes at once
        Party r(n);
        r.sortie(slow);
        while (!r[0].over) r.frame();
        r.run(2000);
        for (size_t i = 1; i < n; ++i) r[i].lobby = false;
        const auto at = r.ms;
        r.run(500);
        about(r[0].start, at, 50, __LINE__);
        CHECK(r[0].said("nobody else is on this sortie"));
    }
}
void olderVersions(size_t n) {
    for (const uint64_t by : {0, 19000, 40000}) for (const size_t old : {size_t(0), n - 1}) {
        // The one with the older version is late: he is waited for like anybody, because his news say when his mission runs.
        Party r(n);
        r[old].version = Version::before;
        std::vector<uint64_t> slow(n);
        slow[old] = by;
        r.sortie(slow);
        r.run(75000);
        const auto mine = r[old == 0].over;
        for (size_t i = 0; i < n; ++i) if (i != old) about(r[i].start, (by > kLongest ? mine + kLongest : r[old].over) + 100, 250, __LINE__);
        together(r, 250, __LINE__);
        about(r[old].start, r[old].over + 100, 50, __LINE__);
    }
    for (const size_t old : {size_t(0), n - 1}) {
        // One who tells nothing at all: 30 s, and then it begins.
        Party r(n);
        r[old].version = Version::ancient;
        r.sortie({});
        r.run(60000);
        for (size_t i = 0; i < n; ++i) if (i != old) about(r[i].start, r[i].over + kLongest + 100, 250, __LINE__);
        together(r, 250, __LINE__);
    }
}
void again(size_t n, uint64_t follow, uint64_t way, uint64_t length, double lost) {
    // One starts again and takes the others with him (coop_catch_up.hpp), each of them once first; `follow`: how much later they go.
    Party r(n);
    r.lost = r.twice = lost;
    r.sortie({0, 3000});
    r.run(30000);
    together(r, lost > 0 ? 2500 : 250, __LINE__);
    for (size_t first = 0; first < n; ++first) {
        // And once more, before all of them are there: the second time counts. (Not for who follows after his friend's whole load.)
        for (uint64_t k = follow < 4000 ? 0 : 1; k < 2; ++k) {
            r.again(first, way, length);
            r.run(follow);
            for (size_t i = 0; i < n; ++i) if (i != first) r.again(i, way + 500 * i, length);
            r.run(k ? 0 : 2500);
        }
        r.run(45000);
        uint64_t last = 0;
        for (auto& p : r.pc) last = std::max(last, p->over);
        for (auto& p : r.pc) about(p->start, last + 100, lost > 0 ? 2500 : 250, __LINE__);
    }
}
void oneStaysBehind() {
    // Two start again and the third does not, or not for a long time: his old world does not count, and nobody waits for ever.
    Party r(3);
    r.sortie({});
    r.run(30000);
    r.again(0, 100, 3000);
    r.again(1, 100, 3000);
    r.run(45000);
    for (const size_t i : {0, 1}) about(r[i].start, r[i].over + kLongest + 100, 250, __LINE__);
    CHECK(!r[2].wait.waits() && r[2].freed);
    // He comes after all: the others are there and gone, he goes at once.
    r.again(2, 100, 3000);
    r.run(15000);
    about(r[2].start, r[2].over + 100, 50, __LINE__);
    // One who has won it is not waited for.
    r[2].s.outcome = progress::Outcome::succeeded;
    r.run(1000);
    r.again(0, 100, 3000);
    r.again(1, 100, 3000);
    r.run(15000);
    for (const size_t i : {0, 1}) about(r[i].start, std::max(r[0].over, r[1].over) + 100, 250, __LINE__);
}
void notInTheMiddle() {
    Party r(3);
    r.sortie({});
    r.run(30000);
    // The machine is away for a moment, and the world has another number: nobody who flies is held.
    r[1].s.loaded = false;
    r.run(100);
    r[1].s.loaded = true, ++r[1].s.load;
    for (int k = 0; k < 500; ++k) { r.frame(); for (auto& p : r.pc) CHECK(!p->wait.waits()); }
    // A film in the middle: nobody waits, and how far apart it ended is written down on both sides.
    for (auto& p : r.pc) p->middle = true;
    r.run(8000);
    r[0].middle = false;
    r.run(2000);
    r[1].middle = false;
    r.run(500);
    r[2].middle = false;
    r.run(1000);
    for (auto& p : r.pc) CHECK(!p->wait.waits());
    CHECK(r[0].said("film over here, 1001 by=20") && r[0].said("film over here, 1002 by=25"));
    CHECK(r[1].said("film over here, 1000 by=-19") || r[1].said("film over here, 1000 by=-20"));
    unsigned films = 0;
    for (auto& p : r.pc) for (const auto& l : p->log) films += l.starts_with("film over here");
    CHECK(films == 6);
    // On into another mission without the garage. The number changes before the old world is gone: there nobody is held yet.
    for (auto& p : r.pc) p->s.mission = 4200;
    for (int k = 0; k < 50; ++k) { r.frame(); for (auto& p : r.pc) CHECK(!p->wait.waits()); }
    for (size_t i = 0; i < 3; ++i) r[i].go(r.ms, 4200, 3000, 500 + 4000 * i, 6000);
    r.run(30000);
    for (auto& p : r.pc) about(p->start, r[2].over + 100, 250, __LINE__);
}
void theScriptSaysNothing() {
    // A mission whose script does not say that it runs: the controls count, and the 30 s all the same.
    Party r(3);
    for (auto& p : r.pc) p->scripted = false;
    r.sortie({0, 0, 40000});
    r.run(80000);
    for (const size_t i : {0, 1}) { const auto after = r[i].start - r[i].over; CHECK(r[i].freed && after < 34000 && after > 32000); }
    CHECK(r[2].freed);
}
void alone() {
    // A mission of one's own, and one with an empty lobby: never.
    Party r(2);
    r[0].go(r.ms, kMission, 1600, 6000, 12000);
    for (int k = 0; k < 4000; ++k) { r.frame(); CHECK(!r[0].wait.waits() && !r[1].wait.waits()); }
    CHECK(r[0].log.empty() && r[1].log.empty());
}
void thisPcStoodStill() {
    // The own PC does nothing for 15 s, right to the end of its film. What came meanwhile is heard first, and nobody counts as silent.
    cw::StartWait a, b;
    const std::vector<uint64_t> two{2}, one{1};
    std::optional<cw::Told> his;
    const auto news = [&](uint64_t) { return his; };
    const cw::Here film{kMission, 7, true, false, false, true, 0}, runs{kMission, 7, true, true, true, false, 0};
    his = cw::Told{kMission, 70, false, false};
    for (uint64_t ms = 100; ms < 20000; ms += 100) {
        a.step(film, two, news, ms);
        b.step({kMission, 70, true, false, false, true, 0}, one, news, ms);
        if (const auto p = b.packet()) CHECK(a.hear(2, *p));
    }
    b.step({kMission, 70, true, false, false, true, 0}, one, news, 35000);
    CHECK(a.hear(2, *b.packet()));
    a.step(runs, two, news, 35000);
    CHECK(a.waits());
    a.step(runs, two, news, 45100);                            // and now he is silent
    CHECK(!a.waits());
}
void packets() {
    cw::StartWait a;
    const std::vector<uint64_t> none;
    a.step({kMission, 7, true, true, true, false, 0}, none, [](uint64_t) { return std::optional<cw::Told>{}; }, 100);
    const auto good = a.packet();
    CHECK(good && good->size() == 16 && (*good)[0] == 0x5E && (*good)[1] == 1);
    cw::StartWait b;
    CHECK(b.hear(1, *good));
    for (size_t n = 0; n < good->size(); ++n) CHECK(!b.hear(1, std::span(*good).first(n)));
    auto bad = *good; bad[1] = 2; CHECK(!b.hear(1, bad));
    bad = *good; bad[2] = 0xFF; CHECK(!b.hear(1, bad));
    bad = *good; bad[8] = bad[9] = bad[10] = bad[11] = 0; CHECK(!b.hear(1, bad));
    std::mt19937 dice{1};
    for (int k = 0; k < 20000; ++k) {
        std::vector<uint8_t> any(dice() % 24);
        for (auto& x : any) x = uint8_t(dice());
        if (any.size() > 1 && k % 2) any[0] = 0x5E, any[1] = 1;
        (void)b.hear(dice() % 5, any);
    }
    CHECK(cw::StartWait::kLongest == 30000);                   // the user's number
}
void theWord() {
    CHECK(!starthold::waits());
    starthold::keep(true);
    CHECK(starthold::waits());
    starthold::keep(false);
    CHECK(!starthold::waits());
    starthold::keep(true);
    starthold::until() = starthold::clock() - 1;               // nobody says it any more
    CHECK(!starthold::waits());
    starthold::set(true);
    CHECK(starthold::waits());
    starthold::set(false);
    CHECK(!starthold::waits());
}
}  // namespace

int main() {
    packets();
    theWord();
    alone();
    thisPcStoodStill();
    for (const size_t n : {size_t(2), size_t(3), size_t(4)}) {
        const unsigned host = 1, friends = (1u << n) - 2, one = 1u << (n - 1);
        for (const uint64_t by : {0, 19000, 40000}) for (const unsigned who : {host, friends, one}) {
            late(n, who, by, 0, 20);
            late(n, who, by, .3, 200);
        }
        if (n > 2) oneLeaves(n), olderVersions(n);
        for (const uint64_t follow : {0, 300, 6000}) {
            again(n, follow, 2000, 12000, 0);                  // from the beginning, with the film
            again(n, follow, 0, 200, 0);                       // from the checkpoint
            again(n, follow, 2000, 12000, .3);
        }
    }
    oneAfterAnother();
    oneStaysBehind();
    notInTheMiddle();
    theScriptSaysNothing();
    std::puts("coop start wait: ok");
}
