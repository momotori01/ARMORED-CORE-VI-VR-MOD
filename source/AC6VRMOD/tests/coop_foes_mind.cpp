// What the enemies are up to, from the leader's PC to the others': the packets alone, and two or more PCs with the fake
// game of coop_foes_game.hpp over a bad line.
#include "coop_foes_game.hpp"
#include "coop_foes_mind.hpp"
#include <random>

namespace {
using cf::MindLink;
using cf::SharedMinds;
constexpr int32_t kMission = 2010;
cf::Key key(int n) { return {uint64_t(0x1000 + n), 30201212, 0}; }

// Every one is told, at once when it is new and again later, however many there are.
void tells() {
    SharedMinds host, guest;
    host.begin(kMission, 5, 1000); guest.begin(kMission, 9, 1000);
    for (int i = 0; i < 200; ++i) host.set(key(i), uint8_t(i % 9));
    uint64_t now = 1000;
    unsigned sent = 0;
    for (; now < 1200; now += 16) if (const auto p = host.packet(now)) { ++sent; CHECK(p->size() <= 1100 && guest.hear(1, *p, now)); }
    CHECK(sent >= 3 && sent <= 5);
    for (int i = 0; i < 200; ++i) CHECK(guest.told(key(i)) && guest.told(key(i))->state == i % 9);
    // Nothing new: twice a second. One that has changed: at once, and again, for the case that one is lost.
    for (; now < 3000; now += 16) (void)host.packet(now);
    sent = 0;
    for (const auto end = now + 4000; now < end; now += 16) sent += host.packet(now).has_value();
    CHECK(sent >= 7 && sent <= 9);
    host.set(key(150), 8);
    (void)host.packet(now += 50);                              // lost
    const auto p = host.packet(now += 50);
    CHECK(p && guest.hear(1, *p, now) && guest.told(key(150))->state == 8);
    // Twice, and in the wrong order.
    host.set(key(3), 1); const auto a = host.packet(now += 50);
    host.set(key(3), 8); const auto b = host.packet(now += 50);
    CHECK(a && b && guest.hear(1, *b, now) && guest.hear(1, *a, now) && guest.hear(1, *b, now) && guest.told(key(3))->state == 8);
    host.drop(key(3));
    for (const auto end = now + 4000; now < end; now += 16) if (const auto q = host.packet(now)) CHECK(guest.hear(1, *q, now));
    CHECK(guest.told(key(3))->state == 8);
}
// The mission is tried again by all: what the leader still tells of the try before does not count.
void again() {
    SharedMinds host, guest;
    host.begin(kMission, 5, 1000); guest.begin(kMission, 9, 1000);
    host.set(key(1), 8);
    const auto old = host.packet(1000);
    CHECK(old && guest.hear(1, *old, 1000) && guest.told(key(1)));
    guest.begin(kMission, 10, 2000);                           // first here
    CHECK(!guest.told(key(1)) && !guest.hear(1, *old, 2050) && !guest.told(key(1)));
    host.begin(kMission, 6, 3000);
    host.set(key(1), 0);
    const auto fresh = host.packet(3000);
    CHECK(fresh && guest.hear(1, *fresh, 3050) && guest.told(key(1))->state == 0);
    host.begin(kMission, 7, 9000);                             // first there
    host.set(key(1), 1);
    const auto third = host.packet(9000);
    CHECK(third && guest.hear(1, *third, 9000) && !guest.hear(1, *fresh, 9050) && guest.told(key(1))->state == 1);
    // Only the own PC has loaded it again: the leader's try goes on, and counts after a while.
    guest.begin(kMission, 11, 20000);
    CHECK(!guest.hear(1, *third, 20100) && guest.hear(1, *third, 20000 + SharedMinds::kTogether) && guest.told(key(1))->state == 1);
    // Loaded twice before the leader is heard again: what it told before the first of them still does not count.
    guest.begin(kMission, 12, 60000); guest.begin(kMission, 13, 61000);
    CHECK(!guest.hear(1, *third, 62000) && !guest.told(key(1)));
    host.begin(kMission, 8, 63000);
    host.set(key(1), 0);
    const auto fourth = host.packet(63000);
    CHECK(fourth && guest.hear(1, *fourth, 63050) && guest.told(key(1))->state == 0);
    // Another pilot leads now: with the same number of its load by chance, and a PC that was started later.
    SharedMinds next;
    next.begin(kMission, 8, 500);
    next.set(key(1), 8);
    const auto later = next.packet(500);
    CHECK(later && guest.hear(2, *later, 64000) && guest.told(key(1))->state == 8);
    // Another mission, and what is broken.
    SharedMinds other;
    other.begin(kMission + 1, 5, 0);
    CHECK(!other.hear(1, *third, 1));
    guest.begin(kMission + 1, 14, 65000); guest.begin(kMission, 15, 66000);   // nothing is left of the first time
    CHECK(guest.hear(1, *third, 66050));
    SharedMinds none;
    CHECK(!none.hear(1, *third, 1));                              // in the garage
    for (size_t n = 0; n < third->size(); ++n) CHECK(!guest.hear(1, {third->data(), n}, 60000));
    auto bad = *third; bad.push_back(0); CHECK(!guest.hear(1, bad, 60000));
    bad = *third; bad.back() = 9; CHECK(!guest.hear(1, bad, 60000));
}

struct Pc {
    Game g;
    MindLink link;
    std::vector<uintptr_t> foes;
    std::vector<cf::Reinforcements::Replica> copies;
    std::vector<uint32_t> wants;                               // what its own AI decides, while it runs
    uint32_t load{};
    bool writes{true};
    static uintptr_t s(uintptr_t c) { return c + 0xB0000; }
    uint32_t state(size_t i) const { return g.peek<uint32_t>(s(foes[i]) + cf::off::Mind_Now); }
    uint32_t was(size_t i) const { return g.peek<uint32_t>(s(foes[i]) + cf::off::Mind_Before); }
    bool runs(size_t i) const { return g.peek<uint8_t>(foes[i] + 0x50000 + cf::off::Ctrl_Runs) == 0xF; }
    void stop(size_t i) { g.poke<uint8_t>(foes[i] + 0x50000 + cf::off::Ctrl_Runs, 7); }
    void think(uintptr_t c) {
        g.block(c + 0x50000, 0x200); g.poke<uint64_t>(c + 0x50000 + cf::off::Ctrl_Model, c + 0x60000);
        g.poke<uint8_t>(c + 0x50000 + cf::off::Ctrl_Runs, 0xF);
        g.block(c + 0x90000, 0x200); g.block(c + 0xA0000, 0x2400); g.block(s(c), 0x400);
        g.poke<uint64_t>(c + cf::off::Chr_Think, c + 0x90000); g.poke<uint64_t>(c + 0x90000 + cf::off::Think_Ai, c + 0xA0000);
        g.poke<uint64_t>(c + 0xA0000 + cf::off::Ai_Mind, s(c)); g.poke<uint64_t>(s(c), g.base() + cf::rva::MindVtable);
        foes.push_back(c); wants.push_back(0);
    }
    void update() {
        g.update();
        for (size_t i = 0; i < foes.size(); ++i) if (runs(i) && state(i) != wants[i]) {
            g.poke<uint32_t>(s(foes[i]) + cf::off::Mind_Before, state(i)); g.poke<uint32_t>(s(foes[i]) + cf::off::Mind_Now, wants[i]);
        }
    }
};
struct Mail { uint64_t due; int from, to; std::vector<uint8_t> bytes; };
struct Squad {
    std::vector<std::unique_ptr<Pc>> pc;
    std::vector<Mail> mail;
    std::mt19937 rng;
    double loss;
    uint64_t now = 5000;
    std::vector<std::pair<int, size_t>> order;                 // what changed, on which PC
    Squad(int n, int foes, double bad, unsigned seed, bool copies = false, bool stopped = true) : rng(seed), loss(bad) {
        for (int i = 0; i < n; ++i) {
            auto& p = *pc.emplace_back(std::make_unique<Pc>());
            p.load = 11 + 7 * i;
            for (int k = 0; k < foes; ++k) p.think(p.g.spawn(30201212, 30, 3020, 1000, {float(10 * k), 0, 50}));
            if (copies) for (int k = 0; k < foes; ++k) {
                const auto c = p.g.spawn(30201212, 30, 3020, 1000, {float(10 * k), 0, 56}, -1, true);
                p.copies.push_back({p.g.peek<uint64_t>(p.foes[k] + cf::off::Chr_Handle), p.g.peek<uint64_t>(c + cf::off::Chr_Handle), c});
                p.think(c);
            }
            if (i && stopped) for (size_t k = 0; k < p.foes.size(); ++k) p.stop(k);
            p.g.update(); p.g.update(); p.g.update();
        }
    }
    double chance() { return std::uniform_real_distribution<>(0, 1)(rng); }
    void run(int frames, const std::function<void(int)>& play = {}) {
        for (int f = 0; f < frames; ++f, now += 16) {
            if (play) play(f);
            for (int i = 0; i < int(pc.size()); ++i) {
                auto& p = *pc[i];
                p.update();
                std::vector<uint32_t> is;
                for (size_t k = 0; k < p.foes.size(); ++k) is.push_back(p.state(k));
                p.link.update(p.g, {kMission, p.load, i == 0, p.copies, p.writes}, now);
                unsigned changed = 0;
                for (size_t k = 0; k < p.foes.size(); ++k) if (p.state(k) != is[k]) { ++changed; order.push_back({i, k}); CHECK(p.was(k) == is[k]); }
                CHECK(changed <= 1);                           // the leader's game is only read, the others' in small steps
                CHECK(i || !changed);
                for (auto& b : p.link.packets(now)) {
                    CHECK(i == 0 && b.size() <= 1100);
                    for (int to = 1; to < int(pc.size()); ++to) if (chance() >= loss) mail.push_back({now + 20 + rng() % 120, i, to, b});
                }
            }
            for (size_t k = 0; k < mail.size();) if (mail[k].due <= now) {
                (void)pc[mail[k].to]->link.hear(uint64_t(mail[k].from) + 1, mail[k].from == 0, mail[k].bytes, now);
                mail[k] = std::move(mail.back()); mail.pop_back();
            } else ++k;
        }
    }
};
void follows() {
    for (const double loss : {0., .3}) for (const bool copies : {false, true}) {
        Squad s(3, 40, loss, 7, copies);
        auto& host = *s.pc[0];
        s.run(60);
        for (int i = 1; i < 3; ++i) CHECK(s.pc[i]->link.counts().foes == host.foes.size() && !s.pc[i]->link.counts().written);
        // One after the other in a second: all have it soon, in the same order.
        const auto n = host.foes.size();
        s.run(int(n), [&](int f) { host.wants[(size_t(f) * 7) % n] = 8; });
        s.run(400);
        for (const auto& p : s.pc) for (size_t k = 0; k < n; ++k) CHECK(p->state(k) == 8);
        if (!loss) for (int i = 1; i < 3; ++i) {
            std::vector<size_t> at;
            for (const auto& [on, k] : s.order) if (on == i) at.push_back(k);
            CHECK(at.size() == n);
            // Told every 64 ms, and a packet may overtake two others: what comes together may be in another order.
            std::vector<size_t> place(n);
            for (size_t j = 0; j < n; ++j) place[at[j]] = j;
            for (size_t j = 0; j + 14 < n; ++j) CHECK(place[(j * 7) % n] < place[((j + 14) * 7) % n]);
        }
        // They come to rest again, and some search.
        for (size_t k = 0; k < n; ++k) host.wants[k] = k % 3 ? 0u : 5u;
        s.run(400);
        for (const auto& p : s.pc) for (size_t k = 0; k < n; ++k) CHECK(p->state(k) == (k % 3 ? 0u : 5u));
        for (int i = 1; i < 3; ++i) { const auto c = s.pc[i]->link.counts(); CHECK(!c.other && !c.runs && !c.refused && c.written >= n + n / 3); }
    }
}
// The script took the enemy back and showed it again. On the leader's PC both copies had been made before, on the other only the
// first: the new ones, 3 and 4, are the same ones all the same.
void secondCopies() {
    Squad s(2, 1, 0, 3);
    for (int i = 0; i < 2; ++i) {
        auto& p = *s.pc[i];
        const auto original = p.g.peek<uint64_t>(p.foes[0] + cf::off::Chr_Handle);
        for (uint32_t gone = 1; gone <= (i ? 1u : 2u); ++gone) p.copies.push_back({original, mem::kNoHandle, 0, gone, gone});
        for (uint32_t number = 3; number <= 4; ++number) {
            const auto c = p.g.spawn(30201212, 30, 3020, 1000, {float(6 * number), 0, 50}, -1, true);
            p.copies.push_back({original, p.g.peek<uint64_t>(c + cf::off::Chr_Handle), c, number, number - 2});
            p.think(c);
            if (i) p.stop(p.foes.size() - 1);
        }
        p.g.update(); p.g.update(); p.g.update();
    }
    s.run(60);
    auto& host = *s.pc[0];
    host.wants[1] = 8; host.wants[2] = 5;
    s.run(200);
    CHECK(s.pc[1]->state(0) == 0 && s.pc[1]->state(1) == 8 && s.pc[1]->state(2) == 5);
}
// "Exactly one of the group fights": the moment is there on every PC, although both changes may come with one packet.
void exactlyOne() {
    for (unsigned seed = 1; seed < 20; ++seed) {
        Squad s(2, 4, .3, seed);
        s.run(60);
        bool seen = false;
        s.run(200, [&](int f) {
            if (f == 3) s.pc[0]->wants[1] = 8;
            if (f == 4) s.pc[0]->wants[2] = 8;
            unsigned n = 0; for (size_t k = 0; k < 4; ++k) n += s.pc[1]->state(k) == 8;
            seen |= n == 1;
        });
        CHECK(seen && s.pc[1]->state(1) == 8 && s.pc[1]->state(2) == 8);
    }
}
// Nothing is written where the AI runs, where it is switched off, into one that is not out yet, or into something else.
void leavesAlone() {
    Squad runs(2, 5, 0, 3, false, false);
    const auto w = runs.pc[1]->g.writes;
    runs.run(60, [&](int) { runs.pc[0]->wants[2] = 8; });
    CHECK(runs.pc[1]->g.writes == w && runs.pc[1]->link.counts().other == 1 && runs.pc[1]->link.counts().runs == 1 && runs.pc[1]->state(2) == 0);

    Squad off(2, 5, 0, 3);
    off.pc[1]->writes = false;
    const auto v = off.pc[1]->g.writes;
    off.run(60, [&](int) { off.pc[0]->wants[2] = 8; });
    CHECK(off.pc[1]->g.writes == v && off.pc[1]->link.counts().other == 1 && !off.pc[1]->link.counts().runs && !off.pc[1]->link.counts().written);
    off.pc[1]->writes = true;
    off.run(2);
    CHECK(off.pc[1]->state(2) == 8 && off.pc[1]->link.counts().written == 1 && off.pc[1]->g.writes == v + 2);

    Squad s(2, 5, 0, 3);
    auto& p = *s.pc[1];
    const auto cell = p.g.peek<uint64_t>(p.foes[2] + cf::off::Chr_Place);
    const auto flags = p.g.peek<uint8_t>(uintptr_t(cell) + cf::off::Place_Flags);
    p.g.poke<uint8_t>(uintptr_t(cell) + cf::off::Place_Flags, uint8_t(flags | 1));
    p.g.poke<uint64_t>(Pc::s(p.foes[3]), p.g.base() + 0x37ACCC8);              // another kind of object
    p.g.poke<uint64_t>(p.foes[4] + cf::off::Chr_Think, 0);
    s.run(60, [&](int) { for (auto& to : s.pc[0]->wants) to = 8; });
    CHECK(p.state(0) == 8 && p.state(1) == 8 && p.state(2) == 0 && p.state(3) == 0 && p.state(4) == 0);
    p.g.poke<uint8_t>(uintptr_t(cell) + cf::off::Place_Flags, flags);          // it comes out: at once
    s.run(1);
    CHECK(p.state(2) == 8);
    // The game refuses: counted, and tried again.
    s.pc[0]->wants[0] = 1;
    p.g.refuse = Pc::s(p.foes[0]) + cf::off::Mind_Now;
    s.run(30);
    CHECK(p.state(0) == 8 && p.link.counts().refused > 3);
    p.g.refuse = 0;
    s.run(2);
    CHECK(p.state(0) == 1);
    // Not from the leader, or to the leader.
    SharedMinds x; x.begin(kMission, 99, 0); x.set(key(1), 8);
    const auto b = x.packet(50);
    CHECK(b && !p.link.hear(1, false, *b, s.now) && !s.pc[0]->link.hear(1, true, *b, s.now) && !p.link.hear(1, true, {}, s.now));
}
}

int main() {
    tells();
    again();
    follows();
    secondCopies();
    exactlyOne();
    leavesAlone();
    std::puts("coop foes mind: ok");
}
