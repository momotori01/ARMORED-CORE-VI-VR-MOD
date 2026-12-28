// The user's numbers for 2, 3 and 4 pilots (coop_numbers.hpp), and that each of them comes to where it counts, and only there: for the
// user's, for the least and the most, for some that are all different, and for those with a 1 where nothing is to be added.
#include "coop_foes_game.hpp"
#include "coop_foes_link.hpp"
#include "coop_foes_trial.hpp"
#include <cmath>
#include <vector>

namespace {
using coopnumbers::Table;
// What the user has written into the table. A change of it is a change here, too.
constexpr Table kUser{.copies{2, 2, 3}, .addedAp{1.f, 1.3f, 1.3f}, .addedAttack{1.f, 1.2f, 1.1f}, .loneAp{2.5f, 4.f, 5.f}, .loneAttack{1.2f, 1.3f, 1.3f},
    .bossAp{2.5f, 4.f, 5.f}, .otherAp{2.f, 3.f, 4.f}, .attack{1.2f, 1.3f, 1.3f}, .guardSeconds{2.f, 2.f, 3.f}, .friendPercent{20.f, 15.f, 10.f}};
constexpr Table kLeast{{1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {0, 0, 0}, {0, 0, 0}};
constexpr Table kMost{{4, 4, 4}, {10, 10, 10}, {3, 3, 3}, {10, 10, 10}, {3, 3, 3}, {10, 10, 10}, {10, 10, 10}, {3, 3, 3}, {10, 10, 10}, {100, 100, 100}};
constexpr Table kOther{{4, 3, 2}, {1.1f, 1.2f, 1.4f}, {1.5f, 1.7f, 1.9f}, {2.1f, 2.2f, 2.3f}, {2.5f, 2.6f, 2.7f}, {3.1f, 3.2f, 3.3f}, {4.1f, 4.2f, 4.3f}, {2.8f, 2.9f, 2.4f},
    {.5f, 1.5f, 2.5f}, {10, 33, 70}};
// A 1 says that there is nothing to add, not that it is another sort of enemy.
constexpr Table kSomeOnes{{1, 3, 1}, {1.3f, 1, 2}, {2, 1, 1}, {1, 4, 6}, {1, 1.4f, 1}, {1, 4, 1}, {2, 1, 4}, {1, 1.4f, 1}, {0, 2, 0}, {25, 0, 100}};
static_assert(coopnumbers::fits(kLeast) && coopnumbers::fits(kMost) && coopnumbers::fits(kOther) && coopnumbers::fits(kSomeOnes));

constexpr uintptr_t kMe = 0x7FF500000000, kPart = 0x7FF520000000, kHit = 0x7FF530000000;
struct One { cf::Kind kind; int32_t ap; bool added, boss, lone, any; };  // may be more; is, or belongs to, a boss; one there is only one of; made stronger at all
constexpr cf::Kind kDrone{3020, 30200000, 30200000, -1}, kWalker{4100, 41000100, 41000100, -1}, kLone{4200, 42000000, 42000000, -1}, kArm{4210, 42100000, 42100000, -1},
    kSea{6100, 61000000, 61000000, -1}, kLeg{6101, 61010000, 61010000, -1}, kShip{7400, 74001500, 74001001, -1}, kWorm{6250, 62500000, 62501000, -1},
    kHeli{5100, 51001000, 51001002, -1}, kMissile{7222, 72221000, 99801000, -1};
// This game makes every copy with an AP of 470, whoever it is of.
constexpr One kAll[]{{kDrone, 470, true, false, false, true}, {kWalker, 470, true, true, false, true}, {kLone, 42020, false, true, true, true}, {kArm, 3000, false, true, true, true},
    {kSea, 76400, false, true, true, true}, {kLeg, 9000, false, true, true, true}, {kShip, 2688, false, false, false, true}, {kWorm, 175000, false, false, false, false},
    {kHeli, 900, false, false, false, false}, {kMissile, 9000, false, false, false, false}};

void table(const Table& t, const char* name) {
    coopnumbers::table = t;
    for (unsigned crew = 1; crew <= 4; ++crew) for (const bool only : {false, true}) {
        const auto of = [&](const auto& row, unsigned n) { return n < 2 ? 1.f : float(row[n - 2]); };
        const auto ap = [&](const One& o) { return !o.any ? 1.f : only ? of(o.boss ? t.bossAp : t.otherAp, crew) : of(o.lone ? t.loneAp : t.addedAp, crew); };
        const auto attack = [&](const One& o, unsigned can) { return !o.any ? 1.f : only ? of(t.attack, can) : o.lone ? of(t.loneAttack, can) : o.added ? of(t.addedAttack, can) : 1.f; };
        Game g;
        g.block(kMe, 0x5000); g.block(kMe + 0x10000, 0x400); g.block(kMe + 0x30000, 0x100); g.block(kPart, 0x300); g.block(kHit, 0x300);
        g.poke<uint64_t>(kMe, g.base() + mem::rva::PlayerInsVtable); g.poke<uint64_t>(kMe + mem::off::Chr_Modules, kMe + 0x10000);
        g.poke<uint64_t>(kMe + 0x10000 + mem::off::Mod_Physics, kMe + 0x30000); g.poke<float>(kMe + 0x30000 + mem::off::Phys_Orientation + 12, 1.f);
        g.poke<uint64_t>(Game::wcm + mem::off::WCM_LocalPlayer, kMe); g.poke<uint64_t>(kPart + 8, kMe);
        std::vector<uintptr_t> chr;
        for (const auto& o : kAll) chr.push_back(g.spawn(o.kind.npc, o.kind.think, o.kind.model, o.ap, {float(chr.size()) * 30, 0, 60}));
        const auto helper = g.spawn(kDrone.npc, kDrone.think, kDrone.model, cf::Trial::kNeverFalls, {0, 0, 90});
        const auto with = g.spawn(kDrone.npc, kDrone.think, kDrone.model, 470, {30, 0, 90});
        g.poke(with + cf::off::Chr_Team, cf::Team::Support1);
        g.update(); g.update();
        cf::Trial trial;
        trial.squad(crew, only);
        trial.standing(crew);
        cf::HitStrength strength;
        uint64_t now = 1000, map = 1;
        const auto run = [&](int frames) {
            for (int i = 0; i < frames; ++i, now += 16) {
                (void)trial.step(g, now, true, map);
                (void)trial.after(g, now);
                auto a = trial.attack();                       // as in addon.cpp
                if (a.everybody || !a.bosses.empty() || a.added > 1.f || strength.wanted()) strength.set(a.factor, std::move(a.bosses), a.everybody, a.added);
                g.update();
            }
        };
        const auto takes = [&](uintptr_t by) {
            float in = 0;
            g.poke<float>(kHit + cf::off::Hit_ApFactor, 1.f);
            (void)cf::strengthenHit(g, strength, kPart, by, kHit, [&] { in = g.peek<float>(kHit + cf::off::Hit_ApFactor); return 0; });
            return in;
        };
        run(1500);
        CHECK(!trial.state().stopped);
        for (size_t i = 0; i < chr.size(); ++i) {
            const auto& o = kAll[i];
            const auto f = cf::read(g, chr[i]);
            const auto want = int32_t(std::lround(float(o.ap) * ap(o)));
            CHECK(f && f->ap == want && f->apMax == want && f->apBase == want && !trial.waits(*f) && std::fabs(trial.factor(*f) - ap(o)) < .01f);
            // Its copies: as many as the table says, each with the same AP and the same attack.
            std::vector<uintptr_t> all{chr[i]};
            for (const auto& c : trial.copies()) if (c.original == f->handle) all.push_back(c.chr);
            // Also of one that has no copy: for lack of room, or because the table has only one of it.
            CHECK(all.size() == (o.added && !only && crew > 1 ? t.copies[crew - 2] : 1u));
            for (const auto c : all) CHECK(cf::read(g, c)->apMax == want);
            for (unsigned can = crew; can >= 1; --can) {
                trial.standing(can);
                run(2);
                for (const auto c : all) CHECK(takes(c) == attack(o, can));
                CHECK(cf::read(g, chr[i])->apMax == want);     // the AP does not go by who can fight
            }
            trial.standing(crew);
        }
        run(2);
        // The one that never falls has a hit as the others, and nobody on the own side has one.
        CHECK(takes(with) == 1.f && takes(kMe) == 1.f && takes(0) == 1.f && cf::read(g, with)->apMax == 470);
        if (only) CHECK(cf::read(g, helper)->apMax == cf::Trial::kNeverFalls);
        // The next time alone, and they are still there: everything is given back, also by one that has more now than what never falls.
        ++map;
        trial.squad(1, only);
        trial.standing(1);
        run(600);
        for (size_t i = 0; i < chr.size(); ++i) CHECK(cf::read(g, chr[i])->apMax == kAll[i].ap && takes(chr[i]) == 1.f);
        // Once more with as many as before.
        ++map;
        trial.squad(crew, only);
        trial.standing(crew);
        run(600);
        for (size_t i = 0; i < chr.size(); ++i) CHECK(cf::read(g, chr[i])->apMax == int32_t(std::lround(float(kAll[i].ap) * ap(kAll[i]))));
    }
    // The stagger does not ask for the choice.
    CHECK(cf::guardMs(0) == 0 && cf::guardMs(1) == 0 && cf::guardMs(5) == cf::guardMs(4));
    for (unsigned n = 2; n <= 4; ++n) CHECK(std::fabs(double(cf::guardMs(n)) - t.guardSeconds[n - 2] * 1000.) < 1 && std::fabs(cf::friendPart(n) * 100 - t.friendPercent[n - 2]) < 1e-4);
    CHECK(cf::friendPart(0) == cf::friendPart(2) && cf::friendPart(1) == cf::friendPart(2));
    // The host's rules count with the same number of enemies.
    CHECK(!cf::Trial::scaleFor(1) && !cf::Trial::scaleFor(5));
    for (unsigned n = 2; n <= 4; ++n) CHECK(cf::Trial::scaleFor(n)->copies == t.copies[n - 2] && cf::Trial::scaleFor(n)->durability == t.addedAp[n - 2]);
    std::printf("  %s: ok\n", name);
}
}  // namespace
int main() {
    CHECK(coopnumbers::table == Table{} && Table{} == kUser);
    table(kUser, "the user's");
    table(kLeast, "the least");
    table(kMost, "the most");
    table(kOther, "all different");
    table(kSomeOnes, "some ones");
    std::puts("coop_numbers: ok");
}
