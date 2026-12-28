// The strain of one enemy on two to four PCs over a bad line. Every PC has a fake game that treats the strain as the real one
// does (0x14086EC10, 0x140871430): a quick part that is gone after 1.5 s, a lasting one, a stagger only with a hit, then a pause.
#include "coop_fighters.hpp"
#include "coop_pinned.hpp"
#include "coop_foes_game.hpp"
#include "coop_foes_link.hpp"
#include "coop_foes_trial.hpp"
#include <memory>
#include <random>

namespace {
using cf::FoeLink;
constexpr uint64_t kPuppet = 0xFFFFFFFF13B00000ull;
constexpr uintptr_t kShot = 0x7FF540000000;                    // the hit that is being worked on

struct Gun { double every{}; int quick{}, lasting{}; };
struct Pc {
    Game g;
    FoeLink link;
    cf::HitWatch hits;
    cf::StaggerRows rows;
    uintptr_t me{}, foe{}, part{}, puppets{};
    uint32_t load{};
    bool shares = true, reacts = false;                        // reacts: the game's own reaction without a hit (coop_foes_reaction.hpp)
    unsigned given = 0;
    double t = 0, downUntil = 0, next = 0;
    std::vector<double> nextPuppet = std::vector<double>(4), staggered;
    Gun gun;
    int limit = 0;
    bool asked = false, stiff = false;
    std::unique_ptr<cf::Trial> trial;                          // how many enemies there are and how strong, as addon.cpp has it
    unsigned fights = 1;                                       // what that is told of the pilots who can fight
    unsigned able = 0;                                         // and what the guard after a stagger goes by (guardMs)
    int32_t mission = 4242;                                    // the guard and the friends' part ask for it, as addon.cpp does
    bool guarded = false;
    std::vector<double> open;                                  // when a guard was over
    unsigned changed = 0;                                      // own hits that came to the game with another strain

