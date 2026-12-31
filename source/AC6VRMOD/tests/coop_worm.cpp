// The Ice Worm on two to four PCs: the parts of its scripts that carry the fight (event m01_06_80 2801 to 2965, talk machines
// 7310 and 7340) and the lengths of its animations, played on every PC by itself, each with a fake game, over a bad
// line. Everybody has to come to the same end: whoever shoots, whoever lies on the ground, whoever is late.
#include "coop_foes_game.hpp"
#include "coop_foes_link.hpp"
#include "coop_script_hook.hpp"
#include "coop_script_radio.hpp"
#include <functional>
#include <memory>
#include <random>
#include <set>

namespace {
using cf::FoeLink;
namespace cs = coopscript;
constexpr int32_t kMission = 3230, kAp = 200000, kWorm = 2106800800;
constexpr uint64_t kFriend = 0xFFFFFFFF13B0007Full;
constexpr float kShield = 7000;
constexpr double kOwnWay = coopnews::MissionNews::kOwnWay / 1000. + .2;  // s until the flag of a friend's win is set
constexpr double kWaits = 45;                                   // s from the break until it falls, at most: it has to dive, and WormRadio::kStuck
constexpr double kLeaves = 12;                                  // s from the end of the mission to the garage
constexpr uint32_t flag(int event) { return 2106800000u + uint32_t(event); }
constexpr uintptr_t kFlags = 0x7FF700000000, kStates = 0x7FF700100000;
constexpr size_t kMostStates = 32;

// One PC. Time in seconds of its own game, which stands still when it stutters.
struct Pc {
    Game g;
    FoeLink link;
    cs::ScriptHelp help;
    std::mt19937 rng;
    uintptr_t me{}, worm{}, ask{}, event{};
    uint32_t load{};
    double t = 0, rate = 1, stall = 0;
    // the pilot
    float drill = 0, gun = 0, allies = 0;                      // shield per shot; AP per second; AP per second of the mission's allies
    bool down = false;                                         // lies on the ground
    bool helped = true;
    // the worm
    enum class Act { roam, dive, knocked, lying, up, next, last, final, falls, over } act = Act::roam;
    // The mission is won with AP 0 at once, or (whole) as in the game: with the end of its last motion, 4200, which begins with AP 0
    // and the mark, and only while the game does not take it for falling already. With AP above 0 it does so no more (0x14080F8C0).
    bool whole = false, dying = false;
    int cuts = 0;                                              // it was taken out of that motion
    [[nodiscard]] bool marked(uint32_t at, uint8_t bit) const { return g.peek<uint8_t>(worm + at) & bit; }
    double since = 0, until = 0, shot = 0;
    std::map<int, double> states;                              // a state and how long it is there
    std::set<int> sent;                                        // those of this animation that have come
    bool hits = false;
    // the scripts: which events are over, and the two machines
    std::set<int> done;
    std::map<int, double> at;                                  // when
    int shieldStep = 0, stage = 0;
    bool lastRound = false;
    double wait = 0;
    bool invincible = true;
    int breaks = 0;
    // the radio: 7101 listens, a talk is begun, has set 2900, is over; between two of them the machine speaks of other things
    enum class Radio { listens, talks, said, between } radio = Radio::listens;
    double broke = 0, talkAt = 0, quietAt = 0, waitsFor = 0;   // until when 2803 or 2806 is over; the talk; how long the worm has waited for it
    bool brokeLast = false, talkLast = false, cutShort = false;
    int fillers = 0;
    size_t stagesThen = 0;
    cs::WormRadio radioHelp;
    bool radioHelped = true;
    bool byFlag = false;                                       // a friend has won (MissionFinish)
    enum class End { open, won, failed } end = End::open;
    double endAt = 0;
    [[nodiscard]] bool left(uint64_t now) const { return end != End::open && double(now) / 1000 > endAt + kLeaves; }  // back in the garage

