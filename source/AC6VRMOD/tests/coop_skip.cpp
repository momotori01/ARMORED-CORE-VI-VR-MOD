// CPU only. One to four PCs, each with a stand-in for the game's cutscene player that skips the way the game does
// (docs/coop_skip.md), and a line between them that loses, doubles, delays and reorders.
#include "coop_skip.hpp"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace ac6;
namespace cs = coopskip;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"coop skip line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
constexpr int32_t kGarage = 9001, kMission = 2020, kOther = 2030, kOpening = 20200010, kMiddle = 20200020, kEnding = 20200030;

struct Game final : mem::Memory {
    std::map<uintptr_t, std::vector<uint8_t>> blocks;
    mutable unsigned writes{};
    static constexpr uintptr_t image = 0x140000000ull, owner = 0x7ff400001000ull, man = 0x7ff400002000ull, head = 0x7ff400003000ull,
                               node = 0x7ff400004000ull, data = 0x7ff400005000ull, first = 0x7ff400010000ull;
    uintptr_t base() const noexcept override { return image; }
    uint8_t* at(uintptr_t a, size_t n) const noexcept {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return nullptr;
        --it;
        return a + n > it->first + it->second.size() ? nullptr : const_cast<uint8_t*>(it->second.data()) + (a - it->first);
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        const auto p = at(a, n);
        if (p) std::memcpy(out, p, n);
        return p != nullptr;
    }
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override {
        const auto p = at(a, n);
        if (!p) return false;
        // Nothing but the two places, and nothing but a byte.
        CHECK(n == 1 && (a == man + scene::off::Man_Flags + 1 || a == ins() + cs::off::Ins_Fixed));
        CHECK(!(peek<uint32_t>(ins() + cs::off::Ins_Flags) & cs::kInsOver));   // one that is about to go is never written to
        ++writes;
        std::memcpy(p, in, n);
        return true;
    }
    template<class T> void set(uintptr_t a, const T& v) { const auto p = at(a, sizeof v); CHECK(p); std::memcpy(p, &v, sizeof v); }
    template<class T> [[nodiscard]] T peek(uintptr_t a) const { T v{}; const auto p = at(a, sizeof v); CHECK(p); std::memcpy(&v, p, sizeof v); return v; }

    unsigned made{};
    [[nodiscard]] uintptr_t ins() const { return first + made % 2 * 0x1000; }   // the next one often lies where the one before last lay
    Game() {
        for (const auto a : {image + scene::rva::Remo, owner, man, head, node, data, first, first + 0x1000}) blocks[a].assign(0x200, 0);
        set(image + scene::rva::Remo, owner);
        set(owner + 8, man);
        set(man, image + scene::rva::RemoVtable);
        set(man + scene::off::Man_Step, 1);
        set(man + scene::off::Man_List, head);
        set(head, head);
        set(node + 0x10, first);
    }
    // --- the cutscene player
    int32_t number{};
    uint64_t length{}, played{}, held{}, fade{};
    bool closing{}, sudden{};                                  // sudden: its own end is never seen, as when the next one follows at once
    std::string last;                                          // how the last one ended: "whole", "skipped", "gone"
    uint64_t lasted{};
    unsigned ended{};
    [[nodiscard]] uint32_t flags() const { return peek<uint32_t>(man + scene::off::Man_Flags); }
    [[nodiscard]] bool shut() const { return peek<uint8_t>(ins() + cs::off::Ins_Fixed) != 0; }
    void play(int32_t n, uint64_t ms, bool fixed = false, bool closed = false) {
        CHECK(!number);
        ++made;
        number = n; length = ms; played = held = fade = 0; closing = false;
        blocks[ins()].assign(0x200, 0);
        set(ins(), image + cs::rva::InsVtable);
        set(ins() + scene::off::Ins_Number, n);
        set(ins() + cs::off::Ins_Scene, data);
        set(ins() + cs::off::Ins_Fixed, uint8_t(closed));
        set(data + cs::off::Scene_Flags, uint32_t(fixed ? cs::kSceneFixed | 0x10 : 0x10));
        set(head, node); set(node, head); set(node + 0x10, ins());
        set(man + scene::off::Man_List + 8, uint64_t{1});
        set(man + scene::off::Man_Flags, scene::kSceneActive | 0x20000u);
        set(man + scene::off::Man_Step, 4);
    }
    void stop(const char* how) {
        if (!number) return;
        last = how; lasted = played; ++ended;
        set(man + scene::off::Man_Last, number);
        number = 0;
        set(head, head);
        set(man + scene::off::Man_List + 8, uint64_t{0});
        set(man + scene::off::Man_Flags, uint32_t{0});
        set(man + scene::off::Man_Step, 1);
    }
    void update(uint64_t ms, bool button) {
        if (!number) return;
        if (closing) { stop(fade ? "skipped" : "whole"); return; }
        played += ms;
        if (sudden && played >= length && !fade) { stop("whole"); return; }
        auto f = flags();
        if (played > 200) f |= scene::kSceneCamera;
        const bool may = (f & scene::kSceneCamera) && !shut() && !(peek<uint32_t>(data + cs::off::Scene_Flags) & cs::kSceneFixed);
        held = button && may ? held + ms : 0;                  // the window opens and the button fills it
        if (held > 800) f |= cs::kAsked;
        if ((f & cs::kAsked) && (f & scene::kSceneCamera)) { fade += ms; f |= 0x2000; }
        set(man + scene::off::Man_Flags, f);
        if (fade > 700 || played >= length) {
            if (played >= length) fade = 0;
            closing = true;
            set(ins() + cs::off::Ins_Flags, peek<uint32_t>(ins() + cs::off::Ins_Flags) | cs::kInsOver);
        }
    }
};

