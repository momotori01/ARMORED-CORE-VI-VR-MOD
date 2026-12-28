// A squad begins a mission at the same moment (BACKLOG 216): two to four PCs, each with a course of its own (a world that goes, loads and
// stands ready), and a line between them that loses, doubles, delays and reorders. The numbers are written here in the words of the
// user and of the backlog, not taken from the header: 30 s at the longest. Then the stage of the game that is held, with a function in the
// place of the game's.
#include "coop_start_gate.hpp"
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>

using namespace ac6;
namespace cg = coopgate;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"coop start gate line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
constexpr int kMission = 2010, kGarage = 9001;
constexpr uint64_t kLongest = 30000, kFrame = 11;

struct Pc {
    uint64_t id{}, clock{};                                    // clock: every PC counts from another moment
    cg::Gate gate;
    cg::Here h;
    bool lobby = true, line = true, runs = true;
    int32_t next{};
    uint64_t goesAt{}, readyAt{};                              // the course of the next world, 0: none
    uint64_t ready{}, begins{};                                // when the last one was loaded, and when it began
    std::vector<std::string> log;
    void go(uint64_t at, int mission, uint64_t load) { goesAt = at, readyAt = at + load, next = mission; }
    void step(uint64_t ms, const std::vector<uint64_t>& all) {
        if (goesAt && ms >= goesAt) goesAt = 0, h.state = cg::State::loads, begins = ready = 0;
        if (readyAt && ms >= readyAt && !goesAt) readyAt = 0, ready = ms, h = {cg::State::waits, next, h.visit + 1};
        gate.step(h, all, ms + clock);
        if (h.state == cg::State::waits && (h.mission == kGarage || gate.open(h.visit))) h.state = cg::State::through, begins = ms;
        for (const auto& w : gate.said()) log.push_back(cg::line(w, [](uint64_t i) { return unsigned(i); }));
    }
    [[nodiscard]] bool wrote(std::string_view t) const { return std::any_of(log.begin(), log.end(), [&](const std::string& s) { return s.find(t) != s.npos; }); }
};
struct World {
    std::vector<std::unique_ptr<Pc>> pcs;
    std::mt19937 dice;
    unsigned loses, delay;
    uint64_t ms = 1000;
    struct Way { uint64_t at; Pc* to; uint64_t from; std::array<uint8_t, cg::Gate::kSize> b; };
    std::vector<Way> ways;
    explicit World(size_t n, unsigned seed = 1, unsigned l = 0, unsigned d = 40) : dice(seed), loses(l), delay(d) {
        for (size_t i = 0; i < n; ++i) {
            pcs.push_back(std::make_unique<Pc>());
            auto& p = *pcs.back();
            p.id = 0xA0 + i, p.clock = dice() % 1000000, p.h = {cg::State::through, kGarage, uint32_t(dice())};
        }
        run(1500);                                             // everyone has been in the garage for a while
        for (auto& p : pcs) p->log.clear();
    }
    Pc& at(size_t i) { return *pcs[i]; }
    void run(uint64_t length) {
        for (const auto end = ms + length; ms < end; ms += kFrame) {
            std::shuffle(ways.begin(), ways.end(), dice);
            for (auto it = ways.begin(); it != ways.end();) {
                if (it->at > ms) { ++it; continue; }
                if (it->to->runs && it->to->line) CHECK(it->to->gate.hear(it->from, it->b));
                it = ways.erase(it);
            }
            for (auto& p : pcs) {
                if (!p->runs) continue;
                std::vector<uint64_t> all;
                for (auto& o : pcs) if (o != p && o->lobby && p->lobby) all.push_back(o->id);
                p->step(ms, all);
                const auto b = p->gate.packet();
                if (!b || !p->line) continue;
                for (auto& o : pcs) if (o != p && o->lobby && p->lobby)
                    for (int twice = dice() % 10 ? 1 : 2; twice--;) if (dice() % 100 >= loses) ways.push_back({ms + 5 + dice() % delay, o.get(), p->id, *b});
            }
        }
    }
    // Between the first world that began and the last one.
    uint64_t apart() const {
        uint64_t a = ~0ull, z = 0;
        for (const auto& p : pcs) { CHECK(p->begins); a = std::min(a, p->begins), z = std::max(z, p->begins); }
        return z - a;
    }
};