    explicit Pc(unsigned seed, uint32_t loaded) : rng(seed), load(loaded) {
        worm = g.spawn(62500000, 62500000, 6250, kAp, {0, 0, 400});
        const auto s = worm + 0x80000;
        g.block(s, 0x100); g.poke<uint64_t>(worm + 0x10000 + cf::off::Mod_Shield, s); g.poke<uint64_t>(s, g.base() + cf::rva::ShieldVtable);
        g.poke<uint64_t>(s + cf::off::Shield_Uses, s + cf::off::Shield_Row);
        g.poke<float>(s + cf::off::Shield_Most, kShield); g.poke<float>(s + cf::off::Shield_Now, kShield);
        me = 0x7FF500000000;
        g.block(me, 0x5000); g.block(me + 0x10000, 0x400); g.block(me + 0x30000, 0x100);
        g.poke<uint64_t>(me, g.base() + mem::rva::PlayerInsVtable); g.poke<uint64_t>(me + cf::off::Chr_Handle, 0xFFFFFFFF13800000ull);
        g.poke<uint64_t>(me + mem::off::Chr_Modules, me + 0x10000); g.poke<uint64_t>(me + 0x10000 + mem::off::Mod_Physics, me + 0x30000);
        g.poke<float>(me + 0x30000 + mem::off::Phys_Orientation + 12, 1.f);
        g.poke<uint64_t>(Game::wcm + mem::off::WCM_LocalPlayer, me);
        g.poke<uint64_t>(worm + cf::off::Chr_LastAttacker, mem::kNoHandle);
        // The flags 2106802000 to 2106802999, and the list of the states on the worm.
        const auto flags = g.base() + progress::rva::EventFlagMan;
        g.block(flags, 8); g.poke<uint64_t>(flags, kFlags); g.block(kFlags, 0x400);
        g.poke<uint32_t>(kFlags + 0x1C, 1000); g.poke<uint32_t>(kFlags + 0x20, 125); g.poke<uint32_t>(kFlags + 0x24, 1);
        g.poke<uint64_t>(kFlags + 0x28, kFlags + 0x300); g.poke<uint64_t>(kFlags + 0x38, kFlags + 0x100);
        g.poke<uint8_t>(kFlags + 0x119, 1); g.poke<uint64_t>(kFlags + 0x108, kFlags + 0x200);
        g.poke<uint64_t>(kFlags + 0x200, kFlags + 0x100); g.poke<uint64_t>(kFlags + 0x210, kFlags + 0x100); g.poke<uint32_t>(kFlags + 0x220, flag(0) / 1000 + 2); g.poke<uint32_t>(kFlags + 0x228, 1);
        g.block(kStates, 0x100 + kMostStates * 0x50); g.poke<uint64_t>(worm + cf::off::Chr_Effects, kStates);
        ask = 0x7FF600000000; event = 0x7FF600001000;
        g.block(ask, 0x48); g.block(event, 0x200);
        g.poke<int32_t>(ask + cs::off::Hit_Of, kWorm); g.poke<int32_t>(ask + cs::off::Hit_By, cs::kOwnAc);
        for (int i = 0; i < 3; ++i) g.update();
        begin();
    }
    void begin() {                                             // the mission's body starts, or starts again
        act = Act::roam; since = t; until = t + between(8, 14);
        states.clear(); sent.clear(); done.clear(); at.clear();
        shieldStep = stage = breaks = fillers = 0; lastRound = false; invincible = true; end = End::open; wait = endAt = until2 = 0;
        radio = Radio::listens; broke = talkAt = quietAt = waitsFor = 0; brokeLast = talkLast = cutShort = byFlag = false;
        said(false);
        ap(kAp); shield(kShield, 2); floor(0.8f);
        states[62500300] = t + .3;
    }
    double between(double a, double b) { return std::uniform_real_distribution<>(a, b)(rng); }
    int32_t ap() const { return g.peek<int32_t>(worm + 0x20000 + cf::off::Data_Ap); }
    void ap(int32_t v) { g.poke<int32_t>(worm + 0x20000 + cf::off::Data_Ap, v); }
    float shield() const { return g.peek<float>(worm + 0x80000 + cf::off::Shield_Now); }
    void shield(float v, uint8_t state) { g.poke<float>(worm + 0x80000 + cf::off::Shield_Now, v); shieldIs(state); }
    void shieldIs(uint8_t state) { g.poke<uint8_t>(worm + 0x80000 + cf::off::Shield_State, state); }
    void bits(uint8_t which, bool on) { const auto a = worm + 0x20000 + cf::off::Data_Floors; g.poke<uint8_t>(a, uint8_t((g.peek<uint8_t>(a) & ~which) | (on ? which : 0))); }
    void floor(float part) { g.poke<float>(worm + 0x20000 + cf::off::Data_FloorPart, part); bits(8, part > 0); bits(1, invincible); }
    void hurts(bool on) { invincible = !on; bits(1, invincible); }
    bool said() const { return cs::Over{g}(cs::WormRadio::kSaid); }
    void said(bool on) { CHECK(coopnews::putFlag(g, cs::WormRadio::kSaid, on)); }
    int32_t least() const { const auto d = worm + 0x20000; return g.peek<uint8_t>(d + cf::off::Data_Floors) & 8 ? int32_t(float(kAp) * g.peek<float>(d + cf::off::Data_FloorPart)) : 0; }
    cf::HitWatch watch;                                        // who has done it
    // The game's rule 0x14082C6A0: a hit leaves the floor, and lifts what is below it.
    void hurt(int32_t v, uint64_t who) {
        if (whole && ap() <= 0) { g.hit(&watch, worm, who, [&] { if (marked(0x20000 + cf::off::Data_Floors, 1)) ap(1); }); return; }  // the same rule: never destroyed is AP 1
        if (invincible || ap() <= 0) return; g.hit(&watch, worm, who, [&] { ap(std::max(ap() - v, least())); }); }
    bool is(int state) const { const auto s = states.find(state); return s != states.end() && s->second > t; }
    void put(int state, double seconds) { states[state] = t + seconds; }
    void once(double when, int state, double seconds) { if (t - since >= when && sent.insert(state).second) put(state, seconds); }
    void go(Act a) { act = a; since = t; sent.clear(); }
    void over(int e) { if (done.insert(e).second) at[e] = t; }