struct Pc {
    Game g;
    std::unique_ptr<cs::Skips> skips;
    cs::Grip grip;
    int32_t mission = kGarage;
    uint32_t load = 1;
    bool button{}, note{}, out{}, line = true;                 // out: on the sortie of the squad
    unsigned notes{};
    uint64_t id{};
    std::map<cs::Grip::Did, unsigned> did;
    void go(int32_t to, bool squad = true) { g.stop("gone"); mission = to; ++load; out = squad && to != kGarage; }
};
struct Net {
    std::mt19937 dice{7};
    double lost{}, twice{};
    uint64_t slow = 20;
    struct Letter { uint64_t at, from; size_t to; std::vector<uint8_t> bytes; };
    std::vector<Letter> way;
    unsigned sent{};
    void post(uint64_t now, uint64_t from, size_t to, const std::vector<uint8_t>& b) {
        std::uniform_real_distribution<> d(0, 1);
        CHECK(b.size() <= 1100);
        for (int k = 0; k < (d(dice) < twice ? 2 : 1); ++k) {
            ++sent;
            if (d(dice) >= lost) way.push_back({now + 5 + uint64_t(d(dice) * double(slow)), from, to, b});
        }
    }
};
struct Party {
    std::vector<std::unique_ptr<Pc>> pc;
    Net net;
    uint64_t ms = 5000;
    size_t host = 0;
    unsigned runs = 100;
    explicit Party(size_t n) {
        for (size_t i = 0; i < n; ++i) {
            pc.push_back(std::make_unique<Pc>());
            pc[i]->id = 1000 + i;
            pc[i]->skips = std::make_unique<cs::Skips>(++runs);
        }
        run(500);
    }
    Pc& operator[](size_t i) { return *pc[i]; }
    void frame() {
        ms += 11;
        for (size_t i = net.way.size(); i-- > 0;)
            if (net.way[i].at <= ms) {
                const auto l = std::move(net.way[i]);
                net.way.erase(net.way.begin() + std::ptrdiff_t(i));
                if (pc[l.to]->line) (void)pc[l.to]->skips->hear(l.from, l.from == pc[host]->id, l.bytes);
            }
        for (size_t i = 0; i < pc.size(); ++i) {
            auto& p = *pc[i];
            std::vector<uint64_t> others;
            if (p.out && p.line) for (size_t k = 0; k < pc.size(); ++k) if (k != i && pc[k]->out && pc[k]->line) others.push_back(pc[k]->id);
            const auto seen = cs::look(p.g);
            CHECK(seen.known && seen.film.has_value() == (p.g.number != 0));
            const bool there = pc.size() > 1 && p.line;
            const auto want = p.skips->step({p.mission, p.load, p.mission == kGarage, p.id, there ? pc[host]->id : 0, others, p.button}, seen, ms);
            ++p.did[p.grip.step(p.g, seen, want)];
            if (want.note && !p.note) ++p.notes;
            p.note = want.note;
            if (const auto b = p.skips->packet()) for (const auto id : others) net.post(ms, p.id, size_t(id - 1000), *b);
            p.g.update(11, p.button);
        }
    }
    void run(uint64_t t) { for (const auto end = ms + t; ms < end;) frame(); }
    void sortie(int32_t m = kMission) { for (auto& p : pc) p->go(m); }
    void home() { for (auto& p : pc) p->go(kGarage); run(3000); }
    void play(int32_t n, uint64_t length) { for (auto& p : pc) p->g.play(n, length); }
};