// Two to four PCs that load at different speeds begin within a blink, with the first film as with every "again".
void together() {
    for (size_t n = 2; n <= 4; ++n) for (unsigned seed = 1; seed <= 12; ++seed) {
        World w(n, seed * 7 + unsigned(n), seed % 3 * 15);
        for (int round = 0; round < 5; ++round) {
            uint64_t last = 0;
            const auto from = w.ms;
            for (auto& p : w.pcs) {
                const uint64_t at = from + w.dice() % 1500, load = 2500 + w.dice() % 9000;   // 0.2 to 9 s apart on 12-27
                p->go(at, kMission, load), last = std::max(last, at + load);
            }
            w.run(last - from + 1500);
            CHECK(w.apart() < 700);
            for (auto& p : w.pcs) { CHECK(p->begins >= last - kFrame && p->begins <= last + 1200); CHECK(p->wrote("begins")); p->log.clear(); }
            w.run(500 + w.dice() % 20000);
        }
    }
}
// Nothing lost on the line: as good as the same moment.
void sharp() {
    World w(4, 5);
    w.at(0).go(w.ms, kMission, 3000), w.at(1).go(w.ms, kMission, 12000), w.at(2).go(w.ms, kMission, 5000), w.at(3).go(w.ms, kMission, 5100);
    w.run(2900);
    for (auto& p : w.pcs) CHECK(!p->begins);
    w.run(9000);
    for (auto& p : w.pcs) CHECK(!p->begins);                   // the one that waits longest: 9 s
    w.run(400);
    CHECK(w.apart() <= 100);
    CHECK(w.at(0).wrote("loaded mission=2010 waits for=00A1,00A2,00A3") && w.at(0).wrote("00A2 has loaded it after=") && w.at(0).wrote("begins after="));
}
// Nobody waits for ever: for one who goes on loading 30 s from the own load, and he takes the others with him.
void longest() {
    World w(3, 9);
    w.at(0).go(w.ms, kMission, 3000), w.at(1).go(w.ms, kMission, 9000), w.at(2).go(w.ms, kMission, 90000);
    w.run(3000 + kLongest - 200);
    CHECK(!w.at(0).begins && !w.at(1).begins);
    w.run(500);
    CHECK(w.at(0).begins && w.at(1).begins && !w.at(2).begins);
    CHECK(w.at(0).begins - w.at(0).ready >= kLongest && w.at(0).begins - w.at(0).ready < kLongest + 50);
    CHECK(w.at(0).wrote("the longest, without=00A2") && w.at(1).wrote("with 00A0, without=00A2"));
    w.run(60000);                                              // the late one does not wait at all
    CHECK(w.at(2).begins && w.at(2).begins - w.at(2).ready < 50);
}
// Left the lobby, fallen silent, stayed in the garage, in another mission, or in the world of the try before.
void missing() {
    World a(3, 11);
    for (auto& p : a.pcs) p->go(a.ms, kMission, 4000);
    a.at(2).readyAt += 60000;
    a.run(6000);
    a.at(2).lobby = false;
    a.run(50);
    CHECK(a.at(0).begins && a.at(1).begins && a.at(0).wrote("00A2 has left"));

    World b(3, 12);
    for (auto& p : b.pcs) p->go(b.ms, kMission, 4000);
    b.at(2).readyAt += 60000;
    b.run(4500);
    b.at(2).runs = false;                                      // the program is gone, the lobby still names him
    b.run(9000);
    CHECK(!b.at(0).begins);
    b.run(2500);
    CHECK(b.at(0).begins && b.at(1).begins && b.at(0).wrote("00A2 is not heard any more"));

    World c(2, 13);
    c.run(20000);
    c.at(0).go(c.ms, kMission, 8000);                          // the other one stays in the garage
    c.run(8200);
    CHECK(c.at(0).begins && c.at(0).begins - c.at(0).ready < 50 && c.at(0).wrote("begins"));
    c.at(1).go(c.ms, 2020, 5000);                              // and goes somewhere else then
    c.run(6300);
    CHECK(c.at(1).begins && c.at(1).begins - c.at(1).ready < 1500);

    World d(2, 14);
    for (auto& p : d.pcs) p->go(d.ms, kMission, 4000);
    d.run(30000);
    CHECK(d.at(0).begins && d.at(1).begins);
    d.at(0).go(d.ms, kMission, 1500);                          // begins again, and the other one goes on in the old world
    d.run(5800);
    CHECK(!d.at(0).begins);                                    // the word may still be on its way to him
    d.run(600);
    CHECK(d.at(0).begins && d.at(0).wrote("00A1 is somewhere else"));

    World e(2, 15);
    for (auto& p : e.pcs) p->go(e.ms, kMission, 4000);
    e.run(30000);
    e.at(0).go(e.ms, kMission, 1500), e.at(1).go(e.ms + 4000, kMission, 3000);   // the same, but he follows 4 s later
    e.run(6900);
    CHECK(!e.at(0).begins);
    e.run(300);
    CHECK(e.apart() < 100);
}
// One whose word had not come through when the last mission began is waited for in the next one as well.
void unheard() {
    World w(3, 31);
    for (auto& p : w.pcs) p->go(w.ms, kMission, 4000);
    w.at(2).readyAt += 60000;
    w.run(4000 + kLongest + 500);
    CHECK(w.at(0).begins && w.at(1).begins && !w.at(2).begins);
    w.run(40000);
    CHECK(w.at(2).begins);
    for (auto& p : w.pcs) p->go(w.ms, kMission, 3000);
    w.at(2).readyAt += 9000;
    w.run(11800);
    CHECK(!w.at(0).begins && !w.at(1).begins && !w.at(2).begins);
    w.run(400);
    CHECK(w.apart() < 100);
}
// The friend's game is started again: his numbers begin anew, and he is waited for all the same.
void anew() {
    World w(2, 21);
    for (auto& p : w.pcs) p->go(w.ms, kMission, 4000);
    w.run(20000);
    auto& p = w.at(1);
    p.runs = false;
    w.run(15000);
    const auto id = p.id;
    w.pcs[1] = std::make_unique<Pc>();
    auto& q = w.at(1);
    q.id = id, q.clock = 77, q.h = {cg::State::through, kGarage, 5};
    w.ways.clear();
    w.run(3000);
    w.at(0).go(w.ms, kMission, 3000), q.go(w.ms, kMission, 7000);
    w.run(6800);
    CHECK(!w.at(0).begins);
    w.run(500);
    CHECK(w.apart() < 100);
}
void packets() {
    cg::Gate g;
    const std::vector<uint64_t> none, one{7};
    CHECK(!g.packet());
    g.step({cg::State::waits, kMission, 3}, none, 1000);
    CHECK(g.open(3) && !g.open(2));                            // alone: nobody is waited for, not for one picture
    CHECK(g.said().empty());
    const auto b = g.packet();
    CHECK(b && b->size() == 16 && (*b)[0] == 0x60 && (*b)[1] == 1);
    CHECK(!g.packet());
    cg::Gate h;
    CHECK(h.hear(7, *b));
    for (size_t n = 0; n < 16; ++n) CHECK(!h.hear(7, std::span(b->data(), n)));
    auto x = *b; x[0] = 0x5E; CHECK(!h.hear(7, x));
    x = *b; x[1] = 2; CHECK(!h.hear(7, x));
    x = *b; x[2] = 3; CHECK(!h.hear(7, x));
    h.step({cg::State::waits, kMission, 90}, one, 5);
    CHECK(h.open(90));
}