    // The worm's animations in their order. The times are ours, of about that length: the order and the deadlines count.
    void animate() {
        if (whole) {
            if (ap() > 0) { dying = false; if (act == Act::falls) { ++cuts; roam(); } }
            else if (!dying && marked(cf::off::Chr_Falls, 1)) { dying = true; go(Act::falls); }
        }
        const double x = t - since;
        const auto was = act;
        switch (act) {
        case Act::roam: if (t >= until) { go(Act::dive); put(62508100, until = between(.6, 4.6)); until += t; } break;
        case Act::dive: if (t >= until) { go(Act::roam); until = t + between(9, 20); } break;
        case Act::knocked:                                     // 6542 to 6545, and 6550 to 6553 at the end
            once(4.6, 62502003, 1e9); once(4.6, 62502001, 13);   // the first one until 62502013 comes (real game, 12-24)
            if (x >= 10) go(stage >= 4 ? Act::final : Act::lying);
            break;
        case Act::lying:                                       // 6546
            put(62502002, .1);
            if (!is(62502001)) go(Act::up); else if (is(62502010)) go(Act::next); else if (is(62502012)) go(Act::last);
            break;
        case Act::up:                                          // 6547
            if (x < 6.5) put(62502002, .1);
            if (x < .3) put(62502013, .1);
                                                               // no way from here to 6548 and 6549 (w9921.bhv)
            once(6, 62502011, .2); once(6.25, 62500300, .2); raise(6);
            if (x >= 10) roam();
            break;
        case Act::next: case Act::last: {                      // 6548, 6549
            const bool end2 = act == Act::last;
            if (x < (end2 ? 18 : 12)) put(62502002, .1);
            if (x < 3.5) put(62502013, .1);
            once(3, 3230810, .3); once(end2 ? 13 : 10, 62502011, .2); once(end2 ? 13.25 : 10.25, 62500300, .2); raise(end2 ? 13 : 10);
            if (x >= (end2 ? 28.5 : 14.5)) roam();
            break;
        }
        case Act::final:                                       // 6555, then 6556
            if (x < 20) { put(62502002, .1); if (x < 19.7) put(62502013, .1); }
            once(29.5, 3230080, .2);
            if (x >= 37) roam();
            break;
        case Act::falls: if (x >= 17.37) { over(2010); act = Act::over; } break;
        case Act::over: break;
        }
        if (act != was) animate();                             // the next one begins in the same update: its states have no gap
    }
    void roam() { go(Act::roam); until = t + between(9, 20); }
    // The value first, then the shield; soon after that it dives (real game, 12-24).
    void raise(double when) {
        if (t - since >= when && sent.insert(-1).second) { shield(kShield, 0); divesAt = between(.7, 1.4); }
        if (t - since >= when + .3 && sent.insert(-2).second) shieldIs(2);
        once(when + divesAt, 62508100, between(2, 5));
    }
    double divesAt = 0;
    void states_() {                                           // as the game keeps them
        if (is(62502013)) states.erase(62502003);
        size_t n = 0;
        for (const auto& [id, end_] : states) if (end_ > t && n < kMostStates) { g.poke<int32_t>(kStates + 0x100 + n * 0x50, id); g.poke<float>(kStates + 0x100 + n * 0x50 + cf::off::Effect_Left, float(end_ - t)); ++n; }
        g.poke<uint64_t>(kStates + cf::off::Effects_First, n ? kStates + 0x100 : 0);
        for (size_t i = 0; i < n; ++i) g.poke<uint64_t>(kStates + 0x100 + i * 0x50 + cf::off::Effect_Next, i + 1 < n ? kStates + 0x100 + (i + 1) * 0x50 : 0);
    }
    // Talk m01_06_80_00: 7101 sees that the shield is broken only while it listens. Once 2900 is set the talk goes on until it is over, or a stage is.
    void speaks() {
        const bool now_ = t < broke;
        switch (radio) {
        case Radio::listens:
            if (now_ && (brokeLast || !done.contains(2841))) { radio = Radio::talks; talkAt = t + between(16, 23); talkLast = brokeLast; stagesThen = done.count(2840) + done.count(2841); cutShort = false; }
            break;
        case Radio::talks:
            if (t >= talkAt) { said(true); radio = Radio::said; quietAt = t + between(24, 27); }
            break;
        case Radio::said:
            if (!cutShort && done.count(2840) + done.count(2841) > stagesThen) { cutShort = true; quietAt = std::min(quietAt, t + between(1, 5)); }
            if (t < quietAt || talkLast) break;
            said(false);
            radio = cutShort ? Radio::listens : Radio::between;
            quietAt = ++fillers <= 3 ? t + between(4, 10) : 1e18;  // it has three things to say, then it waits here for 2803
            break;
        case Radio::between: if ((now_ && !brokeLast) || t >= quietAt) radio = Radio::listens; break;
        }
    }

