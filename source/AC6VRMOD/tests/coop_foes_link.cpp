// Two or more PCs, each with the fake game of coop_foes_game.hpp, over a bad line: an enemy that is destroyed on one is
// destroyed on all, the enemies stay together, and nothing else in the games is touched.
#include "coop_foes_game.hpp"
#include "coop_foes_link.hpp"
#include <random>
#include <set>

namespace {
using cf::FoeLink;
constexpr int32_t kMission = 2010;
constexpr uint64_t kFriendHandle = 0xFFFFFFFF13B0007Full;
struct Pc {
    Game g;
    FoeLink link;
    cf::HitWatch hits;
    std::function<float(const cf::Foe&)> factor;
    uintptr_t me{};
    std::vector<uintptr_t> foes;
    std::map<uintptr_t, int> dying;
    std::set<uintptr_t> gone, held;                            // held: never under AP 1
    std::map<uintptr_t, int32_t> second;                       // the AP of its second form
    uint32_t load{};
    bool loading = false, scene = false;                       // no world; a world, but no fight that counts
    std::vector<cf::Reinforcements::Replica> copies;
    uint64_t myHandle() const { return g.peek<uint64_t>(me + cf::off::Chr_Handle); }
    int32_t ap(size_t i) const { return gone.contains(foes[i]) ? 0 : g.peek<int32_t>(foes[i] + 0x20000 + cf::off::Data_Ap); }
    // A shield like the Ice Worm's: never comes back.
    void shield(size_t i, float most) {
        const auto s = foes[i] + 0x80000;
        g.block(s, 0x100); g.poke<uint64_t>(foes[i] + 0x10000 + cf::off::Mod_Shield, s); g.poke<uint64_t>(s, g.base() + cf::rva::ShieldVtable);
        g.poke<float>(s + cf::off::Shield_Most, most); g.poke<float>(s + cf::off::Shield_Now, most);
        g.poke<uint64_t>(s + cf::off::Shield_Uses, s + cf::off::Shield_Row);
    }
    float left(size_t i) const { return g.peek<float>(foes[i] + 0x80000 + cf::off::Shield_Now); }
    void chip(size_t i, float by, uint64_t who) { g.hit(&hits, foes[i], who, [&] { g.poke<float>(foes[i] + 0x80000 + cf::off::Shield_Now, std::max(0.f, left(i) - by)); }); }
    mem::Vec3 at(size_t i) const { return g.place(foes[i]); }
    void hit(size_t i, int32_t by, uint64_t who) {
        if (gone.contains(foes[i]) || ap(i) <= 0) return;
        g.hit(&hits, foes[i], who, [&] { g.poke<int32_t>(foes[i] + 0x20000 + cf::off::Data_Ap, std::max(0, ap(i) - by)); });
    }
    // The part where the game notes what an effect has done to the AP, and a repair kit.
    void notes(size_t i) {
        const auto part = foes[i] + 0x90000;
        g.block(part, 0x300); g.poke<uint64_t>(foes[i] + 0x10000 + cf::off::Mod_Strain, part); g.poke<uint64_t>(part, g.base() + cf::rva::StrainVtable);
    }
    void note(size_t i, int32_t kit) { if (g.at(foes[i] + 0x90000, 8)) g.poke<cf::Effect>(foes[i] + 0x90000 + cf::off::Part_Effect, {ap(i), ap(i) - std::min(ap(i) + kit, whole(i))}); }
    int32_t whole(size_t i) const { return g.peek<int32_t>(foes[i] + 0x20000 + cf::off::Data_ApMax); }
    void mend(size_t i, int32_t kit) { note(i, kit); g.poke<int32_t>(foes[i] + 0x20000 + cf::off::Data_Ap, std::min(ap(i) + kit, whole(i))); }
    // Held as Bosses does it: a flag of the enemy.
    void hold(std::set<uintptr_t> now) {
        for (const auto c : held) g.poke<uint8_t>(c + 0x20000 + cf::off::Data_Floors, 0);
        for (const auto c : held = std::move(now)) g.poke<uint8_t>(c + 0x20000 + cf::off::Data_Floors, 1);
    }
    // The rule of the game: the last hit destroys it, or the mark (Game::update). The wreck goes off the map a second later.
    void update() {
        g.update();
        for (const auto c : held) if (g.peek<int32_t>(c + 0x20000 + cf::off::Data_Ap) <= 0) g.poke<int32_t>(c + 0x20000 + cf::off::Data_Ap, 1);
        for (auto& [c, ap] : second) if (ap && dying[c] == 30) { g.poke<int32_t>(c + 0x20000 + cf::off::Data_Ap, ap); ap = 0; dying[c] = 0; }
        for (const auto c : foes) if (!gone.contains(c) && g.down(c) && ++dying[c] > 60) {
            const auto place = g.peek<uint64_t>(c + cf::off::Chr_Place);
            g.poke<uint64_t>(uintptr_t(place), 0);
            g.poke<uint8_t>(uintptr_t(place) + cf::off::Place_State, 0);   // and is out no more (seen in the game, 2026-12-26)
            gone.insert(c);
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
    unsigned handled = 0;
    bool scripts = false;                                      // the packet of the scripts, too, which says all the time in what load one is
    Squad(int n, int foes, double bad, unsigned seed, bool copies = false) : rng(seed), loss(bad) {
        for (int i = 0; i < n; ++i) {
            auto& p = *pc.emplace_back(std::make_unique<Pc>());
            p.load = 11 + 7 * i;
            for (int k = 0; k < foes; ++k) p.foes.push_back(p.g.spawn(30201212, 30, 3020, 1000, {float(10 * k), 0, 50}));
            if (copies) for (int k = 0; k < foes; ++k) {
                const auto c = p.g.spawn(30201212, 30, 3020, 1000, {float(10 * k), 0, 56}, -1, true);
                p.foes.push_back(c);
                p.copies.push_back({p.g.peek<uint64_t>(p.foes[k] + cf::off::Chr_Handle), p.g.peek<uint64_t>(c + cf::off::Chr_Handle)});
            }
            // The own AC is no enemy: outside the sets of the map.
            p.me = 0x7FF500000000;
            p.g.block(p.me, 0x5000); p.g.block(p.me + 0x10000, 0x400); p.g.block(p.me + 0x30000, 0x100);
            p.g.poke<uint64_t>(p.me, p.g.base() + mem::rva::PlayerInsVtable); p.g.poke<uint64_t>(p.me + cf::off::Chr_Handle, 0xFFFFFFFF13800000ull);
            p.g.poke<uint64_t>(p.me + mem::off::Chr_Modules, p.me + 0x10000); p.g.poke<uint64_t>(p.me + 0x10000 + mem::off::Mod_Physics, p.me + 0x30000);
            p.g.poke<float>(p.me + 0x30000 + mem::off::Phys_Orientation + 12, 1.f);
            p.g.poke<uint64_t>(Game::wcm + mem::off::WCM_LocalPlayer, p.me);
            for (const auto c : p.foes) p.g.poke<uint64_t>(c + cf::off::Chr_LastAttacker, mem::kNoHandle);
            p.g.update(); p.g.update(); p.g.update();
        }
    }
    double chance() { return std::uniform_real_distribution<>(0, 1)(rng); }
    void run(int frames, const std::function<void(int)>& play = {}) {
        static constexpr uint64_t friends[]{kFriendHandle};
        for (int f = 0; f < frames; ++f, now += 16) {
            if (play) play(f);
            for (int i = 0; i < int(pc.size()); ++i) {
                auto& p = *pc[i];
                p.update();
                if (!p.loading && !p.scene) {
                    FoeLink::Frame frame{kMission, p.load, i == 0, friends, p.copies, false, &p.hits, p.factor};
                    frame.self = 100 + uint64_t(i);
                    p.link.update(p.g, frame, now);
                }
                for (auto& b : p.link.packets(p.loading ? 0 : p.load, now)) {
                    CHECK(b.size() <= 1100);
                    for (int to = 0; to < int(pc.size()); ++to) if (to != i && chance() >= loss) mail.push_back({now + 20 + rng() % 120, i, to, b});
                }
            }
            if (scripts && f % 6 == 0) for (int i = 0; i < int(pc.size()); ++i) if (!pc[i]->loading) for (int to = 0; to < int(pc.size()); ++to) if (to != i) {
                std::vector<uint8_t> b{coopscript::kHelp, coopscript::kVersion};
                const auto add = [&](auto v) { b.resize(b.size() + sizeof(v)); std::memcpy(b.data() + b.size() - sizeof(v), &v, sizeof(v)); };
                add(uint32_t(0)); add(int32_t(kMission)); add(uint32_t(pc[i]->load));
                CHECK(coopscript::whereOf(b) && coopscript::whereOf(b)->load == pc[i]->load);
                mail.push_back({now + 20 + rng() % 120, i, to, b});
            }
            for (size_t k = 0; k < mail.size();) if (mail[k].due <= now) {
                handled += pc[mail[k].to]->link.hear(100 + uint64_t(mail[k].from), mail[k].from == 0, mail[k].bytes, now);
                mail[k] = std::move(mail.back()); mail.pop_back();
            } else ++k;
        }
    }
    void same() const { for (size_t i = 0; i < pc[0]->foes.size(); ++i) for (const auto& p : pc) CHECK(p->ap(i) == pc[0]->ap(i)); }
};

// The goal: one is shot down on the second PC only, and is gone on both. The same the other way round, with copies.
void together() {
    for (const double loss : {0., .3}) for (const bool copies : {false, true}) {
        Squad s(2, 5, loss, 7, copies);
        s.run(30);
        s.run(60, [&](int f) { if (f % 6 == 0) s.pc[1]->hit(2, 120, s.pc[1]->myHandle()); });    // 10 shots of 120: destroyed there
        CHECK(s.pc[1]->ap(2) == 0);
        s.run(200);
        for (const auto& p : s.pc) CHECK(p->ap(2) == 0 && p->gone.contains(p->foes[2]));
        const size_t last = s.pc[0]->foes.size() - 1;
        s.run(60, [&](int f) { if (f % 6 == 0) s.pc[0]->hit(last, 120, s.pc[0]->myHandle()); });
        s.run(200);
        for (const auto& p : s.pc) { CHECK(p->gone.contains(p->foes[last]) && p->gone.size() == 2); for (size_t i = 0; i < last; ++i) CHECK(i == 2 || p->ap(i) == 1000); }
        CHECK(s.pc[0]->link.counts().destroyed == 2 && s.pc[1]->link.counts().destroyed == 2 && !s.pc[0]->link.counts().refused);
        s.same();
    }
}
// Both shoot at the same ones; a friend's AC hits on the own PC, too, and that is given back.
void shares() {
    for (unsigned seed = 1; seed <= 6; ++seed) {
        Squad s(2 + int(seed % 3), 12, .25, seed);
        std::vector<int64_t> truth(12);
        s.run(20);
        s.run(1500, [&](int f) {
            for (size_t i = 0; i < 12; ++i) for (auto& p : s.pc) {
                if (s.chance() > .02) continue;
                if (f % 2) { const auto before = p->ap(i); p->hit(i, 17 + int(s.rng() % 40), p->myHandle()); truth[i] += before - p->ap(i); }
                else if (p->ap(i) > 60) p->hit(i, 1 + int(s.rng() % 50), kFriendHandle);
            }
        });
        s.run(400);
        s.same();
        int dead = 0;
        for (size_t i = 0; i < 12; ++i) { CHECK(s.pc[0]->ap(i) == std::max<int64_t>(0, 1000 - truth[i])); dead += s.pc[0]->ap(i) == 0; }
        CHECK(dead > 0 && s.pc[0]->link.counts().given > 0);
    }
}
float apart(const Pc& a, const Pc& b, size_t i);
// Each PC's enemies walk by themselves; the others follow the leader's.
void walks() {
    Squad s(3, 8, .2, 3);
    s.pc[2]->g.place(s.pc[2]->foes[7], {400, 30, 50});                       // far off: put there at once
    s.run(600, [&](int f) { for (int i = 0; i < 3; ++i) for (size_t k = 0; k < 8; ++k) {
        const auto c = s.pc[i]->foes[k]; auto p = s.pc[i]->g.place(c);
        p.x += .05f * std::sin(float(f) / 60 + float(k) + 2.f * float(i)); p.z += .05f * std::cos(float(f) / 45 + float(i * k)); s.pc[i]->g.place(c, p); } });
    float most = 0;
    for (size_t k = 0; k < 8; ++k) for (int i = 1; i < 3; ++i) { const auto a = s.pc[0]->at(k), b = s.pc[i]->at(k); most = std::max(most, std::hypot(a.x - b.x, a.z - b.z)); }
    CHECK(most < 3.f && s.pc[2]->link.counts().put >= 1 && s.pc[1]->link.counts().moved > 0 && s.pc[0]->link.counts().moved == 0);
    std::printf("walks: apart at most %.1f m\n", most);
}
// An enemy AC and a boss, fast, and flown by their own AI on every PC. At the friends they stay near the leader's, and go there
// smoothly: also when the leader's PC is slow, with four pilots and with a bad line (BACKLOG 209).
void nimble() {
    const auto& boss = *std::find_if(cf::kBosses.begin(), cf::kBosses.end(), [](const cf::Kind& k) { return k.npc == 41000100; });
    for (const int n : {2, 4}) for (const int slow : {1, 8}) for (const float speed : {30.f, 90.f}) {
        Squad s(n, 1, .1, 40);
        for (auto& p : s.pc) {
            p->foes.push_back(p->g.spawn(10201000, 10201000, 0, 9000, {60, 20, 50}, 10200000));
            p->foes.push_back(p->g.spawn(boss.npc, boss.think, boss.model, 9000, {-60, 40, 50}));
            for (const auto c : p->foes) p->g.poke<uint64_t>(c + cf::off::Chr_LastAttacker, mem::kNoHandle);
            p->g.update(); p->g.update(); p->g.update();
        }
        std::map<std::pair<int, size_t>, mem::Vec3> was;
        float jerk = 0, off = 0;
        std::vector<unsigned> put(n);                          // before they followed: each PC's own AI had flown them far apart
        s.run(1500, [&](int f) {
            s.pc[0]->scene = f % slow != 0;                    // its game is updated once in so many frames only
            if (f == 200) for (int i = 0; i < n; ++i) put[i] = unsigned(s.pc[i]->link.counts().put);
            for (int i = 0; i < n; ++i) for (size_t k = 1; k < 3; ++k) {
                const auto c = s.pc[i]->foes[k]; const auto is = s.pc[i]->at(k);
                if (i && f > 200) {                            // what we have done to it since its own AI moved it
                    const auto& w = was[{i, k}];
                    const auto l = s.pc[0]->at(k);
                    jerk = std::max(jerk, std::hypot(is.x - w.x, is.y - w.y, is.z - w.z));
                    off = std::max(off, std::hypot(is.x - l.x, is.y - l.y, is.z - l.z));
                }
                const float t = float(f) * .016f * speed / 40 + 1.7f * float(i) + float(k), go = speed * .016f;
                const mem::Vec3 to{is.x + go * std::cos(t), is.y + .3f * go * std::sin(1.3f * t), is.z + go * std::sin(t)};
                s.pc[i]->g.place(c, to);
                was[{i, k}] = to;
            }
        });
        std::printf("nimble: %d PCs, the leader's updated every %d ms, %.0f m/s: moved at most %.2f m at once, off %.1f m, put %u + %u, moved %u\n", n, slow * 16, double(speed), double(jerk), double(off), put[1], unsigned(s.pc[1]->link.counts().put) - put[1], unsigned(s.pc[1]->link.counts().moved));
        CHECK(jerk < speed * .05f && off < speed * .6f + 1);
        for (int i = 1; i < n; ++i) CHECK(s.pc[i]->link.counts().put == put[i] && s.pc[i]->link.counts().moved > 1000);
    }
    // Another part of the map: at once, and once.
    Squad s(2, 0, 0, 41);
    for (auto& p : s.pc) { p->foes.push_back(p->g.spawn(10201000, 10201000, 0, 9000, {60, 20, 50}, 10200000)); p->g.poke<uint64_t>(p->foes[0] + cf::off::Chr_LastAttacker, mem::kNoHandle); p->g.update(); p->g.update(); p->g.update(); }
    s.run(60);
    s.pc[0]->g.place(s.pc[0]->foes[0], {900, 20, 50});
    s.run(60);
    std::printf("far away at once: apart %.2f m, put %u, moved %u\n", double(apart(*s.pc[0], *s.pc[1], 0)), unsigned(s.pc[1]->link.counts().put), unsigned(s.pc[1]->link.counts().moved));
    CHECK(apart(*s.pc[0], *s.pc[1], 0) < 1.1f && s.pc[1]->link.counts().put >= 1 && s.pc[1]->link.counts().put <= 2);
}
// What goes to one friend a second with as many enemies as one packet holds.
void amount() {
    Squad s(2, 40, 0, 42);
    s.run(60);
    size_t bytes = 0, packets = 0;
    const auto from = s.now;
    for (; s.now < from + 10000; s.now += 16) {
        auto& p = *s.pc[0];
        p.update();
        FoeLink::Frame frame{kMission, p.load, true, {}, {}, false, &p.hits, {}};
        frame.self = 100;
        p.link.update(p.g, frame, s.now);
        for (const auto& b : p.link.packets(p.load, s.now)) { bytes += b.size(); ++packets; }
    }
    std::printf("amount: 40 enemies, to one friend %.1f kB and %.0f packets a second\n", double(bytes) / 10000, double(packets) / 10);
    CHECK(bytes / 10 < 12000);
}
// Not out yet on the second PC: untouched until it is, then it gets what was missed.
void early() {
    Squad s(2, 3, 0, 5);
    const auto place = s.pc[1]->g.peek<uint64_t>(s.pc[1]->foes[1] + cf::off::Chr_Place);
    s.pc[1]->g.poke<uint8_t>(uintptr_t(place) + cf::off::Place_Flags, 5);
    s.run(30);
    s.run(60, [&](int f) { if (f % 6 == 0) s.pc[0]->hit(1, 60, s.pc[0]->myHandle()); });
    s.run(100);
    CHECK(s.pc[0]->ap(1) == 400 && s.pc[1]->ap(1) == 1000);
    s.pc[1]->g.poke<uint8_t>(uintptr_t(place) + cf::off::Place_Flags, 4);
    s.run(100);
    CHECK(s.pc[1]->ap(1) == 400);
}
// The mission is loaded again by both: whole enemies, and the old sums do not come back.
void again() {
    Squad s(2, 4, .1, 9);
    s.run(30);
    s.run(30, [&](int f) { if (f % 10 == 0) s.pc[0]->hit(0, 200, s.pc[0]->myHandle()); });
    s.run(100);
    CHECK(s.pc[1]->ap(0) == 400);
    for (auto& p : s.pc) { p->load += 1; for (const auto c : p->foes) p->g.poke<int32_t>(c + 0x20000 + cf::off::Data_Ap, 1000); }
    s.run(300);
    for (const auto& p : s.pc) CHECK(p->ap(0) == 1000);
}
// One of a pair is held at AP 1 until the other one has fallen; the friend's PC has let it go already.
void pair() {
    Squad s(2, 2, .1, 4);
    s.pc[1]->hold({s.pc[1]->foes[0]});
    s.run(30);
    s.run(120, [&](int f) { if (f % 10 == 0) s.pc[0]->hit(0, 200, s.pc[0]->myHandle()); });
    s.run(150);
    CHECK(s.pc[0]->gone.contains(s.pc[0]->foes[0]) && s.pc[1]->ap(0) <= 1 && !s.pc[1]->gone.contains(s.pc[1]->foes[0]));
    s.pc[1]->hold({});
    s.run(120);
    CHECK(s.pc[1]->gone.contains(s.pc[1]->foes[0]) && s.pc[0]->ap(1) == 1000 && s.pc[1]->ap(1) == 1000);
}
// A boss with a second form: destroyed once by both, whole again on both, and fought on together.
void forms() {
    Squad s(2, 2, .1, 6);
    for (auto& p : s.pc) p->second[p->foes[0]] = 800;
    s.run(30);
    s.run(120, [&](int f) { if (f % 10 == 0 && f < 60) s.pc[1]->hit(0, 200, s.pc[1]->myHandle()); });
    s.run(100);
    for (const auto& p : s.pc) CHECK(p->ap(0) == 800 && !p->second.at(p->foes[0]));
    s.run(20, [&](int f) { if (f == 0) s.pc[0]->hit(0, 300, s.pc[0]->myHandle()); if (f == 9) s.pc[1]->hit(0, 100, s.pc[1]->myHandle()); });
    s.run(100);
    for (const auto& p : s.pc) CHECK(p->ap(0) == 400);
}
// The game of the second PC takes no AP for a while: what is due then comes afterwards, all of it and only once.
void late() {
    Squad s(2, 3, .1, 12);
    s.run(30);
    auto& p = *s.pc[1];
    for (const size_t i : {0u, 1u}) {
        p.g.refuse = p.foes[i] + 0x20000 + cf::off::Data_Ap;
        s.run(60, [&](int f) { if (f % 6 == 0) s.pc[0]->hit(i, i ? 40 : 120, s.pc[0]->myHandle()); });  // the first one is destroyed there
        s.run(60);
        CHECK(p.ap(i) == 1000 && p.link.counts().refused > 0);
        p.g.refuse = 0;
        s.run(1, [&](int) { if (i) p.hit(i, 70, p.myHandle()); });
        s.run(200);
        CHECK(s.pc[0]->ap(i) == (i ? 530 : 0));
        s.same();
    }
    CHECK(p.gone.contains(p.foes[0]) && p.link.counts().destroyed == 1);
    // A friend's hit here that cannot be given back at once.
    p.g.refuse = p.foes[2] + 0x20000 + cf::off::Data_Ap;
    s.run(1, [&](int) { p.g.hit(&p.hits, p.foes[2], kFriendHandle, [&] { p.g.refuse = 0; p.g.poke<int32_t>(p.foes[2] + 0x20000 + cf::off::Data_Ap, 900); p.g.refuse = p.foes[2] + 0x20000 + cf::off::Data_Ap; }); });
    s.run(20);
    CHECK(p.ap(2) == 900);
    p.g.refuse = 0;
    s.run(5);
    CHECK(p.ap(2) == 1000);
    s.same();
}
// Shot down, and its wreck gone, while this PC did not count (a scene, nobody else there): the friends hear of it all the same.
void meanwhile() {
    Squad s(2, 3, .1, 13);
    s.run(30);
    s.pc[0]->scene = true;
    s.run(200, [&](int f) { if (f < 60 && f % 6 == 0) s.pc[0]->hit(1, 120, s.pc[0]->myHandle()); if (f == 70) s.pc[0]->hit(2, 300, s.pc[0]->myHandle()); });
    CHECK(s.pc[0]->gone.contains(s.pc[0]->foes[1]) && s.pc[1]->ap(1) == 1000 && s.pc[1]->ap(2) == 1000);
    s.pc[0]->scene = false;
    s.run(200);
    CHECK(s.pc[1]->gone.contains(s.pc[1]->foes[1]) && s.pc[1]->ap(2) == 700);
    s.same();
}
// Everybody starts again, and one PC takes much longer to load than another: nothing of the try before is left anywhere.
void slowly() {
    Squad s(3, 4, .1, 14);
    s.run(30);
    s.run(60, [&](int f) { if (f % 6 == 0) { s.pc[0]->hit(0, 60, s.pc[0]->myHandle()); s.pc[2]->hit(1, 90, s.pc[2]->myHandle()); } });
    s.run(100);
    s.same();
    CHECK(s.pc[0]->ap(0) == 400 && s.pc[0]->ap(1) == 100);
    for (auto& p : s.pc) p->loading = true;
    const auto ready = [&](size_t i) { auto& p = *s.pc[i]; p.load += 1; p.loading = false; for (const auto c : p.foes) p.g.poke<int32_t>(c + 0x20000 + cf::off::Data_Ap, 1000); };
    s.run(400);
    ready(0);
    s.run(600, [&](int f) { if (f == 100) s.pc[0]->hit(2, 200, s.pc[0]->myHandle()); });
    ready(1);
    s.run(2400);                                               // 45 s behind the first one
    for (size_t i = 0; i < 2; ++i) CHECK(s.pc[i]->ap(0) == 1000 && s.pc[i]->ap(1) == 1000 && s.pc[i]->ap(2) == 800);
    ready(2);
    s.run(1500, [&](int f) { if (f == 100) s.pc[2]->hit(3, 100, s.pc[2]->myHandle()); });
    s.same();
    CHECK(s.pc[2]->ap(0) == 1000 && s.pc[2]->ap(1) == 1000 && s.pc[2]->ap(2) == 800 && s.pc[0]->ap(3) == 900);
}
// A hit is known one update before its AP is seen, or after it: that is no repair, and the last hit still counts for all.
void beside() {
    for (const bool first : {true, false}) {
        Squad s(2, 0, 0, 15);
        for (auto& p : s.pc) {
            p->foes.push_back(p->g.spawn(10201000, 10201000, 0, 20000, {0, 0, 50}, 10200000));
            for (int i = 0; i < 3; ++i) p->g.update();
            p->factor = [](const cf::Foe&) { return 2.5f; };
        }
        s.run(30);
        auto& p = *s.pc[0];
        const auto ap = p.foes[0] + 0x20000 + cf::off::Data_Ap;
        const cf::HitWatch::Hit hit{{{}, 1500, 0.f}, p.g.peek<uint64_t>(p.foes[0] + cf::off::Chr_Handle), p.myHandle()};
        for (int k = 0; k < 5; ++k) {
            s.run(1, [&](int) { if (first) p.hits.add(hit); else p.g.poke<int32_t>(ap, p.ap(0) - 1500); });
            s.run(1, [&](int) { if (first) p.g.poke<int32_t>(ap, p.ap(0) - 1500); else p.hits.add(hit); });
            s.run(60);
        }
        for (const auto& q : s.pc) CHECK(q->ap(0) == 20000 - 5 * 1500 && !q->link.counts().repaired);
    }
}
// The shield of a boss: what both take off it is off on both, and it breaks on both. The AP stays.
void shields() {
    Squad s(2, 2, .2, 8);
    for (auto& p : s.pc) p->shield(0, 7000);
    s.run(30);
    s.run(100, [&](int f) { if (f % 20 == 0) s.pc[f / 20 % 2]->chip(0, 1000, s.pc[f / 20 % 2]->myHandle()); });
    s.run(150);
    for (const auto& p : s.pc) CHECK(std::fabs(p->left(0) - 2000) < 1);
    s.run(1, [&](int) { s.pc[1]->chip(0, 500, kFriendHandle); });       // the friend's AC here: given back
    CHECK(std::fabs(s.pc[1]->left(0) - 2000) < 1);
    s.run(60, [&](int f) { if (f % 20 == 0) s.pc[0]->chip(0, 900, s.pc[0]->myHandle()); });
    s.run(150);
    for (const auto& p : s.pc) CHECK(p->left(0) <= 0 && p->ap(0) == 1000 && p->ap(1) == 1000);
}
// The other bosses with a shield (NpcParam +0x3EC): it comes back, also after it broke, and while it stands next to no AP is
// lost. Played by the rules of the game (0x1408A1040) on every PC by itself. Whoever shoots, the boss falls for all, and no
// later than in a sortie of one with the guns of all.
struct Guarded { float most, back, pause, broken, stands, through; int32_t ap; };
struct Fight { double end = 0; std::vector<int> breaks; };
Fight fight(const Guarded& b, int n, double loss, unsigned seed, const std::vector<float>& guns, const char* what) {
    constexpr uint32_t kBack = 0x64, kBackBroken = 0x68, kStands = 0x78;
    Squad s(n, 2, loss, seed);
    Fight out;
    out.breaks.assign(size_t(n), 0);
    std::vector<double> shot(static_cast<size_t>(n)), puppet(static_cast<size_t>(n)), fell(static_cast<size_t>(n));
    for (auto& p : s.pc) {
        const auto c = p->foes[0], d = c + 0x80000;
        p->shield(0, b.most);
        p->g.poke<float>(d + kBack, b.back); p->g.poke<float>(d + kBackBroken, b.stands / std::max(.5f, b.broken)); p->g.poke<float>(d + kStands, b.stands);
        p->g.poke<float>(d + cf::off::Shield_Pause, b.pause); p->g.poke<float>(d + cf::off::Shield_PauseBroken, b.broken);
        for (const auto at : {cf::off::Data_Ap, cf::off::Data_ApMax, cf::off::Data_ApBase}) p->g.poke<int32_t>(c + 0x20000 + at, b.ap);
    }
    const auto hit = [&](Pc& p, float by, uint64_t who) {
        const bool up = p.g.peek<uint8_t>(p.foes[0] + 0x80000 + cf::off::Shield_State) != 1 && p.left(0) > 0;
        // A hit starts the wait before it comes back (0x1408A1A00, 0x1408A1BB0).
        if (up) { p.chip(0, by, who); const auto wait = p.foes[0] + 0x80000 + cf::off::Shield_Wait; p.g.poke(wait, std::max(p.g.peek<float>(wait), b.pause)); }
        p.hit(0, std::max(1, int32_t(by * (up ? b.through : 1.f))), who);
    };
    s.run(30);                                                 // the link has begun: before that nobody shoots
    for (int f = 0; f < 60 * 900; ++f) {
        s.run(1, [&](int) {
            for (size_t i = 0; i < size_t(n); ++i) {
                auto& p = *s.pc[i];
                if (p.gone.contains(p.foes[0]) || p.ap(0) <= 0) { if (!fell[i]) fell[i] = double(s.now); continue; }
                const auto d = p.foes[0] + 0x80000;
                auto left = p.g.peek<float>(d + cf::off::Shield_Wait), v = p.left(0);
                auto state = p.g.peek<uint8_t>(d + cf::off::Shield_State);
                if (left >= 0) p.g.poke(d + cf::off::Shield_Wait, left -= .016f);
                if (left <= 0) v = std::min(v + .016f * p.g.peek<float>(d + (state == 1 ? kBackBroken : kBack)), b.most);
                const auto next = uint8_t(state == 1 ? (v < b.stands ? 1 : 2) : v <= 0 ? 1 : 2);
                if (next == 1 && state != 1) { p.g.poke(d + cf::off::Shield_Wait, b.broken); ++out.breaks[i]; }
                p.g.poke(d + cf::off::Shield_Now, v); p.g.poke(d + cf::off::Shield_State, next);
                const double t = double(s.now) / 1000;
                if (guns[i] > 0 && t >= shot[i]) { shot[i] = t + .1; hit(p, guns[i], p.myHandle()); }
                // What the friend's AC does here: about the same, and it does not count.
                else if (n > 1 && t >= puppet[i]) { puppet[i] = t + .13; hit(p, guns[(i + 1) % size_t(n)] * .8f, kFriendHandle); }
            }
        });
        if (std::all_of(fell.begin(), fell.end(), [](double t) { return t > 0; })) break;
    }
    const auto [first, last] = std::minmax_element(fell.begin(), fell.end());
    if (!(*first > 0) || *last - *first > 1500) {
        std::fprintf(stderr, "%s, %d PCs, seed %u:", what, n, seed);
        for (size_t i = 0; i < size_t(n); ++i) std::fprintf(stderr, " [fell %.1f AP %d shield %.0f broken %d]", fell[i] / 1000, s.pc[i]->ap(0), s.pc[i]->left(0), out.breaks[i]);
        std::fprintf(stderr, "\n");
    }
    CHECK(*first > 0 && *last - *first <= 1500);
    for (const auto& p : s.pc) CHECK(p->ap(1) == 1000);
    out.end = (*last - 5000) / 1000;
    return out;
}
void guarded() {
    static constexpr struct { const char* name; Guarded b; } kinds[]{
        {"1000, 50/s", {1000, 50, 2, 3, 500, .05f, 40000}}, {"2800, 400/s", {2800, 400, 5, 5, 2800, .1f, 60000}},
        {"4500, 50/s", {4500, 50, .5f, 4, 2250, .05f, 60000}}, {"5000, 500/s", {5000, 500, 1, 10, 5000, .1f, 60000}},
        {"6050, 75/s", {6050, 75, 2, 0, 1000, .01f, 60000}}};
    for (const auto& k : kinds) for (int n = 2; n <= 4; ++n) for (unsigned seed = 1; seed <= 4; ++seed) for (const bool all : {true, false}) {
        std::vector<float> guns(size_t(n), all ? 90.f : 0.f);
        if (!all) guns[seed % size_t(n)] = 180;
        float sum = 0;
        for (const auto g : guns) sum += g;
        const auto one = fight(k.b, 1, 0, seed, {sum}, k.name), us = fight(k.b, n, seed % 2 ? .25 : 0, seed, guns, k.name);
        const auto [least, most] = std::minmax_element(us.breaks.begin(), us.breaks.end());
        if (seed == 1) std::printf("shield %s, %d PCs, %s: %.0f s, broken %d to %d times; one with the same guns %.0f s, %d times\n", k.name, n, all ? "all shoot" : "one shoots", us.end, *least, *most, one.end, one.breaks[0]);
        CHECK(*most - *least <= 1 && us.end <= one.end * 1.35 + 5);
    }
}
// An enemy AC repairs itself on every PC when its own mind says so. Each repair is worth more, as its AP is, and all get as
// many as the one that did it most often. Afterwards everybody has the same AP, and it falls for all at once.
void repairs() {
    constexpr int32_t kAp = 20000, kKit = 6000, kKits = 3;
    for (int n = 2; n <= 4; ++n) for (unsigned seed = 1; seed <= 8; ++seed) {
        const float much = n == 2 ? 2.5f : n == 3 ? 4.f : 6.f;
        const auto whole = int32_t(kAp * much);
        Squad s(n, 0, seed % 2 ? .2 : 0, seed);
        for (auto& p : s.pc) {
            p->foes.push_back(p->g.spawn(10201000, 10201000, 0, whole, {0, 0, 50}, 10200000));
            for (int i = 0; i < 3; ++i) p->g.update();
            p->factor = [much](const cf::Foe&) { return much; };
            if (seed > 4) p->notes(0);
        }
        std::vector<int> used(static_cast<size_t>(n)), wait(static_cast<size_t>(n));
        int64_t truth = 0;
        const auto play = [&](int hit) { return [&, hit](int) {
            for (size_t i = 0; i < size_t(n); ++i) {
                auto& p = *s.pc[i];
                if (p.ap(0) <= 0) continue;
                if (hit && s.chance() < .1) { const auto before = p.ap(0); p.hit(0, hit + int(s.rng() % 200), p.myHandle()); truth += before - p.ap(0); }
                if (hit && s.chance() < .1 && p.ap(0) > 2 * hit + 400) p.hit(0, hit + int(s.rng() % 200), kFriendHandle);
                if (p.ap(0) > 0 && p.ap(0) < whole * 3 / 10 && used[i] < kKits && ++wait[i] > int(s.rng() % 120)) {
                    ++used[i]; wait[i] = 0;
                    p.mend(0, kKit);
                }
            }
        }; };
        const int32_t each = 100 * int32_t(much);
        s.run(30);                                             // the link has begun: before that nobody shoots
        for (int part = 0; part < 60; ++part) {
            s.run(100, play(each));
            s.run(120, play(0));
            s.same();
            const auto most = *std::max_element(used.begin(), used.end());
            CHECK(s.pc[0]->ap(0) == std::max<int64_t>(0, whole + int64_t(most) * int32_t(std::lround(kKit * much)) - truth));
            if (s.pc[0]->ap(0) <= 0) break;
        }
        for (const auto& p : s.pc) CHECK(p->ap(0) == 0 && p->link.counts().destroyed == 1);
        CHECK(*std::max_element(used.begin(), used.end()) > 0);
    }
}
// The game notes a kit: it counts for what it was, also between hits and when it fills the AP up, and nothing else counts.
void noted() {
    Squad s(2, 0, 0, 15);
    for (auto& p : s.pc) {
        p->foes.push_back(p->g.spawn(10201000, 10201000, 0, 50000, {0, 0, 50}, 10200000));
        for (int i = 0; i < 3; ++i) p->g.update();
        p->factor = [](const cf::Foe&) { return 2.f; };
        p->notes(0);
        p->note(0, -300);                                      // from before
    }
    s.run(30);
    auto& p = *s.pc[0];
    int32_t ap = 50000;
    unsigned kits = 0;
    const auto all = [&] { s.run(60); for (const auto& q : s.pc) CHECK(q->ap(0) == ap); CHECK(p.link.counts().repaired == kits); };
    s.run(1, [&](int) { p.hit(0, 40000, p.myHandle()); }); ap -= 40000; all();
    s.run(1, [&](int) { p.mend(0, 5000); }); ap += 10000; ++kits; all();
    s.run(1, [&](int) { p.mend(0, 5000); p.hit(0, 4900, p.myHandle()); }); ap += 10000 - 4900; ++kits; all();
    s.run(1, [&](int) { p.hit(0, 6000, p.myHandle()); p.mend(0, 5000); }); ap += 10000 - 6000; ++kits; all();
    // Seen in the note first.
    s.run(1, [&](int) { p.note(0, 5000); });
    s.run(1, [&](int) { p.g.poke<int32_t>(p.foes[0] + 0x20000 + cf::off::Data_Ap, p.ap(0) + 5000); }); ap += 10000; ++kits; all();
    // A script gives it AP on both PCs: that is no kit. Neither is an effect that burns.
    s.run(1, [&](int) { for (auto& q : s.pc) q->g.poke<int32_t>(q->foes[0] + 0x20000 + cf::off::Data_Ap, q->ap(0) + 3000); }); ap += 3000; all();
    // Up to the brim: not beyond it.
    s.run(1, [&](int) { p.mend(0, 30000); }); ap = 50000; ++kits; all();
    // Held at AP 1, it uses two kits there, one after the other: the game's note is the same both times.
    for (auto& q : s.pc) q->hold({q->foes[0]});
    for (int i = 0; i < 2; ++i) {
        s.run(1, [&](int) { p.hit(0, 60000, p.myHandle()); });
        s.run(60);
        for (const auto& q : s.pc) CHECK(q->ap(0) == 1);
        s.run(1, [&](int) { p.mend(0, 5000); }); ++kits;
        s.run(60);
        for (const auto& q : s.pc) CHECK(std::abs(q->ap(0) - 10001) <= 1);
        CHECK(p.link.counts().repaired == kits);
    }
}
// The game has only the enemies out that are within a kilometre of the own pilot. `out`: it is, on that PC.
void lets(Pc& p, size_t i, bool out) { p.g.poke<uint8_t>(uintptr_t(p.g.peek<uint64_t>(p.foes[i] + cf::off::Chr_Place)) + cf::off::Place_Flags, out ? 4 : 5); }
float apart(const Pc& a, const Pc& b, size_t i) { const auto p = a.at(i), q = b.at(i); return std::hypot(p.x - q.x, p.z - q.z); }
// The enemies of a PC go after the pilot of that PC: another way on each.
void chases(Squad& s, int frames, const std::function<void(int)>& also = {}) {
    s.run(frames, [&](int f) {
        if (also) also(f);
        for (int i = 0; i < int(s.pc.size()); ++i) if (!s.pc[i]->scene && !s.pc[i]->loading) for (size_t k = 0; k < s.pc[i]->foes.size(); ++k) {
            auto p = s.pc[i]->at(k);
            p.x += .04f * std::cos(2.f * float(i) + float(k)); p.z += .04f * std::sin(2.f * float(i) + float(k));
            s.pc[i]->g.place(s.pc[i]->foes[k], p);
        }
    });
}
// What the mission's own people take off it is not told of yet when the friends' part brings it down.
void bothAtOnce() {
    for (int n = 2; n <= 4; ++n) for (const int later : {0, 1, 2}) {
        Squad s(n, 2, 0, 32);
        s.run(30);
        s.loss = 1;
        s.run(60, [&](int f) { if (!f) s.pc[1]->hit(0, 900, s.pc[1]->myHandle()); });
        unsigned heard = 0;
        for (int i = 0; i < 100 && !heard; ++i, s.now += 16) for (auto& b : s.pc[1]->link.packets(s.pc[1]->load, s.now)) heard += s.pc[0]->link.hear(101, false, b, s.now);
        CHECK(heard);
        s.loss = .1;
        s.run(400, [&](int f) { if (f == later) s.pc[0]->hit(0, 100, 0x1234); });
        for (const auto& p : s.pc) CHECK(p->ap(0) == 0 && p->ap(1) == 1000);
    }
}
// The host is kilometres behind (2026-12-26): two friends fight enemies that are not out on its PC. They stay together all
// the same. When the host comes near, its enemies go to where the fight is, not the fight to where they stood; then it leads.
void ahead() {
    for (const unsigned seed : {4u, 5u, 6u}) {
        Squad s(3, 4, .2, seed);
        for (size_t k = 0; k < 4; ++k) lets(*s.pc[0], k, false);
        chases(s, 1200);                                       // 19 s: they walk 48 m, each its own way
        for (size_t k = 0; k < 4; ++k) {
            CHECK(apart(*s.pc[1], *s.pc[2], k) < 4);           // the one with the lower number says where
            CHECK(apart(*s.pc[0], *s.pc[1], k) > 30);          // where it stood: nobody has seen it here
        }
        CHECK(s.pc[0]->link.counts().foes == 0 && s.pc[0]->link.counts().waiting == 4 && !s.pc[0]->link.counts().tells);
        CHECK(s.pc[1]->link.counts().tells == 4 && s.pc[2]->link.counts().follows == 4 && s.pc[1]->link.counts().put == 0);
        // The host comes near. Two of them have been hit.
        s.pc[1]->hit(0, 300, s.pc[1]->myHandle()); s.pc[2]->hit(0, 200, s.pc[2]->myHandle()); s.pc[2]->hit(3, 5000, s.pc[2]->myHandle());
        s.run(60);
        CHECK(s.pc[1]->ap(0) == 500 && s.pc[2]->ap(0) == 500 && s.pc[1]->ap(3) == 0 && s.pc[0]->ap(0) == 1000);
        for (size_t k = 0; k < 4; ++k) lets(*s.pc[0], k, true);
        std::vector<mem::Vec3> was;
        for (size_t k = 0; k < 4; ++k) was.push_back(s.pc[1]->at(k));
        float jump = 0;
        chases(s, 500, [&](int) { for (size_t k = 0; k < 4; ++k) { const auto p = s.pc[1]->at(k); jump = std::max(jump, std::hypot(p.x - was[k].x, p.z - was[k].z)); was[k] = p; } });
        CHECK(jump < 3.2f && s.pc[1]->link.counts().put == 0 && s.pc[2]->link.counts().put == 0);   // no enemy is snatched away from a friend
        CHECK(s.pc[0]->link.counts().put == 3);
        CHECK(s.pc[0]->link.counts().tells == 3 && !s.pc[0]->link.counts().follows && s.pc[1]->link.counts().follows == 3 && s.pc[2]->link.counts().follows == 3);
        for (size_t k = 0; k < 3; ++k) CHECK(apart(*s.pc[0], *s.pc[1], k) < 4 && apart(*s.pc[0], *s.pc[2], k) < 4);
        s.same();
        CHECK(s.pc[0]->ap(0) == 500 && s.pc[0]->ap(3) == 0 && !s.pc[0]->link.counts().repaired && !s.pc[1]->link.counts().repaired);
        // It goes away again: a friend has them, from where they are.
        for (size_t k = 0; k < 4; ++k) lets(*s.pc[0], k, false);
        chases(s, 300);
        CHECK(s.pc[1]->link.counts().tells + s.pc[2]->link.counts().tells == 3 && s.pc[1]->link.counts().put + s.pc[2]->link.counts().put == 0);
        for (size_t k = 0; k < 3; ++k) CHECK(apart(*s.pc[1], *s.pc[2], k) < 4);
        CHECK(!s.pc[0]->link.counts().refused && !s.pc[1]->link.counts().refused);
    }
}
// The host comes to where the friends have been (2026-12-26: enemies that stood there and did not shoot). What is brought down while the
// game updates it in every 30th frame only never gets to the end of its fall.
void behind() {
    for (const unsigned seed : {7u, 8u}) {
        Squad s(2, 5, .2, seed);
        auto& host = *s.pc[0];
        auto& pal = *s.pc[1];
        for (size_t k = 0; k < 5; ++k) { lets(host, k, false); if (k != 3) host.g.distant.push_back(host.foes[k]); }
        s.run(60);
        for (const size_t k : {0, 1, 3}) pal.hit(k, 5000, pal.myHandle());
        pal.hit(2, 600, pal.myHandle());
        s.run(400);
        CHECK(pal.gone.size() == 3 && host.gone.empty() && host.ap(0) == 1000 && host.ap(2) == 1000);
        for (size_t k = 0; k < 5; ++k) { lets(host, k, true); host.g.fresh.push_back(host.foes[k]); }
        s.run(5);
        CHECK(host.ap(0) == 0 && host.ap(1) == 0 && host.ap(3) == 0 && host.ap(2) == 400 && host.ap(4) == 1000 && host.g.halfway.empty());
        s.run(80);
        CHECK(host.gone.size() == 3 && host.link.counts().destroyed == 3 && host.link.counts().taken == 4);   // each once, whatever the wait
        s.same();
        // Out and far away all the time, and shot at by the friend: the same.
        pal.hit(2, 5000, pal.myHandle()); s.run(200);
        CHECK(host.gone.size() == 4 && host.g.halfway.empty() && !host.link.counts().refused && !pal.link.counts().refused);
        // Left alone it goes back to the pace the game has for it.
        CHECK(host.g.peek<int32_t>(host.foes[4] + cf::off::Chr_Thinned) == 30 && !host.g.peek<int32_t>(host.foes[4] + cf::off::Chr_EveryFrame));
    }
}
// An enemy comes out and is hit in the same update. Everybody has the same in the end.
void atOnce() {
    for (int n = 2; n <= 4; ++n) for (const double loss : {0., .2}) for (const int by : {300, 1000}) for (const bool friendToo : {false, true}) {
        Squad s(n, 2, loss, 31);
        for (auto& p : s.pc) lets(*p, 0, false);
        s.run(30);
        for (int i = 0; i + 1 < n; ++i) lets(*s.pc[i], 0, true);
        auto& p = *s.pc[n - 1];
        s.run(300, [&](int f) { if (f) return; lets(p, 0, true); if (friendToo) p.hit(0, 200, kFriendHandle); p.hit(0, by, p.myHandle()); });
        if (friendToo && by == 1000) for (const auto& q : s.pc) CHECK(q->ap(0) == 0);     // the friend's AC there has done a part of it: destroyed is destroyed
        else for (const auto& q : s.pc) CHECK(q->ap(0) == 1000 - by);
        s.same();
    }
}
// AP 0, and it does not fall: it stands there. After 10 s that is ended, but not for a boss.
void stood() {
    Squad s(2, 3, 0, 3);
    auto& p = *s.pc[0];
    const auto big = *std::find_if(cf::kBosses.begin(), cf::kBosses.end(), [](const cf::Kind& k) { return k.model == 4000; });   // no AC
    const auto boss = p.g.spawn(big.npc, big.think, big.model, 1000, {60, 0, 50});
    p.foes.push_back(boss);
    const auto ap = [&](size_t i) { p.g.poke<int32_t>(p.foes[i] + 0x20000 + cf::off::Data_Ap, 0); };
    s.run(30);
    (void)p.link.news();
    ap(0); ap(3);                                              // AP 0 without the mark
    p.g.halfway.push_back(p.foes[1]); p.g.falls(p.foes[1]); ap(1);   // a fall that does not end
    s.run(600);                                                // 9.6 s
    CHECK(p.gone.empty() && p.link.counts().destroyed == 3);
    s.run(100);
    CHECK(p.gone.contains(p.foes[0]) && p.gone.contains(p.foes[1]) && !p.gone.contains(boss) && p.g.halfway.empty());
    s.run(1300);                                               // half a minute: said once, of the boss
    unsigned ended = 0, stays = 0;
    for (const auto& n : p.link.news()) ended += n.what == FoeLink::News::What::Ended, stays += n.what == FoeLink::News::What::Stays;
    CHECK(ended == 2 && stays == 1 && !p.g.down(boss) && p.ap(2) == 1000 && !p.link.counts().refused);
}
// A friend far ahead on one PC, for a check in the game. Nothing at all without a list of numbers.
void echoes() {
    for (const wchar_t* none : {static_cast<const wchar_t*>(nullptr), L"", L",", L"301,", L"x", L"30x", L"301 302", L"12345678"}) {
        cf::EchoFell fell(none);
        unsigned looks = 0;
        CHECK(!fell.any() && !fell.packet({kMission, 5}, 100000, [&] { ++looks; return std::vector<cf::Foe>{}; }) && !looks);
    }
    Squad s(2, 4, 0, 5);
    auto& p = *s.pc[0];
    for (const size_t k : {0, 1}) { lets(p, k, false); p.g.distant.push_back(p.foes[k]); }
    s.run(30);
    const auto number = [&](size_t k) { return std::to_wstring(uint32_t(p.g.peek<uint64_t>(p.foes[k] + cf::off::Chr_Handle)) & 0xFFFFF); };
    const auto list = number(0) + L"," + number(2);
    CHECK(number(0) != number(1) && number(0) != number(3) && number(2) != number(1) && number(2) != number(3));
    cf::EchoFell fell(list.c_str());
    const auto tells = [&] { return fell.packet({kMission, p.load}, s.now, [&] { return cf::enemies(p.g); }); };
    CHECK(fell.any() && !fell.packet({kMission, 0}, s.now, [&] { return cf::enemies(p.g); }));
    const auto b = tells();
    CHECK(b && !tells() && p.link.hear(7, false, *b, s.now));
    s.run(100);
    CHECK(p.gone.size() == 1 && p.gone.contains(p.foes[2]) && p.ap(0) == 1000 && p.ap(1) == 1000 && p.ap(3) == 1000);   // the first is not out yet
    for (const size_t k : {0, 1}) { lets(p, k, true); p.g.fresh.push_back(p.foes[k]); }
    s.run(80);
    CHECK(p.gone.size() == 2 && p.gone.contains(p.foes[0]) && p.g.halfway.empty() && p.ap(1) == 1000 && p.ap(3) == 1000);
}
// The world of the host stands still for a while (a window of the game), and goes on: the others' enemies stay where they are.
void halted() {
    Squad s(2, 3, .1, 12);
    chases(s, 100);
    CHECK(s.pc[0]->link.counts().tells == 3 && s.pc[1]->link.counts().follows == 3);
    s.pc[0]->scene = true;
    chases(s, 2000);                                           // 32 s
    CHECK(s.pc[1]->link.counts().tells == 3 && apart(*s.pc[0], *s.pc[1], 0) > 30);
    s.pc[0]->scene = false;
    chases(s, 200);
    CHECK(s.pc[1]->link.counts().put == 0 && s.pc[0]->link.counts().put == 3);
    CHECK(s.pc[0]->link.counts().tells == 3 && s.pc[1]->link.counts().follows == 3);
    for (size_t k = 0; k < 3; ++k) CHECK(apart(*s.pc[0], *s.pc[1], k) < 4);
}
// Everybody begins again, the host first. A friend who is still in the try before tells of enemies that have walked far: not of these.
void anew() {
    Squad s(2, 2, 0, 8);
    s.scripts = true;
    lets(*s.pc[0], 0, false);
    lets(*s.pc[0], 1, false);
    chases(s, 1200);
    CHECK(s.pc[1]->link.counts().tells == 2);
    s.pc[0]->load += 1;
    for (size_t k = 0; k < 2; ++k) lets(*s.pc[0], k, true);
    s.run(300);
    CHECK(s.pc[0]->link.counts().put == 0 && s.pc[0]->link.counts().tells == 2);
    s.pc[1]->load += 1;
    for (size_t k = 0; k < 2; ++k) s.pc[1]->g.place(s.pc[1]->foes[k], {float(10 * k), 0, 50});
    s.run(100);
    for (size_t k = 0; k < 2; ++k) CHECK(apart(*s.pc[0], *s.pc[1], k) < 1);
    // The friend has told of none so far. It begins to while the host loads, from the fight of the try before.
    Squad t(2, 2, 0, 9);
    t.scripts = true;
    const auto start = [&](Pc& p) { p.load += 1; p.loading = false; for (size_t k = 0; k < 2; ++k) p.g.place(p.foes[k], {float(10 * k), 0, 50}); };
    chases(t, 1200);
    CHECK(t.pc[0]->link.counts().tells == 2 && t.pc[1]->link.counts().follows == 2);
    t.pc[0]->loading = true;
    chases(t, 200);                                            // 3 s
    CHECK(t.pc[1]->link.counts().tells == 2);
    start(*t.pc[0]);
    t.run(200);
    CHECK(t.pc[0]->link.counts().put == 0 && t.pc[0]->link.counts().moved == 0 && t.pc[0]->link.counts().tells == 2);
    for (size_t k = 0; k < 2; ++k) CHECK(t.pc[0]->at(k).x == float(10 * k));
    start(*t.pc[1]);
    t.run(100);
    for (size_t k = 0; k < 2; ++k) CHECK(apart(*t.pc[0], *t.pc[1], k) < 1);
}
// What the log says of an enemy.
void written() {
    using What = FoeLink::News::What;
    Squad s(2, 3, 0, 21);
    lets(*s.pc[0], 1, false);
    s.run(120);
    const auto of = [](const std::vector<FoeLink::News>& all, const Pc& p, size_t i, What w) {
        const auto key = p.g.peek<uint64_t>(p.foes[i] + cf::off::Chr_Handle);
        return std::count_if(all.begin(), all.end(), [&](const auto& n) { return n.key.original == key && n.what == w; });
    };
    auto host = s.pc[0]->link.news(), guest = s.pc[1]->link.news();
    CHECK(of(host, *s.pc[0], 0, What::Out) == 1 && !of(host, *s.pc[0], 1, What::Out) && of(guest, *s.pc[1], 1, What::Out) == 1);
    CHECK(of(guest, *s.pc[1], 0, What::Follows) == 1 && !of(guest, *s.pc[1], 1, What::Follows) && !of(host, *s.pc[0], 0, What::Follows));
    for (const auto& n : guest) if (n.what == What::Out) CHECK(n.ap == 1000 && n.most == 1000);
    CHECK(s.pc[0]->link.news().empty());
    s.pc[0]->hit(0, 5000, s.pc[0]->myHandle());                // the host shoots one down, the guest another one that the host does not have
    s.pc[1]->hit(1, 5000, s.pc[1]->myHandle());
    s.pc[1]->hit(2, 5000, 0x1234);                             // and one falls by itself
    s.run(60);
    host = s.pc[0]->link.news();
    guest = s.pc[1]->link.news();
    const auto hand = [&](const std::vector<FoeLink::News>& all, const Pc& p, size_t i) {
        for (const auto& n : all) if (n.what == What::Fell && n.key.original == p.g.peek<uint64_t>(p.foes[i] + cf::off::Chr_Handle)) return n.hand;
        return '?';
    };
    CHECK(hand(host, *s.pc[0], 0) == 'o' && hand(guest, *s.pc[1], 0) == 't' && hand(guest, *s.pc[1], 1) == 'o' && hand(host, *s.pc[0], 1) == '?');
    CHECK(hand(guest, *s.pc[1], 2) == '-' && hand(host, *s.pc[0], 2) == 't');
    lets(*s.pc[0], 1, true);                                   // the host comes there: it falls as it comes out
    s.run(5);
    host = s.pc[0]->link.news();
    CHECK(of(host, *s.pc[0], 1, What::Out) == 1 && hand(host, *s.pc[0], 1) == 't');
    // The lines of those that stand. What was counted since the last time is counted once.
    Squad t(2, 2, 0, 22);
    t.run(80);
    (void)t.pc[1]->link.lines();
    t.pc[1]->g.place(t.pc[1]->foes[1], {60, 0, 50});           // 50 m from where the host has it
    t.pc[1]->hit(0, 300, t.pc[1]->myHandle());
    t.run(40);
    auto lines = t.pc[1]->link.lines();
    CHECK(lines.size() == 2 && lines[0].ap == 700 && lines[0].most == 1000 && !lines[0].tells && lines[0].by == 100 && lines[0].off < 1);
    CHECK(lines[1].put == 1 && lines[1].worst > 49 && lines[1].off < 1 && lines[0].d > 49 && lines[1].d > lines[0].d);
    lines = t.pc[1]->link.lines();
    CHECK(lines[1].put == 0 && lines[1].worst < 1);
    lines = t.pc[0]->link.lines();
    CHECK(lines.size() == 2 && lines[0].tells && !lines[0].by && lines[0].ap == 700);
}
// This PC loads the mission again: every enemy is whole.
void reload(Pc& p) { p.load += 1; p.loading = false; for (const auto c : p.foes) p.g.poke<int32_t>(c + 0x20000 + cf::off::Data_Ap, 1000); }
// The last words of a pilot who leaves have reached one of the others only: the line has lost them for the rest (0), or one was loading (1), or
// one loads again later, alone (2). Whoever is still there tells of it.
void lastWords() {
    for (int n = 3; n <= 4; ++n) for (const double loss : {0., .2}) for (const int how : {0, 1, 2}) for (const int by : {700, 1000}) {
        if (how == 2 && by == 1000) continue;                  // the fake game does not bring a wreck back
        Squad s(n, 3, loss, 33);
        s.run(30);
        s.loss = 1;
        s.pc[2]->loading = how == 1;
        auto& gone = *s.pc[1];
        s.run(60, [&](int f) { if (f) return; gone.hit(0, by, gone.myHandle()); gone.hit(1, 50, 0x1234); });
        unsigned heard = 0;
        for (int i = 0; i < 100 && !heard; ++i, s.now += 16) for (auto& b : gone.link.packets(gone.load, s.now)) {
            heard += s.pc[0]->link.hear(101, false, b, s.now);
            if (how == 2) (void)s.pc[2]->link.hear(101, false, b, s.now);
        }
        CHECK(heard);
        gone.loading = true;                                   // says nothing any more, and hears nothing
        s.run(10);
        for (int i = 0; i < n; ++i) if (i != 1) s.pc[i]->link.forget(101);
        s.loss = loss;
        if (how == 1) reload(*s.pc[2]);
        s.run(how ? 60 : 180);
        if (how == 2) reload(*s.pc[2]);
        if (how) { s.run(1000); CHECK(s.pc[2]->ap(2) == 1000); s.run(500); }  // alone in it: 20 s, as for everything
        const auto even = [&](int32_t zero, int32_t one) { for (int i = 0; i < n; ++i) if (i != 1) CHECK(s.pc[i]->ap(0) == zero && s.pc[i]->ap(1) == one); };
        even(1000 - by, 950);
        if (by == 1000) continue;
        // The one who has heard it himself leaves, too, and another one loads again: he has it from somebody who only knows it from hearsay.
        if (n == 4) {
            s.pc[0]->loading = true;
            for (const int i : {2, 3}) s.pc[i]->link.forget(100);
            s.run(100);
            reload(*s.pc[2]);
            s.run(1500);
            CHECK(s.pc[2]->ap(0) == 300 && s.pc[3]->ap(0) == 300 && s.pc[2]->ap(1) == 950 && s.pc[3]->ap(1) == 950);
            continue;
        }
        // He comes back and begins anew: what he does then comes on top, once.
        reload(gone);
        s.run(400, [&](int f) { if (f == 100) gone.hit(0, 60, gone.myHandle()); });
        even(240, 950);
        gone.loading = true;
        for (const int i : {0, 2}) s.pc[i]->link.forget(101);
        s.run(400);
        even(240, 950);
        s.pc[2]->hit(0, 240, s.pc[2]->myHandle());
        s.run(200);
        even(0, 950);
    }
}
// All begin again, and one of them is there first: what he does in the new try counts for the others as soon as they are there, however long they load.
void goesFirst() {
    for (int n = 2; n <= 4; ++n) for (const double loss : {0., .2}) for (const int first : {0, n - 1}) for (const bool slow : {false, true}) {
        Squad s(n, 2, loss, 34);
        s.scripts = true;
        s.run(150, [&](int f) { if (f == 50) for (auto& p : s.pc) p->hit(1, 100, p->myHandle()); });
        s.run(100);
        s.same();
        auto& a = *s.pc[first];
        reload(a);
        s.run(180, [&](int) { CHECK(a.ap(0) == 1000 && a.ap(1) == 1000); });   // the others hear in the old try that he is in another load
        for (auto& p : s.pc) p->loading = p.get() != &a;
        s.run(slow ? 2500 : 60);
        for (auto& p : s.pc) if (p.get() != &a) { reload(*p); s.run(30); }
        a.hit(0, 300, a.myHandle());
        s.run(loss > 0 ? 120 : 62);
        for (const auto& p : s.pc) CHECK(p->ap(0) == 700 && p->ap(1) == 1000);
        for (auto& p : s.pc) p->hit(1, 40, p->myHandle());
        s.run(200);
        for (const auto& p : s.pc) CHECK(p->ap(0) == 700 && p->ap(1) == 1000 - 40 * n);
    }
    // One had an error and has loaded again alone, minutes before; the others were in the same world all the time. Then all begin again, and he is the
    // last: what he did in the try before, and still does there, is nothing to the new enemies. Alone only 5 s before: until he comes, at most.
    for (int n = 2; n <= 4; ++n) for (const double loss : {0., .2}) for (const int alone : {300, 1500, 7500}) {
        Squad s(n, 2, loss, 35);
        s.scripts = true;
        s.run(100);
        auto& b = *s.pc[1];
        reload(b);
        s.run(alone, [&](int f) { if (f == alone / 2) b.hit(0, 400, b.myHandle()); });
        s.same();
        CHECK(b.ap(0) == 600);
        for (auto& p : s.pc) if (p.get() != &b) reload(*p);
        s.run(900, [&](int f) {                                // 14 s
            if (f == 100) b.hit(0, 100, b.myHandle());
            if (alone > 1250) for (const auto& p : s.pc) if (p.get() != &b) CHECK(p->ap(0) == 1000 && p->ap(1) == 1000);
        });
        CHECK(b.ap(0) <= 600);
        b.loading = true;
        s.run(100);
        reload(b);
        s.run(60);
        b.hit(0, 50, b.myHandle());
        s.pc[0]->hit(1, 70, s.pc[0]->myHandle());
        s.run(alone > 1250 ? 200 : 1500);                      // he has seen the others begin again while he was still waiting for them: 20 s for him
        for (const auto& p : s.pc) CHECK(p->ap(0) == 950 && p->ap(1) == 930);
    }
}
// What must do nothing: broken packets, another mission, no load yet.
void refuses() {
    Squad s(2, 3, 1., 2);
    FoeLink fresh;
    const std::vector<uint8_t> junk{cf::shared::kDamage, 1, 2, 3}, none;
    CHECK(!fresh.hear(1, true, junk, 0));
    s.run(30);
    auto& p = *s.pc[1];
    CHECK(!p.link.hear(1, true, junk, s.now) && !p.link.hear(1, true, none, s.now));
    cf::SharedPlaces lead;
    const cf::SharedPlaces::Foe foe{{p.g.peek<uint64_t>(p.foes[0] + cf::off::Chr_Handle), 30201212, 0}, {300, 0, 0}};
    const auto good = lead.packet({&foe, 1}, kMission, 99, 1), other = cf::SharedPlaces{}.packet({&foe, 1}, kMission + 1, 99, 1);
    CHECK(good && other && !p.link.hear(1, true, *other, s.now) && !s.pc[0]->link.hear(1, true, *good, s.now));   // two who lead
    const auto writes = p.g.writes;
    s.run(30);
    CHECK(p.g.writes == writes && p.at(0).x == 0);             // alone, and nobody hit: not one write
    CHECK(p.link.hear(1, true, *good, s.now));
    s.run(2);
    CHECK(p.at(0).x == 300);
    // Another one leads, with the same load and a clock that is far behind.
    const cf::SharedPlaces::Foe there{foe.key, {200, 0, 0}};
    CHECK(p.link.hear(7, true, *cf::SharedPlaces{}.packet({&there, 1}, kMission, 99, 4'000'000'000), s.now));
    CHECK(p.link.hear(8, true, *cf::SharedPlaces{}.packet({&there, 1}, kMission, 99, 1000), s.now));
    s.run(2);
    CHECK(p.at(0).x == 200);
    // A friend who does not lead says otherwise: the leader goes first, and as long as he is heard.
    const cf::SharedPlaces::Foe aside{foe.key, {100, 0, 0}};
    cf::SharedPlaces a, b;
    for (int i = 0; i < 30; ++i) {
        CHECK(p.link.hear(1, false, *a.packet({&aside, 1}, kMission, 98, 5000 + 100 * i), s.now) && p.link.hear(8, true, *b.packet({&there, 1}, kMission, 99, 5000 + 100 * i), s.now));
        s.run(6);
        CHECK(p.at(0).x == 200);
    }
    for (int i = 30; i < 60; ++i) { CHECK(p.link.hear(1, false, *a.packet({&aside, 1}, kMission, 98, 5000 + 100 * i), s.now)); s.run(6); }
    CHECK(p.at(0).x == 100);
}
}

// Regular enemies with their own AI: the other PC misses a walk,
// then has to catch up and turn after dropped positions.
void groundFollower(){
    {
        // An enemy AC or a boss on the ordinary position stream. Hold
        // its local AI still, skip two reports mid-flight and then brake.
        for(float speed:{.18f,.66f}){
            Squad u(2,1,1.,111);auto& g=*u.pc[1];
            const auto c=g.g.spawn(10201000,10201000,0,9000,{60,20,50},10200000);
            g.foes.push_back(c);
            g.g.poke<uint64_t>(c+cf::off::Chr_LastAttacker,mem::kNoHandle);
            g.g.update();g.g.update();g.g.update();u.run(60);
            cf::SharedPlaces host;
            cf::SharedPlaces::Foe foe{{g.g.peek<uint64_t>(c+cf::off::Chr_Handle),10201000,0},{60,20,50}};
            float last=g.at(1).x,peak=0;
            for(uint64_t i=0;i<325;++i){
                if(i%7==0 && i!=84 && i!=91){
                    foe.at[0]=60.f+speed*16.f*float(std::min<uint64_t>(i,196));
                    const auto bytes=host.packet({&foe,1},kMission,99,1000+16*i);
                    CHECK(bytes && g.link.hear(1,true,*bytes,u.now));
                }
                u.run(1);
                peak=std::max(peak,std::abs(g.at(1).x-last));last=g.at(1).x;
            }
            std::printf("enemy burst: %.0f m/s peak %.2f m, %u puts, final drift %.2f m\n",double(speed*1000),double(peak),unsigned(g.link.counts().put),double(std::abs(last-foe.at[0])));
            CHECK(!g.link.counts().put && peak<speed*16*2.5f && std::abs(last-foe.at[0])<1.1f);
        }
    }
    {
        // A 20 m stride, then no report. A speculative place past the
        // 25 m threshold must not trigger a relocation.
        Squad u(2,1,1.,53); u.run(60);
        auto& g=*u.pc[1];
        cf::SharedPlaces host;
        cf::SharedPlaces::Foe foe{{g.g.peek<uint64_t>(g.foes[0]+cf::off::Chr_Handle),30201212,0},{0,0,50}};
        for(uint64_t t:{1000ull,1100ull}){
            CHECK(g.link.hear(1,true,*host.packet({&foe,1},kMission,99,t),u.now));
            u.run(7);
            foe.at[0]+=20;
        }
        u.run(8);
        std::printf("predicted ground warp: %u puts, at %.2f m\n",unsigned(g.link.counts().put),double(g.at(0).x));
        CHECK(!g.link.counts().put && g.at(0).x>0 && g.at(0).x<20);
    }
    Squad s(2,1,.15,527);
    s.run(100);
    float step=0,off=0;
    auto& a=*s.pc[0];auto& b=*s.pc[1];
    const auto start=b.link.counts().put;
    auto last=b.at(0);
    s.run(820,[&](int f){
        const auto p=b.at(0);
        if(f>0)step=std::max(step,std::hypot(p.x-last.x,p.z-last.z));
        last=p;
        if(f<640){
            auto ahead=a.at(0);
            ahead.x+=(f<320?1.f:-1.f)*.096f;
            a.g.place(a.foes[0],ahead);
        }
        off=std::max(off,apart(a,b,0));
    });
    std::printf("ground: largest correction %.3f m, worst drift %.2f m, now %.2f m\n",double(step),double(off),double(apart(a,b,0)));
    CHECK(b.link.counts().put==start && step<.2f && off<5 && apart(a,b,0)<1.1f);
}

int main() {
    groundFollower();
    together();
    shares();
    walks();
    nimble();
    amount();
    early();
    atOnce();
    again();
    pair();
    forms();
    late();
    lastWords();
    meanwhile();
    slowly();
    goesFirst();
    beside();
    bothAtOnce();
    noted();
    shields();
    guarded();
    repairs();
    ahead();
    behind();
    stood();
    echoes();
    halted();
    anew();
    written();
    refuses();
    std::puts("coop foes link: ok");
}