    explicit Pc(uint32_t loaded, float factor, int32_t ap = 10000000) : load(loaded) {
        foe = g.spawn(30200000, 30200000, 3020, ap, {0, 0, 60});
        part = foe + 0x90000;
        g.block(part, 0x300); g.block(part + 0x1000, 0x800);
        g.poke<uint64_t>(foe + 0x10000 + cf::off::Mod_Strain, part); g.poke<uint64_t>(part, g.base() + cf::rva::StrainVtable); g.poke<uint64_t>(part + 8, foe);
        for (size_t i = 0; i < 2; ++i) for (const auto at : {cf::off::Sum_List, cf::off::Sum_ListEnd}) g.poke<uint64_t>(sum(i) + at, part + 0x1000 + i * 0x400);
        me = 0x7FF500000000; puppets = 0x7FF510000000;
        g.block(me, 0x5000); g.block(me + 0x10000, 0x400); g.block(me + 0x30000, 0x100); g.block(kShot, 0x300);
        g.poke<uint64_t>(me, g.base() + mem::rva::PlayerInsVtable); g.poke<uint64_t>(me + cf::off::Chr_Handle, 0xFFFFFFFF13800000ull);
        g.poke<uint64_t>(me + mem::off::Chr_Modules, me + 0x10000); g.poke<uint64_t>(me + 0x10000 + mem::off::Mod_Physics, me + 0x30000);
        g.poke<float>(me + 0x30000 + mem::off::Phys_Orientation + 12, 1.f);
        g.poke<uint64_t>(Game::wcm + mem::off::WCM_LocalPlayer, me);
        g.poke<uint64_t>(foe + cf::off::Chr_LastAttacker, mem::kNoHandle);
        for (uint64_t i = 0; i < 4; ++i) { g.block(puppets + i * 0x10000, 0x400); g.poke<uint64_t>(puppets + i * 0x10000 + cf::off::Chr_Handle, kPuppet + i); }
        for (int i = 0; i < 3; ++i) g.update();
        if (factor > 1) {
            const auto f = cf::read(g, foe);
            CHECK(f && rows.raise(g, *f, factor));
            g.rows.push_back(g.peek<uint64_t>(foe + 0x40008));
        }
        limit = cf::StaggerRows::limit(g, foe);
        CHECK(limit == int(std::lround(374 * factor)));
    }
    uintptr_t sum(size_t i) const { return part + cf::off::Strain_Of[i]; }
    int all(size_t i = 0) const { return g.peek<int32_t>(sum(i) + cf::off::Sum_All); }
    bool down() const { return g.peek<uint8_t>(part + cf::off::Strain_Down) != 0; }
    void total(uintptr_t s) { g.poke<int32_t>(s + cf::off::Sum_All, g.peek<int32_t>(s + cf::off::Sum_Quick) + int32_t(g.peek<float>(s + cf::off::Sum_Lasting))); }
    void drop(uintptr_t s) {                                   // the oldest one
        const auto from = g.peek<uint64_t>(s + cf::off::Sum_List), to = g.peek<uint64_t>(s + cf::off::Sum_ListEnd);
        CHECK(to > from);
        g.poke<int32_t>(s + cf::off::Sum_Quick, g.peek<int32_t>(s + cf::off::Sum_Quick) - g.peek<int32_t>(from));
        for (auto a = from; a + 8 < to; a += 8) g.poke<uint64_t>(a, g.peek<uint64_t>(a + 8));
        g.poke<uint64_t>(s + cf::off::Sum_ListEnd, to - 8);
    }
    void clear(uintptr_t s) { g.poke<uint64_t>(s + cf::off::Sum_ListEnd, g.peek<uint64_t>(s + cf::off::Sum_List)); }
    void hit(uintptr_t by, int most, int stays) {
        g.poke<int32_t>(kShot + cf::off::Hit_Quick, most); g.poke<int32_t>(kShot + cf::off::Hit_Lasting, stays); g.poke<float>(kShot + cf::off::Hit_StrainFactor, 1.f);
        (void)cf::countHit(g, hits, part, by, [&] { return cf::softenHit(g, hits, part, by, kShot, [&] {
            const float factor = g.peek<float>(kShot + cf::off::Hit_StrainFactor);
            changed += by == me && factor != 1.f;
            const int quick = int(float(most) * factor), lasting = int(float(stays) * factor);
            for (size_t i = 0; i < 2; ++i) {
                const auto s = sum(i);
                if (g.peek<float>(s + cf::off::Sum_Rest) > 0) continue;
                g.poke<float>(s + cf::off::Sum_Lasting, g.peek<float>(s + cf::off::Sum_Lasting) + float(lasting));
                if ((g.peek<uint64_t>(s + cf::off::Sum_ListEnd) - g.peek<uint64_t>(s + cf::off::Sum_List)) / 8 >= 0x20) drop(s);
                if (!down()) {
                    const auto to = g.peek<uint64_t>(s + cf::off::Sum_ListEnd);
                    g.poke<int32_t>(to, quick); g.poke<float>(to + 4, 1.5f); g.poke<uint64_t>(s + cf::off::Sum_ListEnd, to + 8);
                }
                g.poke<int32_t>(s + cf::off::Sum_Quick, g.peek<int32_t>(s + cf::off::Sum_Quick) + quick);
                total(s);
            }
            // One that adds nothing has no reaction, however full the gauge is (0x1409A96BB).
            if ((quick > 0 || lasting > 0) && !down() && g.peek<float>(sum(0) + cf::off::Sum_Rest) <= 0 && all() >= limit) falls();
            return 0;
        }); });
        CHECK(g.peek<float>(kShot + cf::off::Hit_StrainFactor) == 1.f);
    }
    void falls() {
        g.poke<uint8_t>(part + cf::off::Strain_Down, 1);
        for (size_t i = 0; i < 2; ++i) clear(sum(i));
        downUntil = t + 1.;
        staggered.push_back(t);
    }
    void game(double dt, const std::vector<Gun>& friends, double puppetsHit, std::mt19937& rng) {
        t += dt;
        if (std::exchange(asked, false) && !down() && !stiff) falls();   // at the end of its own update; it is seen in the next one
        if (gun.every > 0) for (; next <= t; next += gun.every) hit(me, gun.quick, gun.lasting);
        std::uniform_real_distribution<> chance(0, 1);
        for (size_t i = 0; i < friends.size(); ++i) if (friends[i].every > 0)
            for (; nextPuppet[i] <= t; nextPuppet[i] += friends[i].every) if (chance(rng) < puppetsHit) hit(puppets + i * 0x10000, friends[i].quick, friends[i].lasting);
        if (down() && t >= downUntil) {
            g.poke<uint8_t>(part + cf::off::Strain_Down, 0);
            for (size_t i = 0; i < 2; ++i) { g.poke<int32_t>(sum(i) + cf::off::Sum_Quick, 0); g.poke<float>(sum(i) + cf::off::Sum_Lasting, 0); total(sum(i)); g.poke<float>(sum(i) + cf::off::Sum_Rest, 1.5f); }
        }
        for (size_t i = 0; i < 2; ++i) {
            const auto s = sum(i);
            if (!down()) {
                for (auto a = g.peek<uint64_t>(s + cf::off::Sum_List); a < g.peek<uint64_t>(s + cf::off::Sum_ListEnd);) {
                    g.poke<float>(a + 4, g.peek<float>(a + 4) - float(dt));
                    if (g.peek<float>(a + 4) <= 0) drop(s); else a += 8;
                }
                if (g.peek<uint64_t>(s + cf::off::Sum_List) == g.peek<uint64_t>(s + cf::off::Sum_ListEnd))
                    g.poke<float>(s + cf::off::Sum_Lasting, std::max(0.f, g.peek<float>(s + cf::off::Sum_Lasting) - 60.f * float(dt)));
                total(s);
            }
            if (const auto rest = g.peek<float>(s + cf::off::Sum_Rest); rest >= 0) g.poke<float>(s + cf::off::Sum_Rest, rest - float(dt));
        }
    }
};
struct Line { double loss = 0, twice = 0; int from = 20, to = 60; };
struct Squad {
    std::vector<std::unique_ptr<Pc>> pcs;
    struct Mail { uint64_t at; size_t to, from; std::vector<uint8_t> b; };
    std::vector<Mail> mail;
    std::mt19937 rng;
    Line line;
    uint64_t now = 100000;
    double puppetsHit = 1;
    std::vector<bool> away = std::vector<bool>(4), loading = std::vector<bool>(4);  // loading: no world here, but it hears and is asked for packets
    Squad(size_t n, float factor, unsigned seed, Line l = {}) : rng(seed), line(l) { for (size_t i = 0; i < n; ++i) pcs.push_back(std::make_unique<Pc>(uint32_t(7 + i), factor)); }
    void run(double seconds) {
        std::uniform_real_distribution<> chance(0, 1);
        for (double end = pcs[0]->t + seconds; pcs[0]->t < end;) {
            now += 11;
            for (size_t i = 0; i < pcs.size(); ++i) {
                if (away[i]) { pcs[i]->t += .011; continue; }
                if (loading[i]) { pcs[i]->t += .011; CHECK(pcs[i]->link.packets(0, now).empty()); continue; }
                auto& p = *pcs[i];
                std::vector<Gun> guns(4);
                std::vector<uint64_t> handles;
                for (size_t k = 0; k < pcs.size(); ++k) if (k != i && !away[k] && !loading[k]) { guns[k] = pcs[k]->gun; handles.push_back(kPuppet + k); }
                p.game(.011, guns, puppetsHit, rng);
                if (p.trial) { p.trial->standing(p.fights); (void)p.trial->step(p.g, now, true, 1); p.g.update(); }
                cf::FoeLink::Frame frame{p.mission, p.load, i == 0, handles, {}, false, p.shares ? &p.hits : nullptr};
                if (p.reacts) frame.staggers = [&p](const cf::Foe& f) { CHECK(f.chr == p.foe && !p.asked); ++p.given; return p.asked = true; };
                frame.guard = cf::guardMs(cf::Trial::pilotsIn(p.mission, p.able));
                frame.share = cf::friendPart(cf::Trial::pilotsIn(p.mission, p.able));
                frame.self = i + 1;
                if (p.trial) {
                    frame.copies = p.trial->copies();
                    frame.factor = [&p](const cf::Foe& f) { return p.trial->factor(f); };
                    frame.waits = [&p](const cf::Foe& f) { return p.trial->waits(f); };
                }
                p.link.update(p.g, frame, now);
                if (p.trial) if (const auto h = p.trial->after(p.g, now)) p.link.change(p.g, h->original, h->copy);
                const bool guards = p.hits.guards(p.g.peek<uint64_t>(p.foe + cf::off::Chr_Handle));
                if (std::exchange(p.guarded, guards) && !guards) p.open.push_back(p.t);
                for (const auto& b : p.link.packets(p.load, now)) for (size_t k = 0; k < pcs.size(); ++k) if (k != i && !away[k])
                    for (int c = chance(rng) < line.twice ? 2 : 1; c > 0; --c) if (chance(rng) >= line.loss)
                        mail.push_back({now + uint64_t(std::uniform_int_distribution<>(line.from, line.to)(rng)), k, i, b});
                CHECK(p.link.counts().refused == 0);
            }
            for (size_t i = 0; i < mail.size();) {
                if (mail[i].at > now) { ++i; continue; }
                if (!away[mail[i].to]) (void)pcs[mail[i].to]->link.hear(mail[i].from + 1, mail[i].from == 0, mail[i].b, now);
                mail[i] = std::move(mail.back()); mail.pop_back();
            }
        }
    }
    // Every PC has the same number of them, each within `apart` seconds. One that has begun on a PC in the very last moment is
    // still on its way to the others (42v: at 40.007 s of 40.007 s, 2 of 216 runs): only that one may be missing.
    size_t same(double apart) const {
        size_t n = pcs[0]->staggered.size();
        for (const auto& p : pcs) n = std::min(n, p->staggered.size());
        for (const auto& p : pcs) {
            CHECK(p->staggered.size() <= n + 1 && (p->staggered.size() == n || p->t - p->staggered[n] < .001 * (line.to + 100)));
            for (size_t i = 0; i < n; ++i) CHECK(std::fabs(p->staggered[i] - pcs[0]->staggered[i]) < apart);
        }
        return n;
    }
};

// A gauge for every pilot. What one game would do with the own hits and a quarter of the friends' ones.
size_t alone(Gun own, const std::vector<Gun>& friends, float factor, double seconds) {
    Squad one(1, factor, 1);
    auto& p = *one.pcs[0];
    p.gun = own;
    std::vector<Gun> guns(4);
    for (size_t i = 0; i < friends.size(); ++i) guns[i] = {friends[i].every * 4, friends[i].quick, friends[i].lasting};
    for (int f = 0; f < int(seconds / .011); ++f) p.game(.011, guns, 1, one.rng);
    return p.staggered.size();
}
Line lineOf(unsigned seed) { return {seed % 2 ? .2 : 0., seed % 3 ? .1 : 0., 20, seed > 3 ? 140 : 60}; }
void oneShoots() {
    // One of four shoots: as in a sortie of one for it, and the enemy staggers for all.
    for (unsigned seed = 1; seed <= 6; ++seed) {
        Squad s(4, 1, seed, lineOf(seed));
        s.puppetsHit = .9;
        s.pcs[seed % 4]->gun = {.1, 24, 8};
        s.run(40);
        const auto n = s.same(.6), real = alone({.1, 24, 8}, {}, 1, 40);
        std::printf("  one of 4 shoots, line %u: %zu staggers, in a sortie of one: %zu\n", seed, n, real);
        CHECK(n >= 5 && n + 1 >= real && n <= real + 1);
    }
}
void allShoot() {
    // All shoot. No more staggers than the fullest gauge gives, and never two in a row for two gauges that are full together.
    const Gun guns[4]{{.1, 10, 4}, {.4, 45, 20}, {.07, 7, 3}, {.9, 100, 60}};
    for (unsigned n = 2; n <= 4; ++n) for (unsigned seed = 1; seed <= 6; ++seed) {
        Squad s(n, 1, seed, lineOf(seed));
        s.puppetsHit = seed == 4 ? .5 : .9;
        size_t most = 0;
        for (size_t i = 0; i < n; ++i) {
            s.pcs[i]->gun = guns[i];
            std::vector<Gun> others;
            for (size_t k = 0; k < n; ++k) if (k != i) others.push_back(guns[k]);
            most = std::max(most, alone(guns[i], others, 1, 40));
        }
        s.run(40);
        const auto times = s.same(.6);
        std::printf("  %u PCs, line %u: %zu staggers, the fullest gauge alone: %zu\n", n, seed, times, most);
        CHECK(times >= 1 && times + 2 >= most && times <= most + 2);
        for (const auto& p : s.pcs) for (size_t i = 1; i < p->staggered.size(); ++i) CHECK(p->staggered[i] - p->staggered[i - 1] > 2.5);
    }
}
void sameGuns() {
    // The gauges of all are full in the same moment, again and again: one stagger each time.
    for (unsigned seed = 1; seed <= 6; ++seed) {
        Squad s(4, 1, seed, lineOf(seed));
        for (auto& p : s.pcs) p->gun = {.1, 20, 8};
        s.run(40);
        const auto n = s.same(.6);
        CHECK(n >= 5);
        for (const auto& p : s.pcs) for (size_t i = 1; i < n; ++i) CHECK(p->staggered[i] - p->staggered[i - 1] > 2.5);
    }
}
void oneFalls() {
    // One lies on the ground from the middle on: the gauges of the others fill as before.
    for (unsigned seed = 1; seed <= 6; ++seed) {
        Squad s(4, 1, seed, lineOf(seed));
        s.pcs[0]->gun = {.1, 24, 8};
        s.pcs[1]->gun = {.1, 20, 8};
        s.run(20);
        const auto n = s.same(.6);
        s.pcs[0]->gun = {};
        s.run(20);
        const auto after = s.same(.6) - n, real = alone({.1, 20, 8}, {}, 1, 20);
        std::printf("  one of 4 falls, line %u: %zu staggers before, %zu after, for one alone: %zu\n", seed, n, after, real);
        CHECK(n >= 3 && after + 1 >= real && after >= 2);
    }
}
// The host's choice of the difficulty changes how many enemies there are, their AP and their attack, never the strain (the user,
// 12-26: off is as on, or a squad could keep an enemy down). The enemies' side of addon.cpp, Trial and FoeLink, with what the
// room makes of each choice (coop_scale.cpp). All shoot; the last one falls, then the host, too, then only the host lies there, and
// all are up again. The line is the same for all three, so every gauge has to be the same in every tenth of a second.
enum class Choice { Off, Add, Strengthen };
struct Story { std::vector<std::vector<double>> staggers; std::vector<int> gauges; bool operator==(const Story&) const = default; };
constexpr Gun kFour[4]{{.1, 24, 8}, {.4, 45, 20}, {.07, 7, 3}, {.9, 100, 60}};
Story story(unsigned n, Choice choice, bool reacts, bool guard = true, int32_t model = 0) {
    constexpr int32_t kAp = 9000;
    const int late = reacts ? 120 : 30;                        // ms
    const unsigned made = choice == Choice::Off ? 1 : n;       // SteamSquad::difficulty()
    Squad s(0, 1, 1, {0, 0, late, late});
    s.puppetsHit = 2;                                          // always: nothing here goes by chance
    for (unsigned i = 0; i < n; ++i) {
        s.pcs.push_back(std::make_unique<Pc>(7 + i, 1.f, kAp));
        auto& p = *s.pcs.back();
        p.g.makes = 4;                                         // the first places of the creator are those of the friends (kPuppet)
        p.reacts = reacts;
        p.trial = std::make_unique<cf::Trial>();
        p.trial->squad(made, choice == Choice::Strengthen);
        if (model) p.g.poke<int32_t>(p.foe + cf::off::Chr_Model, model);
    }
    Story out;
    std::vector<int> lay(n, 1);
    const auto part = [&](int tenths, std::vector<unsigned> down) {
        if (n == 1) down.clear();
        unsigned up = 0;
        for (unsigned i = 0; i < n; ++i) {
            const bool lies = std::find(down.begin(), down.end(), i) != down.end();
            up += !lies;
            if (lay[i] && !lies) { s.pcs[i]->next = s.pcs[i]->t; for (auto& p : s.pcs) p->nextPuppet[i] = p->t; }
            lay[i] = lies;
            s.pcs[i]->gun = lies ? Gun{} : kFour[i];
        }
        for (auto& p : s.pcs) { p->fights = coopfighters::shown(n, made, up); p->able = guard ? coopfighters::shown(n, coopfighters::kMost, up) : 0; }
        while (tenths--) { s.run(.1); for (const auto& p : s.pcs) out.gauges.push_back(p->all()); }
    };
    part(120, {});
    part(80, {n - 1});
    if (n > 2) part(60, {0, n - 1});
    part(40, {0});
    part(120, {});
    CHECK(s.same(.6) >= 4);
    // And the choice does what it says to everything else.
    const auto more = choice == Choice::Add && n > 1 ? *cf::Trial::scaleFor(n) : cf::Reinforcements::Scale{};
    const float ap = choice == Choice::Strengthen ? coopnumbers::of(coopnumbers::table.otherAp, n, 1.f) : more.durability;
    for (const auto& p : s.pcs) {
        const auto f = cf::read(p->g, p->foe);
        CHECK(f && f->apMax == int32_t(std::lround(kAp * ap)) && p->trial->copies().size() == more.copies - 1);
        CHECK(cf::StaggerRows::limit(p->g, p->foe) == 374);
        out.staggers.push_back(p->staggered);
        CHECK((n > 1 && guard && !model) ? !p->open.empty() : p->open.empty() && !p->changed);
    }
    return out;
}
void sameByChoice() {
    for (unsigned n = 1; n <= 4; ++n) for (const bool reacts : {false, true}) {
        const auto off = story(n, Choice::Off, reacts);
        CHECK(off == story(n, Choice::Add, reacts));
        CHECK(off == story(n, Choice::Strengthen, reacts));
        std::printf("  %u pilots, the same with each choice: %zu staggers\n", n, off.staggers[0].size());
        if (n > 1) continue;
        // One alone: as the game has it without any of this.
        Squad one(1, 1, 1);
        one.pcs[0]->shares = false;
        one.pcs[0]->gun = kFour[0];
        Story plain;
        for (size_t i = 0; i < off.gauges.size(); ++i) { one.run(.1); plain.gauges.push_back(one.pcs[0]->all()); }
        plain.staggers.push_back(one.pcs[0]->staggered);
        CHECK(off == plain);
    }
}
// After every stagger a guard, the longer the more can fight: a squad cannot knock an enemy down by turns. On every PC at the same
// time, also over a bad line. In this game it lies there for 1 s and takes nothing for 1.5 s more.
void guardAfterwards() {
    for (unsigned n = 1; n <= 4; ++n) for (unsigned seed = 1; seed <= 6; ++seed) {
        Squad s(n, 1, seed, lineOf(seed));
        s.puppetsHit = .9;
        for (auto& p : s.pcs) { p->gun = {.1, 60, 20}; p->able = n; p->reacts = seed % 2; }  // each could do it alone in half a second
        s.run(40);
        // To the next stagger of all: one that has begun on one PC only would find no hit on the others.
        while (!std::all_of(s.pcs.begin(), s.pcs.end(), [](const auto& p) { return p->down(); })) s.run(.005);
        for (auto& p : s.pcs) p->gun = {};
        s.run(8);
        const auto times = s.same(.6);
        const double guard = double(cf::guardMs(n)) / 1000.;
        const auto first = [&](size_t i) { double t = 1e9; for (const auto& p : s.pcs) t = std::min(t, p->staggered[i]); return t; };
        double least = 1e9, most = 0;
        for (size_t i = 1; i < times; ++i) { const auto t = first(i) - first(i - 1) - 2.5; least = std::min(least, t); most = std::max(most, t); }
        double apart = 0;
        for (const auto& p : s.pcs) {
            CHECK(p->open.size() == (n > 1 ? times : 0) && (n > 1 || !p->changed));
            for (size_t i = 0; i < p->open.size(); ++i) {
                apart = std::max(apart, std::fabs(p->open[i] - s.pcs[0]->open[i]));
                CHECK(std::fabs(p->open[i] - p->staggered[i] - 2.5 - guard) < .05);
            }
        }
        std::printf("  %u pilots, line %u: %zu staggers, up for %.2f to %.2f s, the guards end within %.2f s\n", n, seed, times, least, most, apart);
        CHECK(times >= 5 && least > guard - .03 && most < guard + .6 && apart < .6);
    }
}
// It goes by who can fight now: at once when somebody falls, and one that is over does not come again for who gets up.
void guardChanges() {
    CHECK(!cf::guardMs(0) && !cf::guardMs(1) && cf::guardMs(2) == 1000 && cf::guardMs(3) == 2000 && cf::guardMs(4) == 3000 && cf::guardMs(5) == 3000);
    CHECK(coopfighters::shown(0, coopfighters::kMost, 0) == 0 && coopfighters::shown(4, coopfighters::kMost, 0) == 1 && coopfighters::shown(4, coopfighters::kMost, 3) == 3);
    CHECK(cf::guardMs(cf::Trial::pilotsIn(3230, 4)) == 0 && cf::guardMs(cf::Trial::pilotsIn(2030, 4)) == 3000);  // the Ice Worm's mission
    using Told = std::vector<std::pair<double, unsigned>>;     // seconds after it is up: so many can fight
    const auto lasts = [](const Told& told) {
        Squad s(4, 1, 9);
        for (auto& p : s.pcs) { p->reacts = true; p->able = 4; }
        s.run(3.2);
        s.pcs[0]->next = s.pcs[0]->t;
        for (auto& p : s.pcs) p->nextPuppet[0] = p->t;
        s.pcs[0]->gun = {.1, 60, 20};
        while (s.pcs[0]->staggered.empty()) s.run(.005);
        s.pcs[0]->gun = {};
        const auto up = s.pcs[0]->staggered[0] + 2.5;
        for (const auto& [at, can] : told) { s.run(up + at - s.pcs[0]->t); for (auto& p : s.pcs) p->able = can; }
        s.run(up + 6 - s.pcs[0]->t);
        CHECK(s.same(.6) == 1);
        for (const auto& p : s.pcs) CHECK(p->open.size() == 1 && std::fabs(p->open[0] - s.pcs[0]->open[0]) < .2);
        return s.pcs[0]->open[0] - up;
    };
    const auto is = [&](const Told& told, double seconds) { const auto t = lasts(told); std::printf("  the guard: %.2f s, as it should be %.2f\n", t, seconds); CHECK(std::fabs(t - seconds) < .05); };
    is({}, 3);
    is({{.5, 3}}, 2);
    is({{.5, 2}}, 1);
    is({{1.5, 2}}, 1.5);
    is({{.5, 1}}, .5);
    is({{.5, 1}, {.8, 4}}, .5);
    is({{.5, 2}, {.8, 4}}, 3);
}
// The Ice Worm has none, and without a guard everything is as before.
void noGuard() {
    for (const bool reacts : {false, true}) {
        const auto worm = story(4, Choice::Off, reacts, true, cf::kWorm), was = story(4, Choice::Off, reacts, false);
        CHECK(worm.staggers == was.staggers && worm.gauges == was.gauges);
        const auto with = story(4, Choice::Off, reacts);
        std::printf("  4 pilots: %zu staggers with the guard, %zu without\n", with.staggers[0].size(), was.staggers[0].size());
        CHECK(with.staggers[0].size() < was.staggers[0].size());
    }
}
void aQuarter() {
    // One shoots, the other one only looks on; its puppet of the first one hits, too. A quarter in the gauge of that one.
    Squad s(2, 8, 3);
    s.pcs[0]->gun = {.2, 60, 10};
    s.run(4);
    double most = 0;
    for (int i = 0; i < 300; ++i) {
        s.run(.05);
        CHECK(s.pcs[0]->all(0) == s.pcs[0]->all(1) && s.pcs[1]->all(0) == s.pcs[1]->all(1) && s.pcs[1]->all() >= 0);
        most = std::max(most, std::fabs(s.pcs[0]->all() * cf::friendPart(2) - s.pcs[1]->all()));
    }
    std::printf("  one shoots, one looks on: %.0f away from a quarter at most; %d and %d now\n", most, s.pcs[0]->all(), s.pcs[1]->all());
    CHECK(most <= 40);                                         // a quarter of a shot whose packet is under way, and of the first few
    CHECK(s.pcs[0]->staggered.empty() && s.pcs[1]->staggered.empty());
    s.pcs[0]->gun = {};
    s.run(30);                                                 // everything is gone again, without a rest
    for (const auto& p : s.pcs) CHECK(p->all() == 0);
}
// The Ice Worm's mission is the same for two, three and four: a friend's hit adds a fifth there (the user's 20 % for two, written in here and not
// read from the table), while it is less for three and four in every other one. With the user's table.
void sameForTheWorm() {
    for (unsigned n = 0; n <= 4; ++n) CHECK(std::fabs(cf::friendPart(cf::Trial::pilotsIn(3230, n)) - .20) < 1e-6);
    constexpr std::array<double, 3> kElsewhere{.20, .15, .10};
    for (const int32_t mission : {3230, 2030}) for (unsigned n = 2; n <= 4; ++n) {
        Squad s(n, 8, 3);
        for (auto& p : s.pcs) { p->able = n; p->mission = mission; }
        s.run(.1);
        s.pcs[0]->gun = {.2, 60, 10};
        s.run(4);
        const double part = mission == 3230 ? .20 : kElsewhere[n - 2];
        double most = 0, own = 0;
        std::array<double, 4> its{};
        for (int i = 0; i < 200; ++i) {
            s.run(.05);
            own += s.pcs[0]->all();
            for (unsigned k = 1; k < n; ++k) { most = std::max(most, std::fabs(s.pcs[0]->all() * part - s.pcs[k]->all())); its[k] += s.pcs[k]->all(); }
        }
        std::printf("  mission %d, %u pilots: %.1f away from %.0f %% at most, %.2f %% on the whole\n", mission, n, most, part * 100, its[1] / own * 100);
        CHECK(most <= 160 * part + 2 * cf::kSoftened);         // as in anyShare()
        for (unsigned k = 1; k < n; ++k) CHECK(std::fabs(its[k] / own - part) < .02);  // the numbers of the table are .05 from each other
        CHECK(s.pcs[0]->staggered.empty() && s.pcs[1]->staggered.empty());
    }
}
// The user's table may say anything from nothing to all of it, another part for each number of pilots, and a guard of 0 to 10 s.
void anyShare() {
    for (const float percent : {0.f, 1.f, 50.f, 100.f}) for (unsigned n = 2; n <= 4; ++n) {
        coopnumbers::table.friendPercent = {5.f, 5.f, 5.f};
        coopnumbers::table.friendPercent[n - 2] = percent;
        Squad s(n, 8, 3);
        for (auto& p : s.pcs) p->able = n;
        s.run(.1);                                             // a hit before the first update is told to nobody, and the lasting part of it stays
        s.pcs[0]->gun = {.2, 60, 10};
        s.run(4);
        const double part = percent / 100.;
        double most = 0;
        for (int i = 0; i < 200; ++i) { s.run(.05); for (unsigned k = 1; k < n; ++k) most = std::max(most, std::fabs(s.pcs[0]->all() * part - s.pcs[k]->all())); }
        std::printf("  %.0f %% of a friend's hit, %u pilots: %.1f away from it at most\n", percent, n, most);
        // As in aQuarter(). And of the softened hits of the puppet two at a time: the one that is given back only in the next update, and
        // the one of 1.5 s ago, if the game takes it out an update after what was given back for it.
        CHECK(most <= 160 * part + 2 * cf::kSoftened);
        CHECK(s.pcs[0]->staggered.empty() && s.pcs[1]->staggered.empty());
    }
    for (const float seconds : {0.f, .5f, 10.f}) for (const float percent : {0.f, 25.f, 100.f}) for (unsigned n = 2; n <= 4; ++n) for (unsigned seed = 1; seed <= 3; ++seed) {
        coopnumbers::table.guardSeconds.fill(seconds);
        coopnumbers::table.friendPercent.fill(percent);
        Squad s(n, 1, seed, lineOf(seed));
        s.puppetsHit = .9;
        for (auto& p : s.pcs) { p->gun = {.1, 40, 10}; p->able = n; p->reacts = seed % 2; }
        s.run(45);
        while (!std::all_of(s.pcs.begin(), s.pcs.end(), [](const auto& p) { return p->down(); })) s.run(.005);
        for (auto& p : s.pcs) p->gun = {};
        s.run(3);
        const auto times = s.same(.6);
        double least = 1e9, most = 0;
        for (size_t i = 1; i < times; ++i) { const auto t = s.pcs[0]->staggered[i] - s.pcs[0]->staggered[i - 1] - 2.5; least = std::min(least, t); most = std::max(most, t); }
        if (seed == 1) std::printf("  a guard of %.1f s, %.0f %% of a friend's hit, %u pilots: %zu staggers, up for %.2f to %.2f s\n", seconds, percent, n, times, least, most);
        CHECK(times >= 3 && least > seconds - .6);
    }
    coopnumbers::table = kPinned;
}
void nobodyHitsHere() {
    // Without the game's own reaction (another version of the game): the puppets of the others miss all the time, and the own
    // pilot does not shoot, so it cannot stagger here. That is not kept for later.
    Squad s(2, 1, 5);
    s.puppetsHit = 0;
    s.pcs[0]->gun = {.1, 40, 10};
    s.run(12);
    CHECK(s.pcs[0]->staggered.size() >= 2 && s.pcs[1]->staggered.empty());
    s.pcs[0]->gun = {};
    s.run(15);
    const auto before = s.pcs[0]->staggered.size();
    s.pcs[1]->hit(s.pcs[1]->me, 5, 5);
    s.run(10);
    CHECK(s.pcs[1]->staggered.empty() && s.pcs[0]->staggered.size() == before && s.pcs[1]->all() == 0);
}
// With the game's own reaction: nobody has to hit here, and it staggers in the moment the news comes, once for each.
void reacts() {
    for (unsigned seed = 1; seed <= 6; ++seed) {
        Squad s(3, 1, seed, lineOf(seed));
        s.puppetsHit = 0;
        for (auto& p : s.pcs) p->reacts = true;
        s.pcs[0]->gun = {.1, 40, 10};
        s.run(20);
        s.pcs[0]->gun = {};
        s.run(5);
        const auto n = s.same(.6);
        CHECK(n >= 3 && !s.pcs[0]->given && s.pcs[1]->given == n && s.pcs[2]->given == n);
        for (const auto& p : s.pcs) CHECK(p->all() == 0);
        // All shoot: whoever is there first, the others follow, never two in a row.
        for (auto& p : s.pcs) p->gun = {.1, 24, 8};
        s.puppetsHit = .9;
        s.run(30);
        CHECK(s.same(.6) >= n + 3);
        for (const auto& p : s.pcs) for (size_t i = 1; i < p->staggered.size(); ++i) CHECK(p->staggered[i] - p->staggered[i - 1] > 2.5);
    }
    // It does not stagger here at all, whatever is asked: asked once each time, and no gauge that stays full.
    Squad s(2, 1, 5);
    s.puppetsHit = 0;
    s.pcs[1]->reacts = true;
    s.pcs[1]->stiff = true;
    s.pcs[0]->gun = {.1, 40, 10};
    s.run(12);
    s.pcs[0]->gun = {};
    s.run(15);
    CHECK(s.pcs[1]->staggered.empty() && s.pcs[1]->given == s.pcs[0]->staggered.size() && s.pcs[1]->all() == 0);
}
// One heavy shot of a friend fills the friend's gauge, not the own one by all it is worth, also not in the moment it arrives.
void heavy() {
    Squad s(2, 1, 21);
    for (auto& p : s.pcs) p->reacts = true;
    auto& a = *s.pcs[0]; auto& b = *s.pcs[1];
    const auto friendShoots = [&](int quick, int lasting) { b.hit(b.me, quick, lasting); a.hit(a.puppets + 0x10000, quick, lasting); };
    s.run(3.2);                                                // the first word of a friend is of a hit just now from then on
    a.hit(a.me, 160, 40); s.run(.05);
    friendShoots(200, 40);                                     // 200 + 240 is over the limit of 374, a quarter of it is not
    s.run(.5);
    CHECK(a.staggered.empty() && b.staggered.empty() && a.all() > 230 && a.all() < 270);
    // Full by what the friend has told: the friend's next hit here is enough, and it is one stagger for both.
    a.hit(a.me, 90, 10); s.run(.2);
    CHECK(a.all() > 320 && a.all() < 374);
    b.hit(b.me, 40, 16);                                       // it has 370 now, and the other one is full
    b.hit(b.me, 1, 1);
    a.hit(a.puppets + 0x10000, 1, 1);
    s.run(.3);
    CHECK(a.all() >= 374 && b.all() < 374 && a.staggered.empty() && b.staggered.empty());
    a.hit(a.puppets + 0x10000, 200, 40);
    s.run(3);
    CHECK(s.same(.6) == 1 && a.all() == 0 && b.all() == 0);
}
// Everybody loads the mission again, and one is much faster: what it does until the slow one is there is no hit of then.
void oneIsSlow() {
    for (unsigned seed = 1; seed <= 6; ++seed) for (const bool together : {true, false}) {
        Squad s(2, 1, seed, lineOf(seed));
        for (auto& p : s.pcs) { p->reacts = true; p->gun = {.1, 40, 10}; }
        s.run(12);
        CHECK(s.same(.6) >= 2);
        const auto ready = [&](size_t i) {
            auto& p = *s.pcs[i];
            p.load += 10; p.staggered.clear(); p.asked = false;
            p.g.poke<uint8_t>(p.part + cf::off::Strain_Down, 0);
            for (size_t k = 0; k < 2; ++k) { p.clear(p.sum(k)); p.g.poke<int32_t>(p.sum(k) + cf::off::Sum_Quick, 0); p.g.poke<float>(p.sum(k) + cf::off::Sum_Lasting, 0); p.g.poke<float>(p.sum(k) + cf::off::Sum_Rest, 0); p.total(p.sum(k)); }
            p.next = p.t; for (auto& n : p.nextPuppet) n = p.t;
            s.loading[i] = false;
        };
        // together: both load. Else only the second one does, and the first one has been here all the time.
        for (size_t i = together ? 0 : 1; i < 2; ++i) { s.loading[i] = true; s.pcs[i]->gun = {}; }
        s.run(3);
        if (together) ready(0);
        s.pcs[0]->gun = {.1, 40, 10};
        s.run(8);
        CHECK(s.pcs[0]->staggered.size() >= 2);
        s.pcs[0]->gun = {};
        s.run(2);
        ready(1);
        s.run(30);                                             // longer than the twenty seconds after which the old load counts, too
        CHECK(s.pcs[1]->staggered.empty() && s.pcs[1]->all() == 0);
        s.pcs[0]->staggered.clear();
        s.pcs[0]->gun = {.1, 40, 10};                          // and from then on as ever
        s.run(8);
        s.pcs[0]->gun = {};
        s.run(3);
        CHECK(s.same(.6) >= 1);
    }
}
// Ten seconds without a line while the other one shoots. It is quiet when the line is back: nothing of that begins here.
void backToQuiet() {
    for (unsigned seed = 1; seed <= 12; ++seed) {
        Squad s(2, 1, seed, lineOf(seed));
        for (auto& p : s.pcs) p->reacts = true;
        s.puppetsHit = 0;
        s.pcs[0]->gun = {.1, 40, 10};
        s.run(5);
        const Line was = s.line;
        s.line.loss = 1;
        s.run(10);
        s.pcs[0]->gun = {};
        s.run(3);
        const auto before = s.pcs[1]->staggered.size();
        CHECK(s.pcs[0]->staggered.size() >= before + 2);
        s.line = was;
        s.run(10);
        CHECK(s.pcs[1]->staggered.size() == before && s.pcs[1]->all() == 0);
    }
}
void quietAfterwards() {
    Squad s(3, 1, 8, {.2, .1, 20, 120});
    for (auto& p : s.pcs) p->gun = {.1, 40, 12};
    s.run(15);
    const auto n = s.same(.6);
    CHECK(n >= 2);
    for (auto& p : s.pcs) p->gun = {};
    s.run(20);
    CHECK(s.same(.6) <= n + 1);
    const auto end = s.pcs[0]->staggered.size();
    s.run(30);
    CHECK(s.same(.6) == end);                                  // no stagger that calls the next one
}
void comesAndGoes() {
    // One is away for ten seconds: what the others did meanwhile does not come down at once.
    Squad s(3, 1, 11);
    for (auto& p : s.pcs) p->gun = {.1, 24, 8};
    s.run(5);
    s.away[2] = true;
    s.run(10);
    const auto fresh = [](Pc& p) {                             // it does not stagger, and its gauge is empty
        p.g.poke<uint8_t>(p.part + cf::off::Strain_Down, 0);
        for (size_t k = 0; k < 2; ++k) {
            p.clear(p.sum(k));
            p.g.poke<int32_t>(p.sum(k) + cf::off::Sum_Quick, 0); p.g.poke<float>(p.sum(k) + cf::off::Sum_Lasting, 0); p.g.poke<float>(p.sum(k) + cf::off::Sum_Rest, 0);
            p.total(p.sum(k));
        }
        p.staggered.clear();
    };
    fresh(*s.pcs[2]);                                          // its stagger was over long ago
    s.pcs[2]->next = s.pcs[2]->t;
    for (auto& n : s.pcs[2]->nextPuppet) n = s.pcs[2]->t;
    s.away[2] = false;
    const auto was = s.pcs[2]->t;
    s.run(1.);
    for (const auto x : s.pcs[2]->staggered) CHECK(x > was + .2);
    // And a mission that is loaded again, with new enemies, begins with nothing: nothing of the try before comes in.
    for (auto& p : s.pcs) { p->load += 10; p->gun = {}; fresh(*p); }
    for (int i = 0; i < 120; ++i) { s.run(.05); for (const auto& p : s.pcs) CHECK(p->all() == 0 && p->staggered.empty()); }
}
void broken() {
    cf::SharedStrain a, b;
    a.begin(1, 5, 100); b.begin(1, 6, 100);
    const cf::Key k{0xFFFFFFFF10600000ull, 30200000, 0};
    (void)a.step(k, {}, false, 100); (void)b.step(k, {}, false, 100);
    (void)a.step(k, {cf::SharedStrain::Added{50, 20}}, false, 200);
    const auto all = a.packets(300);
    CHECK(all.size() == 2);
    for (auto p : all) {
        CHECK(p[0] == 0x58 && p[1] == 2 && p[2] == 255 && p.size() < 1100);
        for (size_t n = 0; n < p.size(); ++n) CHECK(!b.hear(9, std::span(p).first(n), 300));
        auto q = p; q[1] = 1; CHECK(!b.hear(9, q, 300));
        q = p; q[3] = 9; CHECK(!b.hear(9, q, 300));
        q = p; q.push_back(0); CHECK(!b.hear(9, q, 300));
        CHECK(!b.hear(0, p, 300));
    }
    // The first word of a friend is only where its sums are.
    for (const auto& p : all) CHECK(b.hear(9, p, 300));
    auto m = b.step(k, {}, false, 310);
    CHECK(!m.quick && !m.lasting && !m.fill);
    // Nor is what comes shortly after that: it may be the rest of the same.
    (void)a.step(k, {cf::SharedStrain::Added{8, 8}}, false, 400);
    for (const auto& p : a.packets(500)) CHECK(b.hear(9, p, 500));
    m = b.step(k, {}, false, 510);
    CHECK(!m.quick && !m.lasting && !m.fill);
    (void)a.step(k, {cf::SharedStrain::Added{30, 10}}, false, 1000);
    for (const auto& p : a.packets(1100)) CHECK(b.hear(9, p, 1100));
    m = b.step(k, {}, false, 1110);
    CHECK(m.quick == 7 && m.lasting == 2 && !m.fill);          // a quarter; the halves wait
    (void)a.step(k, {cf::SharedStrain::Added{2, 2}}, false, 1200);
    const auto next = a.packets(1300);
    for (int i = 0; i < 3; ++i) for (const auto& p : next) CHECK(b.hear(9, p, 1300));  // three times
    m = b.step(k, {}, false, 1310);
    CHECK(m.quick == 1 && m.lasting == 1);
    m = b.step(k, {cf::SharedStrain::Added{}, {40, 9}, {500, 500}}, false, 1320);
    CHECK(m.quick == -40 && m.lasting == -9);                  // a puppet's hit is given back, an ally's stays
}
void hitsHarder() {
    // Only on the own AC, only by such a boss and what belongs to it, only the AP, only for the time of the call.
    Game g;
    const auto boss = g.spawn(42000000, 42000000, 4200, 90000, {0, 0, 60}), arm = g.spawn(42100000, 42100000, 4210, 900, {0, 0, 60});
    const auto other = g.spawn(30200000, 30200000, 3020, 900, {0, 0, 60}), heli = g.spawn(51001000, 51001002, 5100, 900, {0, 0, 60});
    const uintptr_t me = 0x7FF500000000, part = 0x7FF520000000, theirs = 0x7FF520001000, hit = 0x7FF530000000;
    g.block(me, 0x5000); g.block(part, 0x300); g.block(theirs, 0x300); g.block(hit, 0x300);
    g.poke<uint64_t>(me, g.base() + mem::rva::PlayerInsVtable);
    g.poke<uint64_t>(Game::wcm + mem::off::WCM_LocalPlayer, me);
    g.poke<uint64_t>(part + 8, me); g.poke<uint64_t>(theirs + 8, other);
    CHECK(mem::localPlayer(g) == me);
    cf::HitStrength s;
    const auto factor = [&](uintptr_t on, uintptr_t by, float own = 1.f) {
        float in = 0;
        g.poke<float>(hit + cf::off::Hit_ApFactor, own);
        CHECK(cf::strengthenHit(g, s, on, by, hit, [&] { in = g.peek<float>(hit + cf::off::Hit_ApFactor); return 7; }) == 7);
        CHECK(g.peek<float>(hit + cf::off::Hit_ApFactor) == own);
        return in;
    };
    CHECK(!s.wanted() && factor(part, boss) == 1.f);
    for (unsigned crew = 1; crew <= 4; ++crew) {
        const auto k = *cf::kindOf(g, boss);
        const auto a = cf::aloneScale(k, crew);
        const std::array<cf::AloneScale, 4> user{{{1.f, 1.f}, {2.5f, 1.2f}, {4.f, 1.4f}, {6.f, 1.6f}}};
        CHECK(a.ap == user[crew - 1].ap && a.attack == user[crew - 1].attack);
        s.set(a.attack, {42000000});
        CHECK(s.wanted() == (crew > 1));
        CHECK(factor(part, boss) == a.attack && factor(part, arm) == a.attack && factor(part, boss, .5f) == .5f * a.attack);
        CHECK(factor(part, other) == 1.f && factor(part, 0) == 1.f && factor(part, me) == 1.f && factor(theirs, boss) == 1.f);
        CHECK(cf::aloneScale(*cf::kindOf(g, heli), crew).ap == 1.f && cf::aloneScale(*cf::kindOf(g, heli), crew).attack == 1.f);
        CHECK(cf::aloneScale(cf::Kind{6250, 62500000, 62500000, -1}, crew).ap == 1.f);
    }
    s.set(1.6f, {73900000});
    CHECK(factor(part, boss) == 1.f);
    s.set(1.6f, {});
    CHECK(!s.wanted());
    // "Only stronger": every enemy, but no friend, no missile, not the helicopter and not the Ice Worm.
    const auto missile = g.spawn(72221000, 99801000, 7222, 90, {0, 0, 60}), worm = g.spawn(62500000, 62501000, 6250, 9000, {0, 0, 60});
    s.set(1.6f, {}, true);
    CHECK(s.wanted() && factor(part, boss) == 1.6f && factor(part, arm) == 1.6f && factor(part, other) == 1.6f);
    CHECK(factor(part, heli) == 1.f && factor(part, missile) == 1.f && factor(part, worm) == 1.f && factor(part, 0) == 1.f && factor(part, me) == 1.f && factor(theirs, boss) == 1.f);
    // A point that a boss shoots from has no body, so it is known only by the boss that is here.
    const uintptr_t point = 0x7FF550000000;
    g.block(point, 0x5000);
    g.poke<uint64_t>(point, g.base() + cf::rva::EnemyVtable);
    for (const auto& [at, what] : std::initializer_list<std::pair<uint32_t, int32_t>>{{cf::off::Chr_NpcId, 99800000}, {cf::off::Enemy_Think, 99800000}, {cf::off::Chr_Model, 9980}}) g.poke<int32_t>(point + at, what);
    CHECK(factor(part, point) == 1.f);
    s.set(1.6f, {73900000}, true);
    CHECK(factor(part, point) == 1.6f && factor(part, other) == 1.6f && factor(part, missile) == 1.f && factor(part, heli) == 1.f);
    g.poke(other + cf::off::Chr_Team, cf::Team::Support1);
    CHECK(factor(part, other) == 1.f);
    s.set(1.f, {}, true);
    CHECK(!s.wanted());
}
// The pilots fall one by one, then two at once, and all come back: joined as addon.cpp does it, with a boss there is only
// one of, and with "only stronger". What counts is the hit that arrives, always from the table: 1.6, 1.4, 1.2, 1.
void whoCanFight() {
    constexpr std::array<float, 5> table{1, 1, 1.2f, 1.4f, 1.6f};
    for (const bool every : {false, true}) {
        Game g;
        const uintptr_t me = 0x7FF500000000, part = 0x7FF520000000, hit = 0x7FF530000000;
        g.block(me, 0x5000); g.block(me + 0x10000, 0x400); g.block(me + 0x30000, 0x100); g.block(part, 0x300); g.block(hit, 0x300);
        g.poke<uint64_t>(me, g.base() + mem::rva::PlayerInsVtable); g.poke<uint64_t>(me + mem::off::Chr_Modules, me + 0x10000);
        g.poke<uint64_t>(me + 0x10000 + mem::off::Mod_Physics, me + 0x30000); g.poke<float>(me + 0x30000 + mem::off::Phys_Orientation + 12, 1.f);
        g.poke<uint64_t>(Game::wcm + mem::off::WCM_LocalPlayer, me); g.poke<uint64_t>(part + 8, me);
        const auto boss = g.spawn(42000000, 42000000, 4200, 42020, {0, 0, 60}), other = g.spawn(30200000, 30200000, 3020, 900, {0, 0, 6000});
        g.update(); g.update(); g.update();
        cf::Trial t;
        t.squad(4, every);
        t.everyBoss(true);
        cf::HitStrength s;
        uint64_t now = 1000;
        const auto run = [&](unsigned can, int frames) {
            for (int i = 0; i < frames; ++i, now += 16) {
                t.standing(can);
                (void)t.step(g, now, true, 1);
                if (auto a = t.attack(); a.everybody || !a.bosses.empty() || s.wanted()) s.set(a.factor, std::move(a.bosses), a.everybody);
                g.update();
            }
        };
        const auto takes = [&](uintptr_t by) {
            float in = 0;
            g.poke<float>(hit + cf::off::Hit_ApFactor, 1.f);
            (void)cf::strengthenHit(g, s, part, by, hit, [&] { in = g.peek<float>(hit + cf::off::Hit_ApFactor); return 0; });
            CHECK(g.peek<float>(hit + cf::off::Hit_ApFactor) == 1.f);
            return in;
        };
        run(4, 400);
        const auto ap = cf::read(g, boss)->apMax, limit = cf::StaggerRows::limit(g, boss);
        const auto count = g.count;
        CHECK(ap == int32_t(42020 * 6));
        const auto is = [&](unsigned can) { run(can, 2); CHECK(takes(boss) == table[can] && takes(other) == (every ? table[can] : 1.f)); };
        for (int again = 0; again < 50; ++again) {
            for (const unsigned can : {4u, 3u, 2u, 1u, 4u}) is(can);   // one by one, then everybody is up again
            is(2); run(0, 200); is(2); is(4);                          // two at once; a while without news changes nothing
        }
        // Only that: the AP, the number of enemies and the gauge are those of the sortie.
        CHECK(cf::read(g, boss)->apMax == ap && cf::StaggerRows::limit(g, boss) == limit && g.count == count);
    }
}
}  // namespace
int main() {
    hitsHarder();
    whoCanFight();
    broken();
    aQuarter();
    anyShare();
    nobodyHitsHere();
    reacts();
    heavy();
    oneIsSlow();
    backToQuiet();
    quietAfterwards();
    comesAndGoes();
    oneShoots();
    allShoot();
    sameGuns();
    oneFalls();
    sameByChoice();
    guardAfterwards();
    guardChanges();
    noGuard();
    // And with the numbers that the user has chosen.
    coopnumbers::table = {};
    sameForTheWorm();
    sameByChoice();
    guardAfterwards();
    std::puts("coop_strain: ok");
}