    // A question of a script through the same glue as in the game.
    bool asked(int e, bool own, uint64_t now) {
        g.poke<uint8_t>(ask + cs::off::Ask_Answer, uint8_t(own)); g.poke<int32_t>(event + cs::off::Event_Id, e); g.poke<uint32_t>(event + cs::off::Event_Flag, flag(e));
        if (helped) {
            if (e == 2965) { g.poke<int32_t>(ask + cs::off::State_Id, 3230080); cs::answerState(g, ask, event, help, now); g.poke<int32_t>(ask + cs::off::State_Id, cs::kOwnAc); }
            else cs::answerHit(g, ask, event, help, now);
        }
        return g.peek<uint8_t>(ask + cs::off::Ask_Answer) & 1;
    }
    void scripts(uint64_t now) {
        // 7310, the shield: 2803 -> 2801 -> 2810 -> again; when 2841 is over, after the next 2810: 2806 -> 2805, once
        switch (shieldStep) {
        case 0: if (is(62500300)) shieldStep = 1; break;
        case 1: if (shield() <= 0) { shieldStep = 2; ++breaks; shieldIs(1); put(62502000, 1e9); broke = t + between(.17, .28); brokeLast = lastRound; waitsFor = t; } break;
        case 2: if (is(62508100)) shieldStep = 3; break;
        case 3: if (said()) { shieldStep = 4; put(62502004, .4); longest = std::max(longest, t - waitsFor); go(Act::knocked); since += between(.4, 2.2); } break;  // it ends what it does first
        case 4: if (!lastRound && is(62502011)) { shieldStep = 0; lastRound = done.contains(2841); } break;  // one more after 2841
        }
        speaks();
        // 2811: it can be hurt from 62502003 until it gets up
        if (is(62502003) && !is(62502013)) { hurts(true); states.erase(62502000); wait = t + 10. / 60; }
        else if (!invincible && t > wait && !is(62502013) && act != Act::knocked && act != Act::lying) hurts(false);
        states_();
        // 7340, the stages
        const bool lies = is(62502002);
        if (!done.contains(2840) && asked(2840, hits, now) && lies && ap() <= .85 * kAp) { over(2840); put(62502010, .06); }
        if (!done.contains(2841) && asked(2841, hits, now) && lies && ap() <= .55 * kAp) { over(2841); put(62502012, .06); }
        switch (stage) {
        case 0: if (done.contains(2840)) { stage = 1; floor(.65f); } break;
        case 1: if (is(3230810)) { stage = 2; until2 = t + 20; } break;
        case 2: if (until2 && t >= until2) { floor(.5f); until2 = 0; } if (done.contains(2841)) { stage = 3; floor(.35f); } break;
        case 3: if (is(3230810)) { stage = 4; until2 = t + 20; } break;
        case 4: if (until2 && t >= until2) { floor(0); until2 = 0; } break;
        }
        if (ap() <= 0) over(2842);
        if (asked(2965, is(3230080), now)) over(2965);
        if (end == End::open && (done.contains(whole ? 2010 : 2842) || done.contains(2965))) { end = done.contains(whole ? 2010 : 2842) ? End::won : End::failed; endAt = double(now) / 1000; }
        hits = false;
        states_();
    }
    // Is it still waiting for a talk, and since when?
    double waits() const { return shieldStep == 2 || shieldStep == 3 ? t - waitsFor : 0; }
    double longest = 0;
    double until2 = 0;
    void play(double dt) {
        if (end != End::open) return;
        if (!down && drill > 0 && shield() > 0 && t >= shot && act == Act::roam) { shot = t + 3; g.hit(&watch, worm, 0xFFFFFFFF13800000ull, [&] { g.poke<float>(worm + 0x80000 + cf::off::Shield_Now, std::max(0.f, shield() - drill)); }); }
        if (!down && gun > 0 && !invincible && rng() % 4 == 0) { hurt(int32_t(gun * dt * 4), 0xFFFFFFFF13800000ull); hits = true; }
        else if (allies > 0 && !invincible && rng() % 20 == 0) hurt(int32_t(allies * dt * 20), 0xFFFFFFFF13900000ull);
        else if (!invincible && rng() % 30 == 0) hurt(500, kFriend);   // a friend's AC here
        if (whole && ap() <= 0 && !down && gun > 0 && rng() % 4 == 0) hurt(500, 0xFFFFFFFF13800000ull);   // who shoots goes on with it
    }
};
struct Mail { uint64_t due; int from, to; std::vector<uint8_t> bytes; };
struct Squad {
    std::vector<std::unique_ptr<Pc>> pc;
    std::vector<Mail> mail;
    std::set<int> gone;
    std::mt19937 rng;
    double loss;
    bool news = true;                                          // a win is told to the others (MissionFinish). Without: each has to get there by itself
    uint64_t now = 100000;
    Squad(int n, double bad, unsigned seed) : rng(seed), loss(bad) { for (int i = 0; i < n; ++i) pc.push_back(std::make_unique<Pc>(seed * 10 + unsigned(i), 11 + 7 * unsigned(i))); }
    double chance() { return std::uniform_real_distribution<>(0, 1)(rng); }
    void send(int from, const std::vector<uint8_t>& b) {
        CHECK(b.size() <= 1100);
        for (int to = 0; to < int(pc.size()); ++to) if (to != from && !gone.contains(to)) for (int twice = 0; twice < 2; ++twice) if (chance() >= (twice ? .95 : loss)) mail.push_back({now + 20 + rng() % 150, from, to, b});
    }
    void run(double seconds, const std::function<void()>& play = {}, const std::function<bool()>& stop = {}) {
        static constexpr uint64_t friends[]{kFriend};
        for (const auto end = now + uint64_t(seconds * 1000); now < end; now += 16) {
            if (play) play();
            for (int i = 0; i < int(pc.size()); ++i) {
                auto& p = *pc[i];
                if (gone.contains(i)) continue;
                if (p.stall > 0) { p.stall -= .016; continue; }
                if (p.rng() % 600 == 0) p.stall = p.between(.05, .5);
                const double dt = .016 * p.rate;
                p.t += dt;
                p.animate();
                p.play(dt);
                p.scripts(now);
                CHECK(!p.radioHelped || !p.helped || p.waits() < kWaits);
                std::vector<uint64_t> others;
                for (int k = 0; k < int(pc.size()); ++k) if (k != i && !gone.contains(k)) others.push_back(100 + uint64_t(k));
                const bool left = p.left(now);                 // the mission is over here, and another world is loaded
                p.help.step(left ? 0 : kMission, left ? p.load + 1000 : p.load, now, [&](uint32_t f) { return !left && p.done.contains(int(f - flag(0))); });
                p.help.keep(others);
                const auto place = p.g.place(p.worm);
                if (!left) p.link.update(p.g, {kMission, p.load, i == 0, friends, {}, p.helped && p.help.behind(now), &p.watch, {}, {}, {}, {},
                                              p.radioHelped ? std::function<bool(const cf::Foe&)>([&](const cf::Foe& f) { return p.radioHelp.holds(p.g, f.chr, p.load, now); }) : nullptr}, now);
                const auto still = p.g.place(p.worm);
                CHECK(place.x == still.x && place.y == still.y && place.z == still.z);
                CHECK(p.ap() >= p.least());
                if (!left) for (const auto& b : p.link.packets(p.load, now)) { CHECK(b[0] != cf::shared::kPlaces); send(i, b); }
                if (const auto b = p.help.packet(now)) send(i, *b);
            }
            for (size_t k = 0; k < mail.size();) if (mail[k].due <= now) {
                auto& p = *pc[size_t(mail[k].to)];
                const auto from = 100 + uint64_t(mail[k].from);
                if (!gone.contains(mail[k].from)) { (void)p.link.hear(from, mail[k].from == 0, mail[k].bytes, now); if (mail[k].bytes[0] == cs::kHelp) CHECK(p.help.hear(from, mail[k].bytes, now)); }
                mail[k] = std::move(mail.back()); mail.pop_back();
            } else ++k;
            // Won by one is won by all a while later, whoever has left since (coop_mission_news.hpp).
            if (news) for (const auto& a : pc) if (a->end == Pc::End::won && a->helped && !a->byFlag && double(now) / 1000 > a->endAt + kOwnWay)
                for (int i = 0; i < int(pc.size()); ++i) if (auto& b = *pc[size_t(i)]; b.end == Pc::End::open && !gone.contains(i) && b.stall <= 0) { b.end = Pc::End::won; b.byFlag = true; b.endAt = double(now) / 1000; }
            if (stop && stop()) return;
        }
    }
    bool all(Pc::End e) const { for (size_t i = 0; i < pc.size(); ++i) if (!gone.contains(int(i)) && pc[i]->end != e) return false; return true; }
    bool ended() const { for (size_t i = 0; i < pc.size(); ++i) if (!gone.contains(int(i)) && pc[i]->end == Pc::End::open) return false; return true; }
    double spread() const { double a = 1e18, b = 0; for (size_t i = 0; i < pc.size(); ++i) if (!gone.contains(int(i))) { a = std::min(a, pc[i]->endAt); b = std::max(b, pc[i]->endAt); } return b - a; }
    void tell(const char* what) const {
        std::printf("%s:", what);
        for (const auto& p : pc) std::printf("  [%s%s %.0f s, talk %.0f s (held %u, freed %u), broken %d, stage %d, AP %d, hits lent %u/%u]", p->end == Pc::End::won ? "won" : p->end == Pc::End::failed ? "failed" : "OPEN", p->byFlag ? " by the flag" : "", p->endAt - 100, std::max(p->longest, p->waits()), p->radioHelp.counts().held, p->radioHelp.counts().freed, p->breaks, p->stage, p->ap(),
                                             p->help.counts().helpedByHit, p->help.counts().helpedByDone);
        std::printf("  %.1f s apart\n", spread());
    }
};
constexpr double kLong = 1500;                                 // s: nobody waits longer
double worst = 0;
void ends(Squad& s, const char* what, Pc::End how = Pc::End::won) {
    s.run(kLong, {}, [&] { return s.ended(); });
    const bool good = s.all(how);
    if (!good || s.spread() > 60) { s.tell(what); std::fflush(stdout); }
    CHECK(good);
    worst = std::max(worst, s.spread());
}
void arm(Squad& s, float drill, float gun, float allies = 300) { for (auto& p : s.pc) { p->drill = drill; p->gun = gun; p->allies = allies; } }
}  // namespace

