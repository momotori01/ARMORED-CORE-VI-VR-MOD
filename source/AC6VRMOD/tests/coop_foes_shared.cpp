// The same enemies on 2 to 4 PCs over a bad line: everybody ends with the same AP, nothing is counted twice.
#include "coop_foes_shared.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace ac6::coopfoes;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "foes shared line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

namespace {
using By = SharedDamage::By;
constexpr int kFoes = 70;                                      // more than one datagram takes
constexpr int32_t kAp = 5000, kMission = 1001;
Key key(int i) { return {0xFFFFFFFF13B00000ull + uint64_t(i / 2), 30201212, uint32_t(i % 2)}; }
struct Pc { SharedDamage d; std::vector<int32_t> ap; uint32_t load{}; void begin(uint64_t now) { ap.assign(kFoes, kAp); d.begin(kMission, ++load, now); } };
struct Mail { uint64_t due; int from, to; std::vector<uint8_t> bytes; };

// Every PC sees the shots of all pilots: the friends' AC there hits, too, but not in the same way.
void squad(int pcs, double loss, unsigned seed) {
    std::mt19937 rng(seed);
    const auto chance = [&](double p) { return std::uniform_real_distribution<>(0, 1)(rng) < p; };
    std::vector<Pc> pc(pcs);
    std::vector<Mail> mail;
    std::vector<int64_t> truth(kFoes);                         // what the pilots have taken off on their own PCs
    std::vector<std::vector<int64_t>> rest(pcs, std::vector<int64_t>(kFoes));  // what nobody of them did, on every PC
    std::vector<char> gone(kFoes);                             // destroyed by that somewhere
    uint64_t now = 1000, most = 0, packets = 0;
    for (int i = 0; i < pcs; ++i) {
        pc[i].load = 40 + 10 * i;
        pc[i].begin(now);
        for (int f = 0; f < kFoes; ++f) CHECK(!pc[i].d.step(key(f), kAp, By::Own, now));  // seen before the first shot
    }
    for (int frame = 0; frame < 60 * 40; ++frame, now += 16) {
        const bool fight = frame < 60 * 25;
        for (int i = 0; i < pcs; ++i) {
            for (int f = 0; f < kFoes; ++f) {
                auto& ap = pc[i].ap[f];
                // Never two causes in one update of the test; the game glue has to tell them apart.
                By by = By::Own;
                if (fight && ap > 0 && chance(.004)) { const int hit = std::min(ap, (20 + int(rng() % 60)) * (f % 4 ? 1 : 12)); ap -= hit; truth[f] += hit; }
                else if (fight && ap > 60 && chance(.004)) { ap -= 1 + int(rng() % 50); by = By::Friend; }
                else if (fight && ap > 0 && chance(.002)) { const int hit = std::min(ap, 10 + int(rng() % 90)); ap -= hit; rest[i][f] += hit; by = By::Other; gone[f] |= ap == 0; }
                if (const auto want = pc[i].d.step(key(f), ap, by, now)) { CHECK(*want >= 0 && *want <= kAp && *want != ap); ap = *want; }
            }
            if (const auto p = pc[i].d.packet(now)) {
                CHECK(p->size() <= 1100);
                most = std::max<uint64_t>(most, p->size());
                ++packets;
                for (int to = 0; to < pcs; ++to) if (to != i) for (int twice = 0; twice < 2; ++twice)
                    if (!chance(twice ? .9 : loss)) mail.push_back({now + 20 + rng() % 180, i, to, *p});
            }
        }
        for (size_t k = 0; k < mail.size();) if (mail[k].due <= now) {
            CHECK(pc[mail[k].to].d.hear(100 + uint64_t(mail[k].from), mail[k].bytes, now));
            mail[k] = std::move(mail.back());
            mail.pop_back();
        } else ++k;
    }
    int dead = 0;
    for (int f = 0; f < kFoes; ++f) {
        int64_t most = 0;
        for (const auto& r : rest) most = std::max(most, r[f]);
        const auto left = gone[f] ? 0 : int32_t(std::max<int64_t>(0, kAp - truth[f] - most));
        dead += left == 0;
        for (const auto& p : pc) CHECK(p.ap[f] == left);
    }
    std::printf("%d PCs, %2.0f %% lost: %d enemies the same everywhere, %d destroyed, %.0f packets/s of at most %llu bytes\n",
                pcs, loss * 100, kFoes, dead, double(packets) / pcs / 40, (unsigned long long)most);
}
void hand(Pc& from, Pc& to, uint64_t id, uint64_t& now) {
    now += 600;
    const auto p = from.d.packet(now);
    CHECK(p && to.d.hear(id, *p, now));
}
void step(Pc& p, int f, int32_t hit, By by, uint64_t now) {
    p.ap[f] -= hit;
    if (const auto want = p.d.step(key(f), p.ap[f], by, now)) p.ap[f] = *want;
}
void causes() {
    Pc a, b;
    uint64_t now = 1000;
    a.begin(now); b.load = 7; b.begin(now);
    for (auto* p : {&a, &b}) step(*p, 0, 0, By::Own, now);
    step(a, 0, 300, By::Own, now);
    step(a, 0, 200, By::Friend, now);                          // given back
    CHECK(a.ap[0] == kAp - 300 && a.d.own(key(0)) == 300);
    step(a, 0, 50, By::Other, now);                            // a fall, an ally of the mission: not of the own pilot
    CHECK(a.ap[0] == kAp - 350 && a.d.own(key(0)) == 300);
    step(b, 0, 80, By::Other, now);                            // the same there, and a little more: the most counts, once
    hand(a, b, 1, now);
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp - 380);
    hand(b, a, 2, now);
    step(a, 0, 0, By::Own, now);
    CHECK(a.ap[0] == kAp - 380);
    step(a, 0, 20, By::Other, now);                            // 70 here, still less than the 80 there: given back
    CHECK(a.ap[0] == kAp - 380);
    step(a, 0, 20, By::Other, now);
    CHECK(a.ap[0] == kAp - 390);
    hand(a, b, 1, now);
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp - 390);
    // Destroyed by an ally of the mission on one PC: for all, whatever the others have seen.
    step(b, 2, 0, By::Own, now); step(a, 2, 0, By::Own, now);
    step(b, 2, 900, By::Other, now);
    hand(b, a, 2, now);
    step(a, 2, 0, By::Own, now);
    CHECK(a.ap[2] == kAp - 900);
    step(a, 2, a.ap[2], By::Other, now);
    CHECK(a.ap[2] == 0);
    hand(a, b, 1, now);
    step(b, 2, 0, By::Own, now);
    CHECK(b.ap[2] == 0);
    // The script holds it at a floor: the rest of the friends' hits waits, and comes off when the floor goes.
    step(a, 3, 0, By::Own, now); step(b, 3, 0, By::Own, now);
    step(a, 3, 3000, By::Own, now);
    hand(a, b, 1, now);
    CHECK(*b.d.step(key(3), kAp, By::Own, now, 4000) == 4000);
    CHECK(!b.d.step(key(3), 4000, By::Own, now, 4000));
    CHECK(*b.d.step(key(3), 4000, By::Own, now, 3250) == 3250);
    CHECK(*b.d.step(key(3), 3250, By::Own, now) == 2000 && b.d.own(key(3)) == 0);
    CHECK(!b.d.step(key(3), 2000, By::Own, now));
    // The hit of a friend's AC that destroys it here cannot be taken back: it is destroyed for all.
    step(b, 0, b.ap[0], By::Friend, now);
    CHECK(b.ap[0] == 0);
    hand(b, a, 2, now);
    step(a, 0, 0, By::Own, now);
    CHECK(a.ap[0] == 0);
    // More durability, a repair: not a hit, and what was heard is not taken off again.
    step(a, 1, 0, By::Own, now);
    a.ap[1] = kAp + 1500; a.d.set(key(1), a.ap[1]);
    step(a, 1, 0, By::Own, now);
    CHECK(a.ap[1] == kAp + 1500 && a.d.own(key(1)) == 0);
}
// The hit and its AP can be seen one update apart, either way round. The sums are right all the same.
void apart(unsigned seed) {
    std::mt19937 rng(seed);
    Pc a;
    a.begin(1000);
    struct Late { int frame; int32_t ap; SharedDamage::Hits hit; };
    std::vector<Late> late;
    int64_t own = 0, other = 0;
    uint64_t now = 1000;
    auto& ap = a.ap[0];
    (void)a.d.step(key(0), ap, SharedDamage::Hits{}, now);
    for (int frame = 0; frame < 400; ++frame, now += 16) {
        if (frame < 380 && rng() % 5 == 0) {
            const int32_t by = 1 + int32_t(rng() % 25);
            const auto who = rng() % 3;
            late.push_back({frame + int(rng() % 2), by, {}});
            if (who < 2) late.push_back({frame + int(rng() % 2), 0, who ? SharedDamage::Hits{0, by} : SharedDamage::Hits{by, 0}});
            if (who == 0) own += by;
            if (who == 2) other += by;                         // a friend's is given back
        }
        SharedDamage::Hits hit{};
        for (size_t i = 0; i < late.size();) {
            if (late[i].frame > frame) { ++i; continue; }
            ap -= late[i].ap;
            hit.own += late[i].hit.own;
            hit.friends += late[i].hit.friends;
            late.erase(late.begin() + ptrdiff_t(i));
        }
        if (const auto want = a.d.step(key(0), ap, hit, now)) { CHECK(*want > 0 && *want <= kAp); ap = *want; }
    }
    CHECK(int64_t(a.d.own(key(0))) == own);
    CHECK(ap == kAp - own - other);
}
// An AC repairs itself: as much more as it has AP, once for all, and nobody stands up again by it.
void repairs() {
    Pc a, b;
    uint64_t now = 1000;
    a.begin(now); b.load = 7; b.begin(now);
    const auto quiet = [&](Pc& p, int f) { if (const auto want = p.d.step(key(f), p.ap[f], SharedDamage::Hits{}, now)) p.ap[f] = *want; };
    const auto mend = [&](Pc& p, int f, int32_t put) {         // the game has given it `put`; it has 2.5 times the AP
        p.ap[f] = p.d.repair(key(f), p.ap[f] + put, put, put * 5 / 2, kAp, now);
        quiet(p, f);
    };
    for (int f : {0, 1}) for (auto* p : {&a, &b}) quiet(*p, f);
    for (int f : {0, 1}) { a.ap[f] -= 4000; (void)a.d.step(key(f), a.ap[f], SharedDamage::Hits{4000, 0}, now); }
    hand(a, b, 1, now);
    for (int f : {0, 1}) { quiet(b, f); CHECK(a.ap[f] == 1000 && b.ap[f] == 1000); }
    mend(a, 0, 1000);
    CHECK(a.ap[0] == 3500);
    hand(a, b, 1, now);
    mend(b, 0, 0);
    CHECK(b.ap[0] == 3500);
    mend(b, 0, 1000);                                          // its own one does it now: that was counted
    CHECK(b.ap[0] == 3500);
    hand(b, a, 2, now);
    mend(a, 0, 0);
    CHECK(a.ap[0] == 3500 && a.d.own(key(0)) == 4000);
    mend(a, 0, 1000);                                          // the second kit: not beyond the whole
    CHECK(a.ap[0] == kAp);
    hand(a, b, 1, now);
    mend(b, 0, 0);
    CHECK(b.ap[0] == kAp);
    // The one that b has destroyed repairs itself at a before a knows: it is lost for a, too.
    b.ap[1] = 0;
    CHECK(!b.d.step(key(1), 0, SharedDamage::Hits{1000, 0}, now));
    mend(a, 1, 1000);
    CHECK(a.ap[1] == 3500);
    hand(a, b, 1, now);
    CHECK(b.d.repair(key(1), 0, 0, 0, kAp, now) == 0);
    hand(b, a, 2, now);
    mend(a, 1, 0);
    CHECK(a.ap[1] == 0);
}
void again() {
    Pc a, b;
    uint64_t now = 1000;
    a.begin(now); b.load = 7; b.begin(now);
    for (auto* p : {&a, &b}) step(*p, 0, 0, By::Own, now);
    step(a, 0, 1000, By::Own, now);
    hand(a, b, 1, now);
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp - 1000);
    now += 600;
    const auto old = *a.d.packet(now);
    // Both load it again, b first. The sums of the try before must not hit the new enemies.
    b.begin(now);
    CHECK(b.d.hear(1, old, now));
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp);
    now += 3000;
    a.begin(now);
    step(a, 0, 0, By::Own, now);
    step(a, 0, 400, By::Own, now);
    hand(a, b, 1, now);
    CHECK(!b.d.hear(1, old, now));                             // still on the way since the first try
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp - 400);
    // Only b loads it again, as after an error: a goes on, and b gets there in the end.
    b.begin(now);
    hand(a, b, 1, now);
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp);
    now += SharedDamage::kTogether;
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp);                                     // it has to say so again: one who loads as slowly says nothing
    hand(a, b, 1, now);
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp - 400);
    // a loads it again while b goes on: what is off stays off, the new sum comes on top.
    a.begin(now);
    step(a, 0, 0, By::Own, now);
    step(a, 0, 100, By::Own, now);
    hand(a, b, 1, now);
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp - 500);
    // A pilot who left: what it has done stays. Back without loading, its sums go on, and nothing counts twice.
    b.d.forget(1);
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp - 500);
    hand(a, b, 1, now);
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp - 500);
    step(a, 0, 50, By::Own, now);
    hand(a, b, 1, now);
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp - 550);
    // Both load it again, and a leaves before it has loaded: the sums of the try before are gone for good.
    now += 600;
    const auto before = *a.d.packet(now);
    b.begin(now);
    CHECK(b.d.hear(1, before, now));
    step(b, 0, 0, By::Own, now);
    b.d.forget(1);
    for (int i = 0; i < 30; ++i) { now += 1000; step(b, 0, 0, By::Own, now); }
    CHECK(b.ap[0] == kAp);
    // Back with a load of its own, it counts from nothing.
    a.load += 100;
    a.begin(now);
    step(a, 0, 0, By::Own, now);
    step(a, 0, 70, By::Own, now);
    hand(a, b, 1, now);
    step(b, 0, 0, By::Own, now);
    CHECK(b.ap[0] == kAp - 70);
    // A friend who had hurt nothing until b loads it again: its first hit is still one in the try before.
    Pc c, d;
    c.load = 40; c.begin(now); d.load = 50; d.begin(now);
    for (auto* p : {&c, &d}) step(*p, 0, 0, By::Own, now);
    CHECK(!c.d.packet(now + 600));                             // nothing to tell: the load is known from another packet
    d.d.meet(3, {kMission, c.load}, now);
    d.begin(now);
    step(c, 0, 900, By::Own, now);
    hand(c, d, 3, now);
    step(d, 0, 0, By::Own, now);
    CHECK(d.ap[0] == kAp && d.d.waiting(now) == 1);
    c.begin(now);
    d.d.meet(3, {kMission, c.load}, now);
    CHECK(!d.d.waiting(now));
    step(c, 0, 0, By::Own, now); step(c, 0, 60, By::Own, now);
    hand(c, d, 3, now);
    step(d, 0, 0, By::Own, now);
    CHECK(d.ap[0] == kAp - 60);
    // The same for a shield.
    SharedDamage s(shared::kShield), t(shared::kShield);
    s.begin(kMission, 60, now); t.begin(kMission, 70, now);
    CHECK(!s.packet(now + 600));
    t.meet(3, {kMission, 60}, now);
    t.begin(kMission, 71, now);
    (void)s.step(key(0), 7000, By::Own, now); (void)s.step(key(0), 6000, By::Own, now);
    now += 600;
    CHECK(t.hear(3, *s.packet(now), now));
    CHECK(!t.step(key(0), 7000, By::Own, now) && t.waiting(now) == 1);
    t.meet(3, {kMission + 1, 61}, now);                        // another mission says nothing
    CHECK(t.waiting(now) == 1);
    t.meet(3, {kMission, 61}, now);
    CHECK(!t.waiting(now) && !t.step(key(0), 7000, By::Own, now));
}
void broken() {
    Pc a, b;
    uint64_t now = 1000;
    a.begin(now);
    step(a, 0, 0, By::Own, now);
    step(a, 0, 10, By::Own, now);
    const auto good = *a.d.packet(now);
    CHECK(!b.d.hear(1, good, now));                            // no mission here yet
    b.begin(now);
    for (size_t n = 0; n < good.size(); ++n) CHECK(!b.d.hear(1, std::span(good).first(n), now));
    auto longer = good; longer.push_back(0);
    CHECK(!b.d.hear(1, longer, now) && !b.d.hear(0, good, now));
    auto kind = good; kind[0] = 1;
    CHECK(!b.d.hear(1, kind, now));
    auto huge = good; huge.back() = 0xFF;                      // a sum of four billion
    CHECK(!b.d.hear(1, huge, now));
    b.d.begin(kMission + 1, 9, now);
    CHECK(!b.d.hear(1, good, now));                            // another mission
    std::mt19937 rng(5);
    b.begin(now);
    for (int i = 0; i < 20000; ++i) {
        auto noise = good;
        for (int k = 0; k < 3; ++k) noise[rng() % noise.size()] = uint8_t(rng());
        (void)b.d.hear(1, noise, now);
        SharedPlaces p;
        noise[0] = shared::kPlaces;
        (void)p.hear(noise, kMission, now);
    }
}
// Another PC tells of more enemies than any map has: what this game has not got itself is taken up to a limit only.
void flood() {
    constexpr int kMany = int(shared::kMostFoes) + 90;
    SharedDamage a, b;
    uint64_t now = 1000;
    a.begin(kMission, 1, now); b.begin(kMission, 1, now);
    for (int i = 0; i < kMany; ++i) { (void)a.step(key(i), kAp, By::Own, now); (void)a.step(key(i), kAp - 10, By::Own, now); }
    const auto tell = [&] { for (int n = 0; n < 60; ++n) if (const auto p = a.packet(now += 600)) CHECK(b.hear(1, *p, now)); };
    const auto taken = [&] { int n = 0; for (int i = 0; i < kMany; ++i) if (const auto ap = b.step(key(i), kAp, By::Own, now)) { CHECK(*ap == kAp - 10); ++n; } return n; };
    tell();
    CHECK(taken() == int(shared::kMostFoes));
    // Now all of them are known to stand here, too.
    int32_t late = 0;
    tell();
    for (int i = 0; i < kMany; ++i) late += b.step(key(i), kAp - 10, By::Own, now).has_value();
    CHECK(late == kMany - int(shared::kMostFoes));
    SharedPlaces lead, own;
    std::vector<SharedPlaces::Foe> some(30);
    for (int i = 0; i < kMany; now += 200) {
        for (auto& f : some) f = {key(i++), {1, 2, 3}};
        CHECK(own.hear(*lead.packet(some, kMission, 3, now), kMission, 500));
    }
    int known = 0;
    for (int i = 0; i < kMany; ++i) known += own.where(key(i), 500).has_value();
    CHECK(known == int(shared::kMostFoes));
}
// Of those who have left: all of it in turn, no datagram too long, and nothing of a broken one. Who hears of himself knows better.
void ofLeavers() {
    SharedDamage a, b;
    uint64_t now = 1000;
    a.begin(kMission, 1, now); b.begin(kMission, 2, now);
    CHECK(!a.leavers(now));
    for (SharedDamage::Pilot id = 11; id <= 13; ++id) {
        SharedDamage was;
        was.begin(kMission, uint32_t(id), now);
        for (int i = 0; i < kFoes; ++i) { (void)was.step(key(i), kAp, By::Own, now); (void)was.step(key(i), kAp - int32_t(id), By::Own, now); }
        for (int n = 0; n < 6; ++n) if (const auto p = was.packet(now += 600)) CHECK(a.hear(id, *p, now));
    }
    CHECK(!a.leavers(now));                                    // they are still there
    for (const SharedDamage::Pilot id : {11, 12, 13}) a.forget(id);
    std::vector<uint8_t> one;
    for (int n = 0; n < 12; ++n, now += 500) {
        const auto p = a.leavers(now);
        CHECK(p && p->size() <= 1100 && !a.leavers(now + 100));
        one = *p;
        CHECK(b.hearLeavers(1, *p, now, 13) && !b.hear(1, *p, now));
    }
    for (int i = 0; i < kFoes; ++i) CHECK(*b.step(key(i), kAp, By::Own, now) == kAp - 11 - 12);
    CHECK(b.leavers(now));                                     // he tells of them in turn
    for (size_t n = 0; n < one.size(); ++n) CHECK(!b.hearLeavers(1, std::span(one).first(n), now, 0));
    auto longer = one; longer.push_back(0);
    CHECK(!b.hearLeavers(1, longer, now, 0) && !b.hearLeavers(0, one, now, 0));
    auto huge = one; huge.back() = 0xFF;
    CHECK(!b.hearLeavers(1, huge, now, 0));
    std::mt19937 rng(6);
    for (int i = 0; i < 20000; ++i) { auto noise = one; for (int k = 0; k < 3; ++k) noise[1 + rng() % (noise.size() - 1)] = uint8_t(rng()); (void)b.hearLeavers(1, noise, now, 0); }
    // From the try before: not at once, and then not of a mission begun again.
    SharedDamage c;
    c.begin(kMission, 3, now);
    c.meet(1, {kMission, 1}, now);
    c.begin(kMission, 4, now);
    CHECK(!c.hearLeavers(1, one, now, 0));
    a.begin(kMission, 9, now);
    CHECK(!a.leavers(now + 1000));
}
// This PC begins the mission again. What the other one still tells of the try before is not taken, unless he goes on with it.
void placesAnew() {
    SharedPlaces lead, own;
    const SharedPlaces::Foe foe{{9, 30201212, 0}, {5, 0, 0}};
    const auto tell = [&](uint32_t load, uint64_t now) { return own.hear(*SharedPlaces{}.packet({&foe, 1}, 2010, load, now), 2010, now); };
    CHECK(tell(7, 1000) && own.where(foe.key, 1000));
    own.begin(2000);
    CHECK(!own.where(foe.key, 2000) && !tell(7, 2100) && !own.where(foe.key, 2100));
    CHECK(tell(8, 2200) && own.where(foe.key, 2200) && !tell(7, 2300));
    own.begin(3000);
    CHECK(!tell(8, 3100) && !tell(8, 3000 + SharedPlaces::kTogether - 1) && tell(8, 3000 + SharedPlaces::kTogether));
    CHECK(tell(9, 24000));                                     // only now it is in the try that this PC is in
    own.begin(25000);
    CHECK(!tell(9, 25100) && tell(10, 25200));
    CHECK(tell(11, 26000));                                    // it goes first this time, and is heard at once
    own.begin(27000);
    CHECK(!own.where(foe.key, 27000) && tell(11, 27100) && own.where(foe.key, 27100));
}
// A hit in the first update of an enemy is counted, and once, whether its AP is seen with it or one update later.
void firstUpdate() {
    for (const bool later : {false, true}) {
        SharedDamage d;
        d.begin(kMission, 5, 1000);
        const SharedDamage::Hits hit{300, 0};
        CHECK(!d.step(key(0), later ? kAp : kAp - 300, hit, 1000) && !d.step(key(0), kAp - 300, SharedDamage::Hits{}, 1016) && !d.step(key(0), kAp - 300, SharedDamage::Hits{}, 1032));
        CHECK(d.own(key(0)) == 300);
        CHECK(!d.step(key(0), kAp - 350, SharedDamage::Hits{}, 1048) && !d.step(key(0), kAp - 350, SharedDamage::Hits{}, 1064) && d.own(key(0)) == 300);
        SharedDamage o;                                        // the friend: the 300 and the 50 that nobody did, nothing else
        o.begin(kMission, 6, 1000);
        (void)o.step(key(0), kAp, SharedDamage::Hits{}, 1000);
        CHECK(o.hear(1, *d.packet(2000), 2000) && *o.step(key(0), kAp, SharedDamage::Hits{}, 2000) == kAp - 350);
    }
}
void placesSent() {
    SharedPlaces lead, own;
    uint64_t there = 90000, here = 500;
    std::vector<SharedPlaces::Foe> all(40);
    float worst = 0;
    CHECK(!lead.packet({}, kMission, 3, there));
    for (int f = 0; f < 600; ++f, there += 16, here += 16) {
        for (size_t i = 0; i < all.size(); ++i) all[i] = {key(int(i)), {float(i) * 10 + .02f * float(there - 90000), 5, -3}}; // 20 m/s
        if (const auto p = lead.packet(all, kMission, 3, there)) {
            CHECK(p->size() <= 1100);
            CHECK(own.hear(*p, kMission, here) && !own.hear(*p, kMission, here) && !own.hear(*p, kMission + 1, here));
            CHECK(!lead.packet(all, kMission, 3, there + 10));
        }
        if (f > 20) { const auto at = own.where(key(4), here); CHECK(at); worst = std::max(worst, std::fabs((*at)[0] - all[4].at[0])); }
    }
    CHECK(worst < .7f && !own.where(key(35), here));           // the ones that matter least are not sent
    CHECK(own.where(key(4), here + 800) && !own.where(key(4), here + 1200));
    const auto stop = *own.where(key(4), here + 800);
    CHECK(std::fabs(stop[0] - all[4].at[0]) < 6);              // it does not run away when the line is silent
    all.resize(1);
    CHECK(own.hear(*lead.packet(all, kMission, 4, there + 200), kMission, here) && !own.where(key(4), here) && own.where(key(0), here));
    std::printf("places: %.2f m off at 20 m/s\n", worst);
}

