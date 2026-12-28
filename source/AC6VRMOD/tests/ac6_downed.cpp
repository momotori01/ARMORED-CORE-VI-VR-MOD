// The pose, smoke and sparks of a shot-down AC (src/ac6_downed.hpp) against a fake AC6 1.09.0.0. No game.
#include "ac6_downed.hpp"
#include "ac6_downed_trial.hpp"
#include <cstdio>
#include <limits>
#include <map>
#include <vector>

using namespace ac6;
#define CHECK(...) do{if(!(__VA_ARGS__)){std::printf("FAIL %d %s\n",__LINE__,#__VA_ARGS__);return 1;}}while(false)

namespace {
struct Fake final : mem::Memory {
    mutable std::map<uintptr_t, std::vector<uint8_t>> blocks;
    mutable unsigned writes{};
    uint8_t* at(uintptr_t a, size_t n) const {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return nullptr;
        --it;
        return a + n <= it->first + it->second.size() ? it->second.data() + (a - it->first) : nullptr;
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        const auto p = at(a, n);
        if (p) std::memcpy(out, p, n);
        return p;
    }
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override {
        ++writes;
        const auto p = at(a, n);
        if (p) std::memcpy(p, in, n);
        return p;
    }
    uintptr_t base() const noexcept override { return mem::kPreferredBase; }
    template <class T> void set(uintptr_t a, T v) const {
        if (const auto p = at(a, sizeof v)) std::memcpy(p, &v, sizeof v);
        else std::printf("test setup: %llx is not mapped\n", static_cast<unsigned long long>(a));
    }
    template <class T> T get(uintptr_t a) const { T v{}; std::memcpy(&v, at(a, sizeof v), sizeof v); return v; }
};
constexpr uintptr_t H = 0x7FF400000000, Chr = H + 0x20000, Mods = H + 0x40000, Event = H + 0x50000, Action = H + 0x100000,
                    Chr2 = H + 0x70000, Mods2 = H + 0x80000, Event2 = H + 0x90000;
void character(Fake& f, uintptr_t chr, uintptr_t mods, uintptr_t event) {
    f.blocks[chr] = std::vector<uint8_t>(0x1000);
    f.set(chr + mem::off::Chr_Modules, mods);
    f.blocks[mods] = std::vector<uint8_t>(0x400);
    f.set(mods + downed::off::Mod_Event, event);
    f.set(mods + mem::off::Mod_AimTurn, Action);
    f.blocks[event] = std::vector<uint8_t>(0x50);
    f.set(event, f.base() + uintptr_t(downed::rva::EventVtable));
    f.set(event + downed::off::Mod_Owner, chr);
    f.set(event + downed::off::Event_Motion, -1);
}
void build(Fake& f) {
    f.blocks[Action] = std::vector<uint8_t>(0x40000);
    f.set(Action + downed::off::Action_Motion, 10);
    character(f, Chr, Mods, Event);
    character(f, Chr2, Mods2, Event2);
}
// exe+0x82D310: takes the request once per update.
int take(const Fake& f) {
    const int id = f.get<int>(Event + downed::off::Event_Motion);
    if (id != -1) {
        f.set(Action + downed::off::Action_Motion, id);
        f.set(Event + downed::off::Event_Motion, -1);
    }
    return id;
}
int playing(const Fake& f) { return f.get<int>(Action + downed::off::Action_Motion); }

int signatures() {
    Fake f;
    CHECK(!downed::supported(f));
    for (const auto& s : mem::kSignatures) f.blocks[f.base() + s.rva] = {s.bytes.begin(), s.bytes.begin() + s.size};
    CHECK(!downed::supported(f));
    for (const auto& s : downed::kSignatures) f.blocks[f.base() + s.rva] = {s.bytes.begin(), s.bytes.begin() + s.size};
    CHECK(downed::supported(f));
    f.set<uint8_t>(f.base() + downed::rva::SfxCreate, 0x90);
    CHECK(!downed::supported(f));
    return 0;
}
int rule() {
    using downed::down;
    CHECK(!down(1, false) && down(0, false) && down(-5, false));  // solo: the game's own rule
    CHECK(down(1, true) && down(0, true) && !down(2, true));      // co-op: AP is held at 1
    return 0;
}
int pose() {
    using Phase = downed::Pose::Phase;
    constexpr double dt = 1. / 60;
    const downed::Motions motions{80002, 3.0, 80000, 6.67, 80003};
    Fake f;
    build(f);
    downed::Pose p{motions};
    double t = 100;
    std::vector<std::pair<double, int>> taken;
    // `length`: how long the game plays a motion before it goes back to standing (10) by itself.
    double started = 0;
    const auto run = [&](double seconds, bool isDown) {
        for (const double end = t + seconds; t < end; t += dt) {
            p.step(f, Chr, isDown, t);
            if (const int id = take(f); id != -1) { taken.push_back({t, id}); started = t; }
            const int now = playing(f);
            const double length = now == motions.fall ? 3.0 : now == motions.hold ? 6.67 : now == motions.rise ? 9.37 : 1e9;
            if (t - started >= length) f.set(Action + downed::off::Action_Motion, 10);
        }
    };
    // Running: nothing is ever written.
    run(10, false);
    CHECK(f.writes == 0 && taken.empty());
    // Down: the way down at once, then the pose, begun again before it ends. Never standing in between.
    const double down = t;
    run(1, true);
    CHECK(taken.size() == 1 && taken[0].second == motions.fall && taken[0].first == down && p.phase() == Phase::falling);
    bool stood = false;
    for (int i = 0; i < 290; ++i) { run(.1, true); stood |= playing(f) == 10; }
    CHECK(!stood && p.phase() == Phase::down && taken.size() == 6);
    for (size_t i = 1; i < taken.size(); ++i) CHECK(taken[i].second == motions.hold);
    CHECK(taken[1].first - down > 2.8 && taken[1].first - down < 3 && taken[2].first - taken[1].first > 6.4 && taken[2].first - taken[1].first < 6.67);
    // A hit throws it out of the pose: asked again after a second, not every update.
    taken.clear();
    const double hit = t;
    f.set(Action + downed::off::Action_Motion, 60020);
    run(3, true);
    CHECK(taken.size() == 1 && taken[0].second == motions.hold && taken[0].first - hit > .9 && taken[0].first - hit < 1.1);
    // Somebody else's request is waiting: ours does not replace it.
    f.set(Action + downed::off::Action_Motion, 10);
    f.set(Event + downed::off::Event_Motion, 4200);
    for (int i = 0; i < 120; ++i, t += dt) CHECK(!p.step(f, Chr, true, t));
    CHECK(f.get<int>(Event + downed::off::Event_Motion) == 4200);
    f.set(Event + downed::off::Event_Motion, -1);
    // Up: the way up once, then the game is left alone.
    taken.clear();
    run(20, false);
    CHECK(taken.size() == 1 && taken[0].second == motions.rise && p.phase() == Phase::up && playing(f) == 10);
    // A hit during the fall: straight to the pose. Up again before the fall has ended.
    taken.clear();
    run(1, true);
    f.set(Action + downed::off::Action_Motion, 60020);
    run(1, true);
    CHECK(taken.size() == 2 && taken[1].second == motions.hold);
    run(12, false);
    taken.clear();
    run(1, true);
    run(12, false);
    CHECK(taken.size() == 2 && taken[1].second == motions.rise && p.phase() == Phase::up);
    // The motions as they are chosen, each played for the length of its file (.hkx of c0000, c0100, c0200, c0300): from the
    // shot to the way up the AC never stands. 20 frames a second, too: then the next request may come late by a frame.
    for (const double frame : {1. / 90, 1. / 20}) for (const double fallFile : {5.33, 7.03}) {
        Fake g;
        build(g);
        downed::Pose real;
        constexpr downed::Motions own;
        double at = 5, begun = 5;
        int asks = 0, left = 0;
        const auto game = [&](double seconds, bool isDown) {
            for (const double end = at + seconds; at < end; at += frame) {
                real.step(g, Chr, isDown, at);
                if (take(g) != -1) { ++asks; begun = at; }
                const int now = playing(g);
                const double length = now == own.fall ? fallFile : now == own.hold ? 1.00 : now == own.rise ? 1.33 : 1e9;
                if (at - begun >= length) g.set(Action + downed::off::Action_Motion, 10);
                left += isDown && at > 5.1 && playing(g) == 10;
            }
        };
        game(15, true);
        CHECK(left == 0 && real.phase() == Phase::down && asks > 10 && asks < 20);
        // One frame of 0.6 s: at most that frame shows it on its feet, and no second of waiting comes after it.
        for (int i = 0; i < 200 && at - begun < .5; ++i) game(frame, true);
        at += .6;
        g.set(Action + downed::off::Action_Motion, 10);
        left = 0;
        game(3, true);
        CHECK(left <= 1 && playing(g) == own.hold);
        game(3, false);
        CHECK(real.phase() == Phase::up && playing(g) == 10);
    }
    // The game never plays what is asked for: a few requests, given up on the way up, no storm on the way down.
    unsigned asked = 0;
    const auto deaf = [&](double seconds, bool isDown) {
        asked = 0;
        for (const double end = t + seconds; t < end; t += dt) {
            asked += p.step(f, Chr, isDown, t);
            f.set(Event + downed::off::Event_Motion, -1);
        }
    };
    deaf(20, true);
    CHECK(asked >= 15 && asked <= 25);
    deaf(20, false);
    CHECK(asked >= 2 && asked <= 4 && p.phase() == Phase::up);
    return 0;
}
// Shot down in the air: hit, falling until the height rests, the blast on the ground, the wreck there.
int air() {
    using Phase = downed::Pose::Phase;
    constexpr double dt = 1. / 60;
    constexpr uintptr_t Body = H + 0xA0000;
    const downed::Motions k{};
    CHECK(downed::flying(125020) && downed::flying(100000) && !downed::flying(25020) && !downed::flying(10101));
    CHECK(downed::grounded(10) && downed::grounded(25020) && !downed::grounded(60020) && !downed::grounded(10100) && !downed::grounded(-1));
    for (const double height : {0., 4., 60., 300.}) {       // metres to the ground, still on the way up at 8 m/s
        Fake f;
        build(f);
        f.blocks[Body] = std::vector<uint8_t>(0x100);
        f.set(Mods + mem::off::Mod_Physics, Body);
        downed::Pose p;
        double t = 50, y = height, speed = 8, landed = -1;
        std::vector<std::pair<double, int>> taken;
        const auto run = [&](double seconds, bool isDown) {
            for (const double end = t + seconds; t < end; t += dt) {
                if (y > 0 || speed > 0) { speed -= 9.8 * dt; y = std::max(0., y + speed * dt); }
                if (y == 0 && landed < 0 && speed < 0) landed = t;
                f.set(Body + mem::off::Phys_Position + 4, static_cast<float>(y));
                p.step(f, Chr, isDown, t);
                if (const int id = take(f); id != -1) taken.push_back({t, id});
            }
        };
        double paused = 0;
        f.set(Action + downed::off::Action_Motion, 125020);
        run(.1, false);
        f.set(Action + downed::off::Action_Motion, 60020);  // the hit itself does not hide the flight
        run(.1, false);
        CHECK(taken.empty() && f.writes == 0);
        run(.5, true);
        t += 40;                                            // the pause menu while it falls: no landing, the next motion at most
        paused = t;
        run(.1, true);
        CHECK(landed < 0 && p.phase() == Phase::dropping && taken.size() == 2 && taken[1].second == k.airTurn);
        run(20, true);
        CHECK(taken.size() >= 4 && taken[0].second == k.airFall && taken[1].first - paused < .05);
        size_t i = 2;
        for (; taken[i].second == k.airHold; ++i) {     // turned over once, then the loop, each before the last has ended
            const double gap = taken[i].first - taken[i - 1].first, full = i == 2 ? k.airTurnSeconds : k.airHoldSeconds;
            CHECK(gap > full - .23 && gap < full);
        }
        CHECK((height > 0) == (i > 2) && (height > 100) == (i > 4) && taken[i].second == k.land && landed > 0);
        CHECK(taken[i].first - landed > .2 && taken[i].first - landed < .4);
        const double blast = taken[i++].first;
        CHECK(taken[i].second == k.landHold && taken[i].first - blast > k.landSeconds - .23 && taken[i].first - blast < k.landSeconds && p.phase() == Phase::down);
        for (; i < taken.size(); ++i) CHECK(taken[i].second == k.landHold);
        // Up, and shot down again while standing: the ground's motions.
        taken.clear();
        run(2, false);
        CHECK(taken.size() == 1 && taken[0].second == k.rise && p.phase() == Phase::up);
        f.set(Action + downed::off::Action_Motion, 10);
        run(1, false);
        run(1, true);
        CHECK(taken.size() == 2 && taken[1].second == k.fall);
    }
    // Never at rest: as on the ground after 15 s. Without a position: at once.
    for (const bool readable : {true, false}) {
        Fake f;
        build(f);
        f.blocks[Body] = std::vector<uint8_t>(0x100);
        if (readable) f.set(Mods + mem::off::Mod_Physics, Body);
        f.set(Action + downed::off::Action_Motion, 100000);
        downed::Pose p;
        double t = 5;
        (void)p.step(f, Chr, false, t);
        const double down = t;
        for (; p.phase() != Phase::falling; t += dt) {
            f.set(Body + mem::off::Phys_Position + 4, static_cast<float>(-20 * t));
            (void)p.step(f, Chr, true, t);
            (void)take(f);
            CHECK(t - down < 20);
        }
        CHECK(readable ? t - down > 14.9 && t - down < 15.2 : t - down < .1);
    }
    return 0;
}
// The way up fades in: the request goes one step further on than the event module, and the fade that the game begins is made longer.
constexpr uintptr_t Input = H + 0x200000, States = H + 0x210000, File = H + 0x220000, Ctrl = H + 0x230000, Anim = H + 0x240000, Player = H + 0x250000,
                    Layers = H + 0x260000, List = H + 0x270000, Plays = H + 0x280000;
struct Fade { int state; float length, left; };
void input(Fake& f) {
    build(f);
    f.blocks[Input] = std::vector<uint8_t>(0x200);
    f.set(Input, f.base() + uintptr_t(downed::rva::InputVtable));
    f.set(Mods + mem::off::Mod_PrivateData, Input);
    f.blocks[States] = std::vector<uint8_t>(0x20);
    f.blocks[File] = std::vector<uint8_t>(0x100);
    f.set(Action + downed::off::Action_States, States);
    f.set(States + 8, File);
    f.set<int16_t>(File + downed::off::States_Event, 379);
    f.set(Input + downed::off::Input_State, -1);
    f.set(Input + downed::off::Input_Motion, -1);
    f.set<uint8_t>(Input + downed::off::Input_Forced, 0xFF);
    f.blocks[Ctrl] = std::vector<uint8_t>(0x100);
    f.set(Chr + mem::off::Chr_ChrCtrl, Ctrl);
    f.set(Ctrl, f.base() + uintptr_t(mem::rva::ChrCtrlVtable));
    f.set(Ctrl + mem::off::Ctrl_Owner, Chr);
    f.set(Ctrl + downed::off::Ctrl_Anim, Anim);
    f.blocks[Anim] = std::vector<uint8_t>(0x1700);
    f.set(Anim + downed::off::Anim_Player, Player);
    f.blocks[Player] = std::vector<uint8_t>(0x20);
    f.set(Player + 4, 2);
    f.set(Player + 0x10, Layers);
    f.blocks[Layers] = std::vector<uint8_t>(0x98 * 2);
    f.blocks[List] = std::vector<uint8_t>(0x80);
    f.blocks[Plays] = std::vector<uint8_t>(0x1000);
    for (int i = 0; i < 2; ++i) {
        f.set(Layers + 0x98 * i + 0x10, List + 0x40 * i);
        f.set(Layers + 0x98 * i + 0x18, i ? 1 : 4);
    }
    for (int k = 0; k < 4; ++k) f.set(List + 8 * k, Plays + 0x100 * k);
    f.set(List + 0x40, Plays + 0x400);
}
void play(const Fake& f, int k, Fade v) {
    f.set(Plays + 0x100 * k + downed::off::Play_State, v.state);
    f.set(Plays + 0x100 * k + downed::off::Play_Fade, v.length);
    f.set(Plays + 0x100 * k + downed::off::Play_Fade + 4, v.left);
}
bool plays(const Fake& f, int k, Fade v) {
    return f.get<int>(Plays + 0x100 * k + downed::off::Play_State) == v.state && std::abs(f.get<float>(Plays + 0x100 * k + downed::off::Play_Fade) - v.length) < 1e-4f &&
           std::abs(f.get<float>(Plays + 0x100 * k + downed::off::Play_Fade + 4) - v.left) < 1e-4f;
}
// exe+0x82D310, then 0x80F8C0: what the event module hands on is forced. Returns the motion that starts, and whether it was forced.
std::pair<int, bool> start(const Fake& f) {
    using namespace downed::off;
    if (const int id = f.get<int>(Event + Event_Motion); id != -1) {
        f.set(Input + Input_Motion, id);
        f.set<uint8_t>(Input + Input_Forced, 0xFF);
        f.set(Input + Input_State, 379);
        f.set(Event + Event_Motion, -1);
    }
    if (f.get<int>(Input + Input_State) != 379) return {-1, false};
    const std::pair<int, bool> r{f.get<int>(Input + Input_Motion), f.get<uint8_t>(Input + Input_Forced) != 0};
    f.set(Action + Action_Motion, r.first);
    f.set(Input + Input_State, -1);
    f.set(Input + Input_Motion, -1);
    f.set<uint8_t>(Input + Input_Forced, 0xFF);
    return r;
}
int fading() {
    using Phase = downed::Pose::Phase;
    using namespace downed::off;
    constexpr downed::Motions k;
    for (const double dt : {1. / 90, 1. / 20}) for (const int late : {0, 1, 2}) {
        Fake f;
        input(f);
        downed::Pose p;
        double t = 1;
        std::vector<std::pair<int, bool>> begun;
        const auto update = [&](bool isDown) { if (const auto s = start(f); s.first != -1) begun.push_back(s); p.step(f, Chr, isDown, t); t += dt; };
        for (int i = 0; i * dt < 8; ++i) update(true);
        CHECK(p.phase() == Phase::down && begun.size() > 3);
        for (const auto& b : begun) CHECK(b.second && b.first != k.rise);      // the way down as it was
        play(f, 0, {1, 0, 0});
        update(false);
        begun.clear();
        CHECK(f.get<int>(Event + Event_Motion) == -1 && f.get<int>(Input + Input_State) == 379 && f.get<int>(Input + Input_Motion) == k.rise && !f.get<uint8_t>(Input + Input_Forced));
        // The game takes it, and begins its own fade at once or an update or two later.
        const float rest = .2667f - float(dt);
        for (int i = 0; i < late; ++i) update(false);
        play(f, 0, {3, .2667f, rest});
        play(f, 1, {2, .2667f, rest});
        play(f, 2, {3, .1f, .05f});      // another fade, of something else
        play(f, 4, {2, .2667f, rest});   // the second layer
        update(false);
        CHECK(begun.size() == 1 && begun[0] == std::pair(k.rise, false));
        for (const int e : {0, 1, 4}) CHECK(plays(f, e, {e ? 2 : 3, 1.f, rest / .2667f}));
        CHECK(plays(f, 2, {3, .1f, .05f}) && plays(f, 3, {0, 0, 0}));
        // Once. A fade of the game's own after that keeps its length.
        play(f, 1, {2, .3f, .3f});
        const auto writes = f.writes;
        for (int i = 0; i < 100; ++i) update(false);
        CHECK(plays(f, 1, {2, .3f, .3f}) && f.writes == writes && begun.size() == 1 && p.phase() == Phase::up);
    }
    // Down again at once: the fade that was looked for is forgotten.
    {
        Fake f;
        input(f);
        downed::Pose p;
        p.step(f, Chr, true, 1);
        (void)start(f);
        p.step(f, Chr, false, 1.1);
        (void)start(f);
        p.step(f, Chr, true, 1.11);
        play(f, 1, {2, .2f, .2f});
        CHECK(start(f) == std::pair(k.fall, true));
        p.step(f, Chr, true, 1.12);
        CHECK(plays(f, 1, {2, .2f, .2f}));
    }
    // Not at rest, not known, or not wanted: the event module as before, and nothing written beside it.
    for (int why = 0; why < 9; ++why) {
        Fake f;
        input(f);
        downed::Motions own;
        if (why == 0) f.set(Input + Input_State, 12);
        if (why == 1) f.set(Input + Input_Motion, 4200);
        if (why == 2) f.set<uint8_t>(Input + Input_Forced, 0);
        if (why == 3) f.set<uint8_t>(Input + Input_Flag, 1);
        if (why == 4) f.set(Input, uintptr_t(5));
        if (why == 5) f.set<int16_t>(File + States_Event, -1);
        if (why == 6) f.set(Action + Action_States, uintptr_t(0));
        if (why == 7) f.set(Mods + mem::off::Mod_PrivateData, uintptr_t(0));
        if (why == 8) own.riseFade = 0;
        const auto before = f.blocks[Input];
        downed::Pose p{own};
        p.step(f, Chr, true, 1);
        f.set(Event + Event_Motion, -1);
        f.set(Action + Action_Motion, own.fall);
        CHECK(p.step(f, Chr, false, 1.1));
        CHECK(f.get<int>(Event + Event_Motion) == own.rise && f.blocks[Input] == before);
    }
    // The game does not take it: asked for again after a second, by the event module.
    {
        Fake f;
        input(f);
        downed::Pose p;
        p.step(f, Chr, true, 1);
        (void)start(f);
        CHECK(p.step(f, Chr, false, 2) && f.get<int>(Input + Input_State) == 379);
        for (double t = 2.1; t < 2.95; t += .1) CHECK(!p.step(f, Chr, false, t));
        CHECK(p.step(f, Chr, false, 3.05) && f.get<int>(Event + Event_Motion) == k.rise);
    }
    // Fades that make no sense are left alone, and so is an animation that is not there.
    {
        Fake f;
        input(f);
        const float nan = std::numeric_limits<float>::quiet_NaN();
        for (const Fade bad : {Fade{2, 0, 0}, Fade{2, nan, nan}, Fade{2, .2f, .3f}, Fade{2, .2f, -1}, Fade{2, 1.5f, 1}, Fade{1, .2f, .1f}, Fade{3, .2f, .1f}, Fade{7, .2f, .1f}}) {
            play(f, 1, bad);
            CHECK(downed::stretchFade(f, Chr, 1) == 0 && f.writes == 0);
        }
        play(f, 1, {2, .2f, .1f});
        for (const int n : {-1, 1000}) { f.set(Layers + 0x18, n); CHECK(downed::stretchFade(f, Chr, 1) == 0); }
        f.set(Layers + 0x18, 4);
        CHECK(downed::stretchFade(f, Chr2, 1) == 0 && f.writes == 0 && downed::stretchFade(f, Chr, 1) == 1 && plays(f, 1, {2, 1, .5f}));
        play(f, 1, {2, .2f, .1f});
        f.set(Player + 0x10, uintptr_t(0));
        CHECK(downed::stretchFade(f, Chr, 1) == 0 && plays(f, 1, {2, .2f, .1f}));
    }
    return 0;
}
int unknown() {
    Fake f;
    build(f);
    downed::Pose p;
    // Another class, another owner, no action module, no character, no time.
    f.set(Event, uintptr_t(0x143806A90));
    CHECK(!p.step(f, Chr, true, 1) && f.writes == 0);
    f.set(Event, f.base() + uintptr_t(downed::rva::EventVtable));
    f.set(Event + downed::off::Mod_Owner, Chr2);
    CHECK(!p.step(f, Chr, true, 2) && f.writes == 0);
    f.set(Event + downed::off::Mod_Owner, Chr);
    f.set(Mods + mem::off::Mod_AimTurn, uintptr_t(0));
    CHECK(!p.step(f, Chr, true, 3) && f.writes == 0);
    f.set(Mods + mem::off::Mod_AimTurn, Action);
    CHECK(!p.step(f, 0, true, 4) && !p.step(f, Chr, true, std::numeric_limits<double>::quiet_NaN()) && f.writes == 0);
    CHECK(p.step(f, Chr, true, 5));
    // A new character object starts running: no way up is asked for.
    f.writes = 0;
    CHECK(!p.step(f, Chr2, false, 6) && p.phase() == downed::Pose::Phase::up && f.writes == 0);
    CHECK(p.step(f, Chr2, true, 7) && f.get<int>(Event2 + downed::off::Event_Motion) == downed::Motions{}.fall);
    // No effect system: nothing is called.
    CHECK(!downed::spawn(f, {400014, {}}));
    return 0;
}
int wreck() {
    const downed::Effects e{11, 22, 33};
    const auto body = downed::Body::around({100, -2, 50});
    CHECK(body.usable());
    downed::Wreck w{e, 7};
    for (double t = 0; t < 5; t += .016) CHECK(w.step(false, body, t).count == 0);
    std::vector<double> smoke, sparks;
    unsigned bursts = 0;
    for (double t = 5; t < 65; t += .016)
        for (const auto& b : w.step(true, body, t)) {
            CHECK(std::abs(b.at.x - 100) < 3 && b.at.y > 4 && b.at.y < 8 && std::abs(b.at.z - 50) < 3);
            if (b.effect == e.smoke) smoke.push_back(t);
            else if (b.effect == e.sparks) sparks.push_back(t);
            else { CHECK(b.effect == e.burst); ++bursts; }
        }
    CHECK(bursts == 1 && smoke.size() > 50 && smoke.size() < 60 && sparks.size() > 30 && sparks.size() < 70);
    for (size_t i = 1; i < smoke.size(); ++i) CHECK(smoke[i] - smoke[i - 1] < 1.5);  // no gap in the column
    for (size_t i = 1; i < sparks.size(); ++i) CHECK(sparks[i] - sparks[i - 1] >= .5 && sparks[i] - sparks[i - 1] < 2.3);
    // Up again: it ends at once. Down again: a new burst. A long pause gives one puff, not a pile.
    CHECK(w.step(false, body, 65).count == 0);
    CHECK(w.step(true, body, 66).count == 2);
    CHECK(w.step(true, body, 90).count <= 2);
    // A broken reading of the body shows nothing, and does not count as getting up.
    auto bad = body;
    bad.head.y = std::numeric_limits<float>::quiet_NaN();
    CHECK(!bad.usable() && w.step(true, bad, 91).count == 0);
    for (const auto& b : w.step(true, body, 92)) CHECK(b.effect != e.burst);
    // Two ACs with other seeds do not crackle together.
    downed::Wreck a{e, 1}, b{e, 2};
    unsigned together = 0, all = 0;
    for (double t = 0; t < 60; t += .016) {
        bool x = false, y = false;
        for (const auto& i : a.step(true, body, t)) x |= i.effect == e.sparks;
        for (const auto& i : b.step(true, body, t)) y |= i.effect == e.sparks;
        together += x && y;
        all += x;
    }
    CHECK(together * 4 < all);
    return 0;
}
int together() {
    Fake f;
    build(f);
    downed::Actor a;
    const auto body = downed::Body::around({});
    CHECK(!a.step(f, Chr, false, body, 1).asked && a.step(f, Chr, false, body, 1).bursts.count == 0);
    const auto s = a.step(f, Chr, true, body, 2);
    CHECK(s.asked && s.bursts.count == 1 && a.phase() == downed::Pose::Phase::falling);
    CHECK(a.step(f, 0, true, body, 3).bursts.count == 0);
    return 0;
}
int trial() {
    using downed::numbers;
    const auto n = numbers(L"8,6,80100");
    CHECK(n.count == 3 && n.at(0, 1) == 8 && n.at(2, 1) == 80100 && n.at(3, 7) == 7);
    CHECK(numbers(L"8,0,5").at(1, 9) == 9);
    for (const auto* bad : {L"", L",", L"8,", L"8,,6", L"8;6", L"-8", L" 8", L"99999999999"}) CHECK(numbers(bad).count == 0);
    CHECK(numbers(L"1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1").count == 0);
    const auto list = numbers(L"10,4,10000,10001");
    CHECK(downed::due(list, 9.9) == 0 && downed::due(list, 10) == 2 && downed::due(list, 13.9) == 2);
    CHECK(downed::due(list, 14) == 3 && downed::due(list, 18) == 0 && downed::due(numbers(L"10,4"), 11) == 0);
    CHECK(downed::due(numbers(L"10,0,5"), 11) == 0 && list.at(downed::due(list, 14), 0) == 10001);
    downed::Clock c{8, 6};
    CHECK(c.seconds(Chr, 100) == 0 && !c.down(7.9) && c.down(8) && c.down(13.9) && !c.down(14));
    double t = 100, played = 0;
    for (int i = 0; i < 160; ++i) played = c.seconds(Chr, t += 1. / 32);
    CHECK(played == 5);
    CHECK(c.seconds(Chr, t += 45) == 5.1);  // the pause menu
    CHECK(c.seconds(Chr, t - 1) == 5.1 && c.seconds(Chr2, t) == 0);
    CHECK(!downed::attachTrial([](const char*) {}));  // off without the environment
    return 0;
}
}  // namespace
int main() {
    if (signatures() || rule() || pose() || air() || fading() || unknown() || wreck() || together() || trial()) return 1;
    std::puts("ac6_downed ok");
    return 0;
}