void hostSkips(size_t n, double lost, uint64_t slow) {
    Party r(n);
    r.net.lost = lost; r.net.twice = lost; r.net.slow = slow;
    r.sortie();
    r.run(2000);
    r.play(kOpening, 60000);
    // A friend holds the button: it stays, and is told why.
    r[n - 1].button = true;
    r.run(6000);
    for (size_t i = 0; i < n; ++i) CHECK(r[i].g.number == kOpening && !(r[i].g.flags() & cs::kAsked) && r[i].g.shut() == (i != 0));
    CHECK(r[n - 1].notes == 1 && r[n - 1].note && !r[0].note);
    r[n - 1].button = false;
    r.run(3500);
    CHECK(!r[n - 1].note);
    // The host does: the same one ends everywhere, with the game's own fade.
    r[0].button = true;
    r.run(1000);
    r[0].button = false;
    CHECK(r[0].g.flags() & cs::kAsked);
    r.run(lost > 0 ? 9000 : 1500);
    for (size_t i = 0; i < n; ++i) CHECK(!r[i].g.number && r[i].g.last == "skipped" && r[i].g.ended == 1);
    // The next one is a new decision, and nobody skips it: whole everywhere, though not at the same moment.
    r.run(2000);
    for (size_t i = n; i-- > 0;) { r[i].g.play(kMiddle, 12000); r.run(700); }
    r.run(16000);
    for (size_t i = 0; i < n; ++i) CHECK(!r[i].g.number && r[i].g.last == "whole" && r[i].g.ended == 2);
    for (size_t i = 1; i < n; ++i) CHECK(r[i].did[cs::Grip::Did::asked] == 1);
    CHECK(!r[0].g.writes);                                     // nothing at all on the host
}
void lateFriend() {
    // Skipped while a friend still loads: over as soon as it begins there.
    Party r(3);
    r[0].go(kMission); r[1].go(kMission);
    r.run(3000);
    r[0].g.play(kOpening, 60000); r[1].g.play(kOpening, 60000);
    r.run(1000);
    r[0].button = true; r.run(2000); r[0].button = false;
    r.run(500);
    CHECK(!r[0].g.number && !r[1].g.number);
    r.run(15000);
    r[2].go(kMission);
    r.run(4000);
    r[2].g.play(kOpening, 60000);
    r.run(2000);
    CHECK(!r[2].g.number && r[2].g.last == "skipped" && r[2].g.lasted < 1700);
    // It ends by itself on the host, and a friend is far behind: a moment later there, too.
    r[0].g.play(kMiddle, 8000);
    r.run(6000);
    r[1].g.play(kMiddle, 8000);                                // 6 s behind
    r.run(1000);
    r[2].g.play(kMiddle, 8000);                                // 7 s
    r.run(1000 + 200);
    CHECK(!r[0].g.number && r[1].g.number && r[2].g.number);
    r.run(4500);
    CHECK(!r[1].g.number && !r[2].g.number && r[1].g.last == "skipped" && r[2].g.last == "skipped" && r[0].g.last == "whole");
    // The host begins one later than a friend does, and skips it: both.
    r[1].g.play(kEnding, 60000);
    r.run(5000);
    r[0].g.play(kEnding, 60000);
    r.run(3000);
    CHECK(r[1].g.number && r[1].g.shut());
    r[0].button = true; r.run(2500); r[0].button = false;
    CHECK(!r[0].g.number && !r[1].g.number);
    // Every load forgets: the third PC, still in the one before, keeps what it is to end.
    CHECK(r[2].g.ended == 2);
}
void endsByItself(bool sudden) {
    // Nobody skips. A friend that is a little behind sees all of it, one far behind 3 s more, whether or not the host's PC has seen it marked as ended.
    Party r(3);
    r.sortie();
    r.run(2000);
    r[0].g.sudden = sudden;
    r[0].g.play(kMiddle, 12000);
    r.run(2000);
    r[1].g.play(kMiddle, 12000);
    r.run(6000);
    r[2].g.play(kMiddle, 12000);
    r.run(4100);
    CHECK(!r[0].g.number && r[0].g.last == "whole" && r[1].g.number && r[2].g.number);
    r.run(2700);
    CHECK(!r[1].g.number && r[1].g.last == "whole" && r[1].did[cs::Grip::Did::asked] == 0);
    CHECK(r[2].g.number && !(r[2].g.flags() & cs::kAsked) && r[2].g.shut());
    r.run(1500);
    CHECK(!r[2].g.number && r[2].g.last == "skipped" && r[2].did[cs::Grip::Did::asked] == 1);
}
void hostGoes(bool silent) {
    Party r(3);
    r.sortie();
    r.run(2000);
    r.play(kOpening, 90000);
    r.run(3000);
    CHECK(r[1].g.shut() && r[2].g.shut());
    // Its line breaks: gone from the squad, or only nothing more to hear.
    if (silent) r.net.lost = 1; else r[0].line = false;
    r.run(silent ? 11000 : 100);
    CHECK(!r[1].g.shut() && !r[2].g.shut() && !r[1].note);
    // Everybody for oneself now, also the one the squad has made its leader since.
    if (!silent) r.host = 1;
    r[1].button = true; r.run(2000); r[1].button = false;
    CHECK(!r[1].g.number && r[1].g.last == "skipped" && r[2].g.number);
    r.run(4000);
    CHECK(r[2].g.number && !r[2].g.shut());
    if (silent) {                                              // heard again: the rule is back
        r.net.lost = 0;
        r.run(1500);
        CHECK(r[2].g.shut());
        r[2].button = true; r.run(3000); r[2].button = false;
        CHECK(r[2].g.number && r[2].notes == 1);
        return;
    }
    r[2].button = true; r.run(2000); r[2].button = false;
    CHECK(!r[2].g.number);
    // The next sortie has a host again, the new one.
    r[1].go(kGarage); r[2].go(kGarage);
    r.run(3000);
    r[1].go(kOther); r[2].go(kOther);
    r.run(2000);
    r[1].g.play(kOpening, 60000); r[2].g.play(kOpening, 60000);
    r.run(1500);
    CHECK(!r[1].g.shut() && r[2].g.shut());
    r[1].button = true; r.run(3000);
    CHECK(!r[1].g.number && !r[2].g.number);
}
void hostStaysAway() {
    Party r(2);
    r[1].go(kMission);
    r[0].out = true;                                           // in the sortie, but its game does not get there
    r.net.lost = 1;
    r.run(2000);
    r[1].g.play(kOpening, 200000);
    r.run(20000);
    CHECK(r[1].g.shut());
    r.run(40000);
    CHECK(!r[1].g.shut());
    r[1].button = true; r.run(2000);
    CHECK(!r[1].g.number);
}
void hostIsHome() {
    // The host has left the ending behind and stands in the garage: a friend may skip it.
    Party r(2);
    r.sortie();
    r.run(2000);
    r.play(kEnding, 60000);
    r.run(1000);
    r[0].go(kGarage);
    r.run(200);
    CHECK(r[1].g.number && !r[1].g.shut());
    r[1].button = true; r.run(2000);
    CHECK(!r[1].g.number && r[1].g.last == "skipped");
}
void otherHost() {
    // The lobby has another host in the next sortie (2026-12-27, 1:49): he skips for all, and the one of before does not any more. For that
    // the garage in between has to be known, also when the game keeps the number of the last mission there (mission_progress.hpp).
    Party r(4);
    r.sortie(); r.run(2000);
    r.play(kOpening, 60000); r.run(1000);
    r[0].button = true; r.run(2500); r[0].button = false; r.run(1000);
    for (size_t i = 0; i < 4; ++i) CHECK(!r[i].g.number && r[i].g.last == "skipped");
    r.home();
    r.host = 1;
    r.sortie(); r.run(2000);
    r.play(kOpening, 60000); r.run(1000);
    for (size_t i = 0; i < 4; ++i) CHECK(r[i].g.number && r[i].g.shut() == (i != 1));
    r[0].button = true; r.run(3000); r[0].button = false;
    CHECK(r[0].g.number && !(r[0].g.flags() & cs::kAsked));
    r[1].button = true; r.run(2500); r[1].button = false; r.run(1500);
    for (size_t i = 0; i < 4; ++i) CHECK(!r[i].g.number && r[i].g.last == "skipped");
}
void onceMore() {
    Party r(2);
    r.sortie();
    r.run(2000);
    r.play(kOpening, 10000);
    r.run(1000);
    r[0].button = true; r.run(2500); r[0].button = false;
    CHECK(!r[0].g.number && !r[1].g.number);
    r.run(5000);
    // Both begin again, the friend a little sooner: what was skipped in the last attempt does not count.
    r[1].go(kMission);
    r.run(200);
    r[1].g.play(kOpening, 10000);
    r.run(1500);
    r[0].go(kMission);
    r.run(300);
    r[0].g.play(kOpening, 10000);
    r.run(13000);
    CHECK(r[0].g.last == "whole" && r[1].g.last == "whole" && !r[0].g.number && !r[1].g.number);
    // Only the friend begins again: the host is past the opening, so it is not kept long.
    r[1].go(kMission);
    r.run(500);
    r[1].g.play(kOpening, 10000);
    r.run(6000);
    CHECK(!r[1].g.number && r[1].g.last == "skipped" && r[1].g.lasted > 3500);
    // Home and out to the same mission: again nothing of before.
    r.home();
    r[1].go(kMission);
    r.run(2000);
    r[1].g.play(kOpening, 9000);
    r.run(1000);
    r[0].go(kMission);
    r.run(2000);
    r[0].g.play(kOpening, 9000);
    r.run(12000);
    CHECK(r[0].g.last == "whole" && r[1].g.last == "whole");
    // The game of the host was started anew: it counts from the beginning, and is heard.
    r.home();
    r[0].skips = std::make_unique<cs::Skips>(++r.runs);
    r[0].load = 1;
    r.sortie();
    r.run(2000);
    r.play(kOpening, 60000);
    r.run(1000);
    r[0].button = true; r.run(3000); r[0].button = false;
    CHECK(!r[0].g.number && !r[1].g.number);
}
void notForSkipping() {
    // By its data, or because the game itself has shut it: neither is touched, and nobody is told anything.
    for (const bool data : {true, false}) {
        Party r(2);
        r.sortie();
        r.run(2000);
        for (auto& p : r.pc) p->g.play(kOpening, 9000, data, !data);
        if (!data) { r[0].g.set(r[0].g.ins() + cs::off::Ins_Fixed, uint8_t{0}); r[0].button = true; }
        r[1].button = true;
        r.run(4000);
        CHECK(r[1].g.number && (data || r[1].g.shut()));
        CHECK(r[1].did[cs::Grip::Did::asked] == 0 && !(r[1].g.flags() & cs::kAsked) && (!data || !r[1].notes));
        r.run(7000);
        CHECK(!r[1].g.number && r[1].g.last == "whole");
        CHECK(!r[1].g.writes);
    }
}
void alone() {
    Party r(1);
    const auto skip = [&](int32_t mission) {
        r[0].go(mission, false);
        r.run(1000);
        r[0].g.play(kOpening, 60000);
        r.run(500);
        r[0].button = true; r.run(2000); r[0].button = false;
        CHECK(!r[0].g.number && r[0].g.last == "skipped");
    };
    skip(kMission); skip(kGarage); skip(9100);
    CHECK(!r[0].g.writes && !r.net.sent);
    // In a squad, but in a mission or an AC TEST of one's own.
    Party s(2);
    for (auto& p : s.pc) p->go(9100, false);
    s.run(1000);
    s.play(kOpening, 60000);
    s.run(500);
    s[1].button = true; s.run(2000);
    CHECK(!s[1].g.number && s[0].g.number && !s[0].g.writes && !s[1].g.writes && !s.net.sent);
    // The others go home, one stays: it may.
    Party t(2);
    t.sortie();
    t.run(2000);
    t[1].g.play(kOpening, 60000);
    t.run(1000);
    CHECK(t[1].g.shut());
    t[0].go(kGarage);
    t.run(100);
    CHECK(!t[1].g.shut());
}
void nextInItsPlace() {
    // The new cutscene lies where an old one was, and the game has shut that one itself: it stays shut.
    Game g;
    cs::Grip grip;
    using Did = cs::Grip::Did;
    g.play(kOpening, 60000); g.update(300, false);
    CHECK(grip.step(g, cs::look(g), {.shut = true}) == Did::shut && g.shut());
    CHECK(grip.step(g, cs::look(g), {.shut = true}) == Did::nothing);
    g.stop("gone");
    CHECK(grip.step(g, cs::look(g), {.shut = true}) == Did::nothing);
    ++g.made; g.play(kMiddle, 60000, false, true); g.update(300, false);
    CHECK(grip.step(g, cs::look(g), {}) == Did::nothing && g.shut());
    CHECK(grip.step(g, cs::look(g), {.end = true}) == Did::nothing && !(g.flags() & cs::kAsked));
    // Unreadable for a moment: nothing is done, and nothing forgotten.
    g.stop("gone"); g.play(kEnding, 60000); g.update(300, false);
    CHECK(grip.step(g, cs::look(g), {.shut = true}) == Did::shut);
    g.set(g.ins(), uintptr_t{1});
    CHECK(!cs::look(g).known && grip.step(g, cs::look(g), {}) == Did::nothing && g.shut());
    g.set(g.ins(), g.image + cs::rva::InsVtable);
    CHECK(grip.step(g, cs::look(g), {}) == Did::opened && !g.shut());
    CHECK(grip.step(g, cs::look(g), {.shut = true, .end = true}) == Did::asked && (g.flags() & cs::kAsked) && (g.flags() & scene::kSceneCamera));
    CHECK(grip.step(g, cs::look(g), {.shut = true, .end = true}) == Did::nothing && !g.shut());
    // It ends by itself while it is shut: left as it is, and the next one is shut anew.
    g.stop("gone"); g.play(kMiddle, 1000); g.update(300, false);
    CHECK(grip.step(g, cs::look(g), {.shut = true}) == Did::shut);
    g.update(800, false);
    const auto writes = g.writes;
    CHECK(cs::look(g).film && cs::look(g).film->over);
    for (const cs::Do want : {cs::Do{}, cs::Do{.shut = true}, cs::Do{.end = true}, cs::Do{.shut = true, .end = true}})
        CHECK(grip.step(g, cs::look(g), want) == Did::nothing && g.writes == writes && g.shut());
    g.update(16, false);
    CHECK(!g.number && g.last == "whole" && grip.step(g, cs::look(g), {.shut = true}) == Did::nothing);
    g.play(kEnding, 60000); g.update(300, false);
    CHECK(!g.shut() && grip.step(g, cs::look(g), {.shut = true}) == Did::shut && g.shut());
}
void badPackets() {
    cs::Skips host(1), guest(2);
    const std::array<uint64_t, 1> a{2}, b{1};
    const cs::Look none{true, {}};
    (void)host.step({kMission, 3, false, 1, 1, a, false}, none, 100000);
    (void)guest.step({kMission, 3, false, 2, 1, b, false}, none, 100000);
    CHECK(!guest.packet());
    const auto p = host.packet();
    CHECK(p && !host.packet() && (*p)[0] == cs::kSkip && (*p)[1] == cs::kVersion);
    CHECK(guest.hear(1, true, *p) && !guest.hear(1, false, *p) && !guest.hear(0, true, *p));
    for (size_t n = 0; n < p->size(); ++n) CHECK(!guest.hear(1, true, std::span(*p).first(n)));
    auto x = *p;
    x.push_back(0); CHECK(!guest.hear(1, true, x));
    x = *p; x[0] = 0x54; CHECK(!guest.hear(1, true, x));
    x = *p; x[1] = 9; CHECK(!guest.hear(1, true, x));
    x = *p; x.back() = 200; CHECK(!guest.hear(1, true, x));
    std::mt19937 dice(3);
    for (int i = 0; i < 20000; ++i) {
        std::vector<uint8_t> junk(dice() % 90);
        for (auto& c : junk) c = uint8_t(dice());
        if (junk.size() > 1) { junk[0] = cs::kSkip; junk[1] = cs::kVersion; }
        (void)guest.hear(1, true, junk);
    }
}
}  // namespace

int main() {
    for (size_t n = 2; n <= 4; ++n) { hostSkips(n, 0, 20); hostSkips(n, .4, 900); }
    lateFriend();
    endsByItself(false); endsByItself(true);
    hostGoes(false); hostGoes(true);
    hostStaysAway();
    hostIsHome();
    otherHost();
    onceMore();
    notForSkipping();
    alone();
    nextInItsPlace();
    badPackets();
    std::puts("coop skip ok");
    return 0;  // coop_two_pcs calls this main by another name
}