// The shield of a boss: the same sums, but it comes back, and what was shot at a broken one is not kept.
struct Boss {
    SharedDamage d{shared::kShield};
    int32_t now{}, most{};
    void begin(int32_t v, uint32_t load, uint64_t t) { now = most = v; d.begin(kMission, load, t); (void)d.step(key(0), now, By::Own, t); }
    void hit(int32_t v, uint64_t t, By by = By::Own) { now = std::max(0, now - v); if (const auto want = d.step(key(0), now, by, t)) now = *want; }
};
void tell(Boss& from, Boss& to, uint64_t id, uint64_t& t) { t += 600; const auto p = from.d.packet(t); CHECK(p && to.d.hear(id, *p, t)); to.hit(0, t); }
void shields() {
    Boss a, b;
    uint64_t t = 1000;
    a.begin(1000, 3, t); b.begin(1000, 9, t);
    a.hit(400, t); a.hit(100, t, By::Friend);
    CHECK(a.now == 600);
    b.hit(700, t);
    tell(a, b, 1, t);                                          // 300 are left there, 400 come: broken
    CHECK(b.now == 0);
    tell(b, a, 2, t);
    CHECK(a.now == 0);
    a.hit(50, t);                                              // shots at a broken shield: nothing to take
    // The game gives it back, on every PC by itself.
    a.now = b.now = 1000;
    a.hit(0, t); b.hit(0, t);
    tell(a, b, 1, t); tell(b, a, 2, t);
    CHECK(a.now == 1000 && b.now == 1000);
    a.hit(300, t);
    tell(a, b, 1, t);
    CHECK(a.now == 700 && b.now == 700);
    // Hits of a friend that come while it is broken here are gone with it.
    b.hit(5000, t);
    tell(a, b, 1, t);
    a.hit(200, t);
    tell(a, b, 1, t);
    b.now = 1000; b.hit(0, t);
    CHECK(b.now == 1000);
    // Broken on one PC while it is not up on the other: it breaks there as soon as it is.
    {
        Boss c, d;
        c.begin(1000, 3, t); d.begin(1000, 9, t);
        c.hit(1000, t);
        tell(c, d, 1, t);
        CHECK(d.now == 0 && c.d.broken(key(0)) == 1 && d.d.broken(key(0)) == 1);
        tell(d, c, 2, t);
        c.now = 1000; c.hit(0, t);                             // up again here, and broken again
        c.hit(1000, t);
        tell(c, d, 1, t); tell(d, c, 2, t);
        CHECK(c.d.broken(key(0)) == 2 && d.d.broken(key(0)) == 1);
        d.now = 1000; d.hit(0, t);
        CHECK(d.now == 0 && d.d.broken(key(0)) == 2);
        tell(d, c, 2, t);
        c.now = d.now = 1000; c.hit(0, t); d.hit(0, t);
        tell(d, c, 2, t); tell(c, d, 1, t);
        CHECK(c.now == 1000 && d.now == 1000);
        // Opened to follow the friends: they hear nothing of it.
        d.d.opened(key(0), t); d.now = 0; d.hit(0, t);
        tell(d, c, 2, t);
        CHECK(c.now == 1000 && c.d.broken(key(0)) == 2);
    }
    // The packets of the two kinds are never taken for each other.
    SharedDamage ap;
    ap.begin(kMission, 5, t);
    t += 600;
    const auto p = a.d.packet(t);
    CHECK(p && (*p)[0] == shared::kShield && !ap.hear(1, *p, t));
    // The Ice Worm: never comes back, shot at by four over a bad line, until it is broken for all of them.
    std::mt19937 rng(5);
    std::vector<Boss> pc(4);
    std::vector<Mail> mail;
    for (size_t i = 0; i < 4; ++i) pc[i].begin(70000, uint32_t(20 + i), t);
    int64_t truth = 0;
    int broken = 0;
    for (int frame = 0; frame < 60 * 60 && broken < 4; ++frame, t += 16) {
        broken = 0;
        for (int i = 0; i < 4; ++i) {
            const int32_t v = rng() % 100 < 2 ? 300 + int32_t(rng() % 900) : 0;
            truth += std::min(v, pc[i].now);
            pc[i].hit(v, t);
            if (const auto sent = pc[i].d.packet(t)) for (int to = 0; to < 4; ++to) if (to != i && rng() % 100 >= 30) mail.push_back({t + 20 + rng() % 180, i, to, *sent});
            broken += pc[i].now == 0;
        }
        for (size_t k = 0; k < mail.size();) if (mail[k].due <= t) { CHECK(pc[mail[k].to].d.hear(100 + uint64_t(mail[k].from), mail[k].bytes, t)); mail[k] = std::move(mail.back()); mail.pop_back(); } else ++k;
    }
    CHECK(broken == 4 && truth >= 70000 && truth < 78000);     // no more than what was shot in the last moment
}
}  // namespace
int main() {
    causes(); shields();
    for (unsigned seed = 1; seed <= 200; ++seed) apart(seed);
    repairs();
    again();
    broken();
    ofLeavers();
    flood();
    placesSent();
    firstUpdate();
    placesAnew();
    squad(2, 0, 1);
    squad(2, .3, 2);
    squad(3, .1, 3);
    squad(4, .2, 4);
    std::puts("coop foes shared ok");
}