// 231: the pilots go on shooting at a worm that is falling already, on every PC. It falls to the end everywhere, without a friend's word.
void lastMotion() {
    for (int n = 2; n <= 4; ++n) {
        int cuts = 0;
        double slow = 0;
        for (unsigned seed = 1; seed <= 12; ++seed) {
            Squad s(n, .2, 1500 + seed);
            s.news = false;
            arm(s, 1800, 3000);
            for (auto& p : s.pc) p->whole = true;
            s.run(kLong, {}, [&] { return s.ended(); });
            for (const auto& p : s.pc) { cuts += p->cuts; if (p->at.contains(2010) && p->at.contains(2842)) slow = std::max(slow, p->at[2010] - p->at[2842]); }
            if (!s.all(Pc::End::won)) s.tell(("the last motion, seed " + std::to_string(seed)).c_str());
            CHECK(s.all(Pc::End::won));
        }
        std::printf("%d PCs: 12 worms fell to the end on every PC, %.1f s at most, taken out of it %d times\n", n, slow, cuts);
        CHECK(slow < 19);
    }
}

// The own last chance is over, the friend's is not. While the friend can be heard it is waited for, and the pilot is told so;
// a friend whose line is dead is not.
void silent() {
    using ac6::coopscript::ScriptHelp;
    ScriptHelp a, b;
    const auto none = [](uint32_t) { return false; };
    uint64_t t = 100000;
    const auto tick = [&](uint64_t ms, bool line) {
        for (const auto end = t + ms; t < end; t += 16) {
            a.step(3230, 5, t, none); b.step(3230, 6, t, none);
            if (const auto p = b.packet(t); p && line) CHECK(a.hear(2, *p, t));
            if (const auto p = a.packet(t)) CHECK(b.hear(1, *p, t));
        }
    };
    tick(30000, true);
    CHECK(!a.lost(t, true) && !a.waitsForFriends(t));
    tick(4000, true);
    CHECK(!a.lost(t, false) && a.waitsForFriends(t) && !b.waitsForFriends(t));
    tick(ScriptHelp::kSilent - 1000, false);
    CHECK(!a.lost(t, false));
    tick(1600, false);
    CHECK(a.lost(t, false) && !a.waitsForFriends(t));
}
// The friend has won, and is gone before its word is told: not failed in the meantime, and not for ever without an end. One who
// leaves without having done anything is not waited for.
void gone() {
    using ac6::coopscript::ScriptHelp;
    enum class How { leaves, garage, silent };
    for (const bool won : {true, false}) for (const auto how : {How::leaves, How::garage, How::silent}) {
        ScriptHelp a, b;
        uint64_t t = 100000;
        const std::vector<uint64_t> both{2}, none{};
        bool ended = false, left = false;
        const auto tick = [&](uint64_t ms) {
            for (const auto end = t + ms; t < end; t += 16) {
                a.step(3230, 5, t, [](uint32_t) { return false; });
                b.step(left ? 0 : 3230, left ? 7 : 6, t, [&](uint32_t e) { return !left && ended && e >= 2106802840 && e <= 2106802842; });
                a.keep(left && how == How::leaves ? none : both);
                if (const auto p = b.packet(t); p && !(left && how != How::garage)) CHECK(a.hear(2, *p, t));
            }
        };
        tick(30000);
        CHECK(!a.lost(t, true));                               // the own last chance is over
        tick(1000);
        ended = won;
        tick(300);
        CHECK(!a.lost(t, false));
        left = true;
        tick(600);
        CHECK(!a.alone());
        if (!won && how != How::silent) { CHECK(a.lost(t, false)); continue; }
        tick(12000);
        CHECK(!a.lost(t, false));
        tick(6000);
        CHECK(a.lost(t, false) == !won);
        tick(ScriptHelp::kWait);
        CHECK(!a.alone() && a.lost(t, false));                 // the word of it has never come
    }
}
// The help for the radio by itself.
void radio() {
    using cs::WormRadio;
    Pc p(1, 11);
    WormRadio r;
    uint64_t t = 100000;
    const auto tick = [&](uint64_t ms) { bool held = false; for (const auto end = t + ms; t < end; t += 10) held = r.holds(p.g, p.worm, 11, t); return held; };
    const auto on = [&](std::initializer_list<int> all) { p.states.clear(); for (const int id : all) p.states[id] = 1e9; p.states_(); };
    on({});
    p.shield(kShield, 0); CHECK(tick(100));                    // not up yet
    p.shield(kShield, 2); CHECK(!tick(100));                   // up, and nobody talks
    p.said(true); CHECK(tick(5000));
    p.said(false); CHECK(tick(300) && !tick(400) && r.counts().held == 1);
    p.shield(kShield, 0); (void)tick(100);
    p.said(true); p.shield(kShield, 3); CHECK(tick(14000) && !tick(1500));  // a talk without an end: not for ever
    p.said(false);
    // Broken, and no talk comes.
    p.shield(0, 1); on({WormRadio::kBroken});
    (void)tick(29000); CHECK(!p.said());
    (void)tick(1500); CHECK(p.said() && r.counts().freed == 1);
    on({WormRadio::kBroken, WormRadio::kFalls}); (void)tick(100); CHECK(!p.said());
    on({WormRadio::kBroken}); (void)tick(60000); CHECK(!p.said() && r.counts().freed == 1);  // once for each fall
    // The next one: the game's own talk comes, and its flag is left alone.
    on({}); (void)tick(100);
    on({WormRadio::kBroken}); (void)tick(20000);
    p.said(true); (void)tick(100);
    on({WormRadio::kBroken, WormRadio::kFalls}); (void)tick(300);
    on({}); (void)tick(300); CHECK(p.said() && r.counts().freed == 1 && !r.counts().refused);
}
// Here the worm gets up already, there it still lies, and the AP goes below the first limit. The stage must not end before the
// worm lies there again, whoever hits, and whoever has left meanwhile.
void gettingUp() {
    for (const bool leaves : {false, true}) for (const bool own : {false, true}) {
        Pc p(1, 11);
        cs::ScriptHelp there;
        uint64_t t = 100000;
        const std::vector<uint64_t> both{2}, none{};
        const auto tick = [&](uint64_t ms, bool here_, bool over) {
            for (const auto end = t + ms; t < end; t += 16) {
                p.help.step(kMission, 11, t, [](uint32_t) { return false; });
                there.step(kMission, 12, t, [&](uint32_t e) { return over && e == flag(2840); });
                p.help.keep(here_ ? both : none);
                if (const auto b = there.packet(t); b && here_) CHECK(p.help.hear(2, *b, t));
            }
        };
        const auto on = [&](std::initializer_list<int> all) { p.states.clear(); for (const int id : all) p.states[id] = 1e9; p.states_(); };
        tick(30000, true, false);
        on({62502003, 62502002}); CHECK(p.asked(2840, true, t));  // it lies: as the game has it
        on({62502003, 62502013, 62502002}); CHECK(!p.asked(2840, true, t));
        on({62502002, 62502003, 62502099}); p.g.poke<int32_t>(kStates + 0x100 + 2 * 0x50, 62502013); CHECK(!p.asked(2840, true, t));  // both at once
        on({62502002}); tick(300, true, !leaves);
        CHECK(!p.asked(2840, own, t) && !p.asked(2841, own, t));  // it gets up
        CHECK(p.asked(2806, own, t) == own);                   // no question of a stage
        if (leaves) { if (!own) continue; tick(300, false, false); }
        CHECK(!p.asked(2840, own, t));
        on({62502003, 62502002}); CHECK(p.asked(2840, own, t));   // the next fall
        CHECK(p.help.counts().tooLate == 1);
    }
    // Nothing to look at: the game's own answer. A new worm in another place: that one is looked at.
    Pc p(1, 11);
    p.help.step(kMission, 11, 100000, [](uint32_t) { return false; });
    cs::ScriptHelp there; there.step(kMission, 12, 100000, [](uint32_t) { return false; });
    CHECK(p.help.hear(2, *there.packet(100000), 100000)); p.help.keep(std::vector<uint64_t>{2});
    p.states[62502002] = 1e9; p.states_();
    CHECK(!p.asked(2840, true, 100000));
    const auto cell = uintptr_t(p.g.peek<uint64_t>(p.worm + cf::off::Chr_Place));
    p.g.poke<uint64_t>(cell, 0);
    CHECK(p.asked(2840, true, 100000));
    p.g.poke<uint64_t>(cell, p.worm);
    CHECK(!p.asked(2840, true, 100000));
    p.g.poke<uint64_t>(p.worm + cf::off::Chr_Effects, 0);
    CHECK(p.asked(2840, true, 100000));
    p.g.poke<uint64_t>(p.worm + cf::off::Chr_Effects, kStates);
    // The time that it lies there is as good as over. Never seen: not known, so as before.
    const auto lies = [&](double left) { p.states = {{62502003, 1e9}, {62502002, 1e9}}; if (left > 0) p.states[62502001] = p.t + left; p.states_(); return p.asked(2840, true, 100000); };
    CHECK(lies(0) && lies(13) && lies(.3) && !lies(.1) && !lies(.01) && !lies(0) && lies(13));
    p.help.step(kMission, 12, 100100, [](uint32_t) { return false; });
    CHECK(lies(0) && lies(.3) && !lies(0));                    // another load
}
// The AP goes below the limit in one of the last moments before the worm gets up, at both stages: it goes on at the next fall.
void lastMoment() {
    unsigned late = 0;
    for (unsigned k = 0; k < 16; ++k) {
        Squad s(2, .2, 1400 + k); s.news = false; arm(s, 7000, 0, 0);
        std::array<int, 2> tried{-1, -1};
        s.run(kLong, [&] {
            for (size_t i = 0; i < 2; ++i) {
                auto& p = *s.pc[i];
                if (p.stage < 4) {
                    if (p.act != Pc::Act::lying || p.stage % 2) continue;
                    if (tried[i] != p.stage && p.states[62502001] - p.t > .032 + .016 * k) continue;  // k 0: in the next picture it is over
                    tried[i] = p.stage;
                }
                p.hurt(kAp, 0xFFFFFFFF13800000ull); p.hits = true;
            }
        }, [&] { return s.ended(); });
        if (!s.all(Pc::End::won)) s.tell(("in the last moment, " + std::to_string(k)).c_str());
        CHECK(s.all(Pc::End::won));
        for (const auto& p : s.pc) late += p->help.counts().tooLate;
    }
    std::printf("in the last moment: 16 fights of 2, all won, %u of 32 had to wait for the next fall\n", late);
    CHECK(late > 8);
}
int main() {
    lastMotion();
    silent();
    gone();
    gettingUp();
    lastMoment();
    radio();
    // One alone, as the game is: the model itself comes to its end.
    { Squad s(1, 0, 1); arm(s, 1800, 4000); ends(s, "alone"); s.tell("alone"); }
    // Without the help: whoever does not hit stays behind for good. This is what the parts are for.
    { Squad s(2, .1, 3); arm(s, 1800, 4000); s.pc[1]->down = true; for (auto& p : s.pc) p->helped = false; s.run(kLong, {}, [&] { return s.ended(); }); s.tell("no help, one is down"); CHECK(s.pc[0]->end == Pc::End::won && s.pc[1]->end == Pc::End::open); }
    // One breaks every shield at once, but needs more than one fall for a stage: the talk of the last fall is still going on as the next shield
    // breaks on the other PC. Without the help for the radio it never falls again there.
    for (const bool help : {false, true}) {
        int stays = 0, held = 0;
        for (unsigned seed = 1; seed <= 24; ++seed) {
            Squad s(2, .2, 1100 + seed); s.news = false; arm(s, 0, 0, 0);
            s.pc[0]->drill = 7000; s.pc[0]->gun = 900;
            auto& p = *s.pc[1];
            p.down = true; p.radioHelped = help; p.stall = 20;     // always a little behind
            s.run(kLong, {}, [&] { return s.ended(); });
            const bool open = p.end == Pc::End::open;
            if (open && !stays++) s.tell("no help for the radio");
            if (open) CHECK(!help && p.waits() > 300);
            held += p.radioHelp.counts().held;
        }
        std::printf("%s for the radio: %d of 24 stay behind for good, held %d times\n", help ? "help" : "no help", stays, held);
        CHECK(help ? !stays && held : stays && !held);
    }
    for (int n = 2; n <= 4; ++n) {
        double apart = 0;
        int winners = 0;
        unsigned late = 0;
        for (unsigned seed = 1; seed <= 12; ++seed) {
            const auto name = [&](const char* w) { static std::string t; t = std::to_string(n) + " PCs, seed " + std::to_string(seed) + ", " + w; return t.c_str(); };
            worst = 0;
            { Squad s(n, .2, seed); arm(s, 1800, 3000); ends(s, name("all shoot")); if (seed == 1) s.tell(name("all shoot")); }
            // The slowest: one does everything, the others lie on the ground from the start to the end. The last chance comes once: less than 4000 is not enough.
            { Squad s(n, .2, 100 + seed); arm(s, 1000, 4500, 0); for (int i = 0; i < n; ++i) s.pc[i]->down = i != int(seed) % n; ends(s, name("one shoots")); if (seed == 1) s.tell(name("one shoots")); }
            // The quickest: all at the same moment, the shield is gone with the first shots, the AP falls through every floor.
            { Squad s(n, .2, 200 + seed); arm(s, 7000, 40000); ends(s, name("at once")); if (seed == 1) s.tell(name("at once")); }
            // One can break the shield, another one shoots.
            { Squad s(n, .2, 300 + seed); arm(s, 0, 0, 0); s.pc[0]->drill = 1500; s.pc[1]->gun = 5000; ends(s, name("two tasks")); }
            // Who shoots is through long before the others, and is gone then: they still have two stages before them and lie on the ground.
            { Squad s(n, .2, 900 + seed); arm(s, 0, 0, 0); s.pc[0]->drill = 7000; s.pc[0]->gun = 20000; for (int i = 1; i < n; ++i) { s.pc[i]->down = true; s.pc[i]->rate = .45; }
              s.news = seed % 2; s.run(kLong, {}, [&] { return s.ended(); }); if (seed <= 2 || !s.all(Pc::End::won)) s.tell(name("left behind")); CHECK(s.all(Pc::End::won)); }
            // The same, and it leaves the squad, too, as soon as it is in the garage. Of two pilots nobody is left then.
            { Squad s(n, .2, 1000 + seed); arm(s, 0, 0, 0); s.pc[0]->drill = 7000; s.pc[0]->gun = 20000; for (int i = 1; i < n; ++i) { s.pc[i]->down = true; s.pc[i]->rate = .45; }
              s.news = false; s.run(kLong, [&] { if (s.pc[0]->left(s.now)) s.gone.insert(0); }, [&] { return s.ended(); });
              if (seed == 1 || !s.all(Pc::End::won)) s.tell(name("left alone")); CHECK(s.gone.contains(0) && s.all(Pc::End::won)); }
            // One PC is slow, loads long and stutters.
            { Squad s(n, .4, 400 + seed); arm(s, 1800, 3000); s.pc[1]->rate = .8; s.pc[1]->stall = 15; ends(s, name("a slow PC")); if (seed == 1) s.tell(name("a slow PC")); }
            // Who shoots most leaves in the middle of it.
            { Squad s(n, .2, 500 + seed); arm(s, 1000, 4500); s.pc[0]->gun = 6000; bool left = false; s.run(kLong, [&] { if (!left && s.pc[1]->stage >= 2) { left = true; s.gone.insert(0); } }, [&] { return s.ended(); }); CHECK(left && s.all(Pc::End::won)); }
            // All start again in the middle of it, not at the same time.
            { Squad s(n, .2, 600 + seed); arm(s, 1800, 3000); s.run(kLong, {}, [&] { return s.pc[0]->stage >= 2; });
              std::vector<uint64_t> due; for (int i = 0; i < n; ++i) due.push_back(s.now + 500 + 3500 * uint64_t(i));
              // Whole, and nothing done, as long as nobody can hurt it in the new try yet, whatever those in the old one still do.
              bool early = true; int all = 0;
              s.run(20, [&] {
                  for (int i = 0; i < n; ++i) { if (due[i] && s.now >= due[i]) { due[i] = 0; s.pc[i]->load += 100; s.pc[i]->begin(); } early &= due[i] || s.pc[i]->invincible; }
                  if (early) for (int i = 0; i < n; ++i) if (!due[i]) CHECK(s.pc[i]->done.empty() && s.pc[i]->ap() == kAp);
                  all += early && std::all_of(due.begin(), due.end(), [](uint64_t d) { return !d; });
              });
              CHECK(all > 30);                                 // half a second with everybody in it
              ends(s, name("again")); }
            // The last chance is missed: failed for all, not for one alone.
            { Squad s(n, .2, 700 + seed); arm(s, 1800, 3000); s.run(kLong, [&] { for (auto& p : s.pc) if (p->stage >= 4) p->gun = p->allies = 0; }, [&] { return s.ended(); }); if (seed == 1 || !s.all(Pc::End::failed) || s.spread() >= 1) s.tell(name("missed")); CHECK(s.all(Pc::End::failed) && s.spread() < 1); }
            // Missed by all but the last one to get there: won for all.
            { Squad s(n, .2, 800 + seed); arm(s, 1800, 3000);
              s.run(kLong, [&] { for (auto& p : s.pc) if (p->stage >= 4) { p->allies = 0; bool rest = true; for (auto& q : s.pc) if (q != p && !(q->act == Pc::Act::final && q->t - q->since > 20.2)) rest = false; p->gun = rest ? 60000.f : 0.f; } }, [&] { return s.ended(); });
              CHECK(s.all(Pc::End::won) || s.all(Pc::End::failed)); }
            // The same, and whoever wins leaves the squad at that moment: its word is still to come. Won for the rest, too.
            { Squad s(n, .2, 1200 + seed); arm(s, 1800, 3000);
              s.run(kLong, [&] {
                  for (int i = 0; i < n; ++i) if (s.pc[i]->end == Pc::End::won && !s.pc[i]->byFlag) s.gone.insert(i);
                  for (auto& p : s.pc) if (p->stage >= 4) { p->allies = 0; bool rest = true; for (auto& q : s.pc) if (q != p && !(q->act == Pc::Act::final && q->t - q->since > 20.2)) rest = false; p->gun = rest ? 60000.f : 0.f; }
              }, [&] { return s.ended(); });
              const bool won = std::any_of(s.pc.begin(), s.pc.end(), [](const auto& p) { return p->end == Pc::End::won; });
              if (!s.all(won ? Pc::End::won : Pc::End::failed)) s.tell(name("the winner leaves"));
              CHECK(s.all(won ? Pc::End::won : Pc::End::failed)); winners += won; }
            // One shoots, and where the worm fell earlier it gets up already as the AP goes below the limit. No word of a win: each has to
            // get through all the stages by itself.
            { Squad s(n, .2, 1300 + seed); s.news = false; arm(s, 0, 0, 0); s.pc[0]->drill = 7000; for (int i = 1; i < n; ++i) s.pc[i]->down = true;
              s.run(kLong, [&] { s.pc[0]->gun = s.pc[0]->stage >= 4 ? 20000.f : 2200.f + 150.f * float(seed); }, [&] { return s.ended(); });
              if (!s.all(Pc::End::won)) s.tell(name("gets up already"));
              CHECK(s.all(Pc::End::won));
              for (const auto& p : s.pc) late += p->help.counts().tooLate; }
            apart = std::max(apart, worst);
        }
        std::printf("%d PCs: 12 seeds of 10 fights, everybody at the same end, at most %.0f s apart; %d winners left at once, %u stages had to wait for the next fall\n", n, apart, winners, late);
        CHECK(winners && late);
    }
    std::puts("coop worm: ok");
}