// ---- the stage of the game
int32_t stageNow = 16;
bool textures = false;
unsigned calls = 0;
constexpr size_t kStep = 0x200;
void theGames(void* step, const void*) {                       // 0x141270350, what matters of it
    auto* b = static_cast<uint8_t*>(step);
    ++calls;
    const bool notYet = std::exchange(b[0x163], uint8_t{}) != 0;
    if (textures && !notYet) { const int32_t next = 17; std::memcpy(b + 0x4C, &next, 4); }
}
// As the running game: what belongs to the program itself is read, and nothing of it is written but the one place of the list.
struct Fake final : cg::Table {
    mutable std::map<uintptr_t, std::vector<uint8_t>> parts;
    uint8_t* step{};
    bool closed{};                                             // not that place either
    uintptr_t base() const noexcept override { return reinterpret_cast<uintptr_t>(&theGames) - 0x1270350; }
    uint8_t* find(uintptr_t a, size_t n) const noexcept {
        if (const auto s = reinterpret_cast<uintptr_t>(step); a >= s && a + n <= s + kStep) return step + (a - s);
        auto it = parts.upper_bound(a);
        if (it == parts.begin()) return nullptr;
        --it;
        return a + n <= it->first + it->second.size() ? it->second.data() + (a - it->first) : nullptr;
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override { const auto p = find(a, n); if (p) std::memcpy(out, p, n); return p; }
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override {
        const auto s = reinterpret_cast<uintptr_t>(step);
        const auto p = (a >= s && a + n <= s + kStep) || (!closed && cell(base(), a, n)) ? find(a, n) : nullptr;
        if (p) std::memcpy(p, in, n);
        return p;
    }
    void put(uint32_t rva, const void* b, size_t n) { const auto* x = static_cast<const uint8_t*>(b); parts[base() + rva].assign(x, x + n); }
};
cg::Stage* staged = nullptr;
uint64_t gameMs = 0;
void ours(void* step, const void* seconds) { staged->run(step, seconds, gameMs); }

void stage() {
    static std::array<uint8_t, kStep> step{};
    Fake m;
    m.step = step.data();
    for (const auto& s : mem::kSignatures) m.put(s.rva, s.bytes.data(), s.bytes.size());
    const uint64_t own = m.base() + 0x1270350, none = 0, foreign = own + 16;
    using Why = cg::Stage::Why;
    // Of the program itself the one place, whole, and nothing beside it.
    CHECK(cg::Table::cell(m.base(), m.base() + 0x4E19C00, 8) && !cg::Table::cell(m.base(), m.base() + 0x4E19C00, 4) && !cg::Table::cell(0, 0x4E19C00, 8));
    for (const uint32_t at : {0x4E19B00u, 0x4E19BF0u, 0x4E19BF8u, 0x4E19C01u, 0x4E19C08u, 0x4E19C10u, 0x1270350u}) CHECK(!cg::Table::cell(m.base(), m.base() + at, 8));
    m.put(0x4E19C00, &own, 8);
    cg::Stage s;
    staged = &s;
    CHECK(s.why() == Why::early);                              // not asked yet
    CHECK(!s.attach(m, ours, 5) && !s.attached() && s.why() == Why::version);   // the code is another one: nothing is touched
    CHECK(mem::getOr(m, m.base() + 0x4E19C00, uint64_t{}) == own);
    constexpr std::array<uint8_t, 16> code{0x48, 0x8B, 0xC4, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D};
    m.put(0x1270350, code.data(), code.size());
    // Not filled yet: asked again until it is. Somebody else's: left alone. Not to be written: said so, and nobody is held.
    m.put(0x4E19C00, &none, 8);
    for (int i = 0; i < 3; ++i) CHECK(!s.attach(m, ours, 5) && !s.attached() && s.why() == Why::early && mem::getOr(m, m.base() + 0x4E19C00, uint64_t{9}) == 0);
    m.put(0x4E19C00, &foreign, 8);
    CHECK(!s.attach(m, ours, 5) && !s.attached() && s.why() == Why::other && mem::getOr(m, m.base() + 0x4E19C00, uint64_t{}) == foreign);
    m.put(0x4E19C00, &own, 8);
    m.closed = true;
    CHECK(!s.attach(m, ours, 5) && !s.attached() && s.why() == Why::refused && mem::getOr(m, m.base() + 0x4E19C00, uint64_t{}) == own);
    m.closed = false;
    CHECK(s.attach(m, ours, 5) && s.attached() && s.why() == Why::held && !s.attach(m, ours, 5) && s.why() == Why::held);
    const auto set = [&](uint32_t at, int32_t v) { std::memcpy(step.data() + at, &v, 4); };
    const auto next = [&] { int32_t v; std::memcpy(&v, step.data() + 0x4C, 4); return v; };
    const auto update = [&](uint64_t at) {                     // as the game does it: the function out of the list
        gameMs = at;
        if (next() != 16) { stageNow = next(); return; }
        stageNow = 16;
        reinterpret_cast<cg::Stage::Run>(mem::getOr(m, m.base() + 0x4E19C00, uint64_t{}))(step.data(), nullptr);
    };
    const auto world = [&](int mission) { textures = false, stageNow = 16, set(0x4C, 16), set(0xE8, mission); };

    CHECK(s.here(17).state == cg::State::through && s.here(5).state == cg::State::loads && s.here(-1).state == cg::State::loads);
    // Alone: as the game has it, not one update longer.
    world(2010);
    for (uint64_t t = 1000; t < 1100; t += 10) update(t);
    CHECK(next() == 16 && s.here(16) == (cg::Here{cg::State::waits, 2010, 6}));
    textures = true, update(1100);
    CHECK(next() == 17 && s.here(17) == (cg::Here{cg::State::through, 2010, 6}));
    // With others: until the gate is open, whatever the textures say. Only this visit.
    world(2010);
    textures = true, s.expects(true, 2000), s.open(6);
    for (uint64_t t = 2000; t < 9000; t += 10) { s.expects(true, t); update(t); CHECK(next() == 16 && step[0x163] == 0); }
    CHECK(s.here(16).visit == 7);
    s.open(7), update(9000);
    CHECK(next() == 17);
    // The own textures come last: the gate is open, and the game takes its time.
    world(2010);
    s.expects(true, 10000), update(10000), s.open(8), update(10010);
    CHECK(next() == 16);
    textures = true, update(10020);
    CHECK(next() == 17);
    // The garage never waits.
    world(9001);
    textures = true, s.expects(true, 11000), update(11000);
    CHECK(next() == 17);
    // Our side says nothing any more: 10 s, then the game goes on.
    world(2010);
    textures = true, s.expects(true, 20000);
    uint64_t t = 20000;
    for (; next() == 16 && t < 90000; t += 10) update(t);
    CHECK(t >= 29000 && t <= 31000);
    // It says so for ever, and nobody opens: 40 s.
    world(2010);
    textures = true;
    for (t = 100000; next() == 16 && t < 190000; t += 10) { s.expects(true, t); update(t); }
    CHECK(t >= 139000 && t <= 141000);
    // The lobby is left meanwhile.
    world(2010);
    textures = true, s.expects(true, 200000), update(200000);
    CHECK(next() == 16);
    s.expects(false, 200010), update(200010);
    CHECK(next() == 17);
    // Called off while it waited: the next world is another visit.
    world(2010);
    s.expects(true, 210000), update(210000);
    const auto before = s.here(16).visit;
    CHECK(s.here(18).state == cg::State::loads);
    world(2010);
    update(210500);
    CHECK(s.here(16).visit == before + 1);
    s.release();
    CHECK(mem::getOr(m, m.base() + 0x4E19C00, uint64_t{}) == own);
}
}

int main() {
    packets();
    sharp();
    together();
    longest();
    missing();
    unheard();
    anew();
    stage();
    std::puts("coop start gate: ok");
}
