// AP, ACS and shutdown read from a fake AC6 1.09.0.0, and the solo cockpit rule on top of it
// (src/ac6_vitals.hpp) run through the real damage timeline (src/cabin_damage.hpp). No game.
#include "ac6_vitals.hpp"
#include "cabin_damage.hpp"
#include "scene_step.hpp"
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <string_view>
#include <vector>

using namespace ac6;
#define CHECK(...) do{if(!(__VA_ARGS__)){std::printf("FAIL %d %s\n",__LINE__,#__VA_ARGS__);return 1;}}while(false)

namespace {
struct Fake final : mem::Memory {
    mutable std::map<uintptr_t, std::vector<uint8_t>> blocks;
    mutable unsigned writes{};
    // Runs once, after the given number of further reads: the game changing under the reader.
    mutable int countdown{-1};
    mutable std::function<void()> change;

    uint8_t* at(uintptr_t a, size_t n) const {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return nullptr;
        --it;
        return a + n <= it->first + it->second.size() ? it->second.data() + (a - it->first) : nullptr;
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        if (countdown >= 0 && countdown-- == 0) change();
        const auto p = at(a, n);
        if (p) std::memcpy(out, p, n);
        return p;
    }
    bool write(uintptr_t, const void*, size_t) const noexcept override { ++writes; return false; }
    uintptr_t base() const noexcept override { return mem::kPreferredBase; }
    template <class T> void set(uintptr_t a, T v) {
        if (const auto p = at(a, sizeof v)) std::memcpy(p, &v, sizeof v);
        else std::printf("test setup: %llx is not mapped\n", static_cast<unsigned long long>(a));
    }
    void code(const mem::Signature& s) { blocks[base() + s.rva] = {s.bytes.begin(), s.bytes.begin() + s.size}; }
};

constexpr uintptr_t H = 0x7FF400000000, Wcm = H, Chr = H + 0x20000, Mods = H + 0x40000, Data = H + 0x50000,
                    Gauge = H + 0x60000, Chr2 = H + 0x70000, Ctrl = H + 0x80000, Pad = H + 0x90000;

void build(Fake& f) {
    for (const auto& s : mem::kSignatures) f.code(s);
    for (const auto& s : vitals::kSignatures) f.code(s);
    f.blocks[f.base() + mem::rva::WorldChrMan] = std::vector<uint8_t>(8);
    f.set(f.base() + mem::rva::WorldChrMan, Wcm);
    f.blocks[Wcm] = std::vector<uint8_t>(0xB000);
    f.set(Wcm + mem::off::WCM_LocalPlayer, Chr);
    f.blocks[Chr] = std::vector<uint8_t>(0x1000);
    f.set(Chr, f.base() + mem::rva::PlayerInsVtable);
    f.set(Chr + mem::off::Chr_Modules, Mods);
    f.blocks[Mods] = std::vector<uint8_t>(0x400);
    f.set(Mods + mem::off::Mod_Data, Data);
    f.set(Mods + vitals::off::Mod_Gauge, Gauge);
    f.blocks[Data] = std::vector<uint8_t>(0x400);
    f.set(Data, f.base() + vitals::rva::DataVtable);
    f.set(Data + 8, Chr);
    f.set(Data + 0x278, 8900);
    f.set(Data + 0x27C, 8900);
    f.blocks[Gauge] = std::vector<uint8_t>(0x200);
    f.set(Gauge, f.base() + vitals::rva::GaugeVtable);
    f.set(Gauge + 8, Chr);
    f.set(Chr + mem::off::Chr_ChrCtrl, Ctrl);
    f.blocks[Ctrl] = std::vector<uint8_t>(0x800);
    f.set(Ctrl, f.base() + mem::rva::ChrCtrlVtable);
    f.set(Ctrl + mem::off::Ctrl_Owner, Chr);
    f.set(Ctrl + mem::off::Ctrl_MoveCtrl, Pad);
    f.blocks[Pad] = std::vector<uint8_t>(0x400);
    f.set(Pad, f.base() + mem::rva::PadCtlVtable);
    f.set(Pad + mem::off::Ctl_Owner, Chr);
}

int memory() {
    Fake f;
    build(f);
    vitals::Reader reader;
    auto r = reader.read(f);
    CHECK(r.reading && r.issue == vitals::Issue::none);
    CHECK(r.reading->ap == 8900 && r.reading->maxAp == 8900 && r.reading->actor == Chr);
    CHECK(!r.reading->staggered() && !r.reading->down() && r.control);
    f.set(Pad, f.base() + 0x3700000);  // the garage's controller
    CHECK(reader.read(f).reading && !reader.read(f).control);
    f.set(Pad, f.base() + mem::rva::PadCtlVtable);
    f.set(Data + 0x278, 1200);
    f.set(Gauge + 0x130, 1450);
    f.set(Gauge + 0x138, 1.25f);
    r = reader.read(f);
    CHECK(r.reading && r.reading->ap == 1200 && r.reading->strain == 1450 && r.reading->staggered());
    CHECK(std::string_view(vitals::text(r).data()).starts_with("ap=1200/8900 strain=1450 full=0 stagger=1.25 down=0"));
    // The order seen in AC TEST: nearly full, full (every hit already does more damage), the seconds, over.
    const auto acs = [&](int strain, int full, float seconds) {
        f.set(Gauge + 0x130, strain);
        f.set(Gauge + 0x1D8, uint8_t(full));
        f.set(Gauge + 0x138, seconds);
        const auto q = reader.read(f);
        return q.reading && q.reading->staggered();
    };
    CHECK(!acs(1423, 0, -0.016f) && acs(1459, 1, -0.016f) && acs(1623, 1, -0.016f) && acs(0, 0, 1.5f) && !acs(0, 0, -0.017f));
    CHECK(!acs(0, 1, 0.f));  // the mark without any strain is not a stagger
    acs(1450, 0, 1.25f);
    // Below zero is still "destroyed", and the cockpit never sees a negative AP.
    f.set(Data + 0x278, -30);
    f.set(Gauge + 0x138, -0.02f);
    r = reader.read(f);
    CHECK(r.reading && r.reading->down() && r.reading->ap == 0 && !r.reading->staggered());
    f.set(Data + 0x278, 8900);

    const auto refused = [&](vitals::Issue want) { const auto q = reader.read(f); return !q.reading && q.issue == want; };
    using enum vitals::Issue;
    f.set(Data, f.base() + 0x1234);
    CHECK(refused(data));
    f.set(Data, f.base() + vitals::rva::DataVtable);
    f.set(Data + 8, Chr2);  // someone else's module
    CHECK(refused(data));
    f.set(Data + 8, Chr);
    f.set(Gauge + 8, uintptr_t{0});
    CHECK(refused(gauge));
    f.set(Gauge + 8, Chr);
    f.set(Gauge, H);  // no vtable of the game
    CHECK(refused(gauge));
    f.set(Gauge, f.base() + vitals::rva::GaugeVtable);
    f.set(Mods + vitals::off::Mod_Gauge, uintptr_t{0});
    CHECK(refused(gauge));
    f.set(Mods + vitals::off::Mod_Gauge, Gauge);
    for (const auto& [ap, full] : {std::pair{9000, 8900}, {5, 0}, {5, -1}, {-9000, 8900}, {1, 2'000'000'000}}) {
        f.set(Data + 0x278, ap);
        f.set(Data + 0x27C, full);
        CHECK(refused(values));
    }
    f.set(Data + 0x278, 8900);
    f.set(Data + 0x27C, 8900);
    f.set(Gauge + 0x130, -5);
    CHECK(refused(values));
    f.set(Gauge + 0x130, 0);
    f.set(Gauge + 0x138, std::numeric_limits<float>::quiet_NaN());
    CHECK(refused(values));
    f.set(Gauge + 0x138, 0.f);
    f.set(Gauge + 0x1D8, uint8_t{2});  // not a flag
    CHECK(refused(values));
    f.set(Gauge + 0x1D8, uint8_t{0});
    CHECK(reader.read(f).reading.has_value());

    // The character is taken down at every possible point of the reading: never a crash,
    // and never numbers from a module that no longer belongs to it.
    for (int k = 0; k < 40; ++k) {
        Fake g;
        build(g);
        vitals::Reader fresh;
        CHECK(fresh.read(g).reading.has_value());  // the version check is over
        g.countdown = k;
        g.change = [&g] { g.set(Data + 8, Chr2); g.set(Data + 0x278, 77); };
        const auto q = fresh.read(g);
        CHECK(!q.reading || g.countdown >= 0 || q.reading->ap == 8900);
    }
    f.set(Wcm + mem::off::WCM_LocalPlayer, uintptr_t{0});
    CHECK(refused(player));
    CHECK(f.writes == 0);

    // Another version: refused once and for all.
    Fake other;
    build(other);
    other.set(other.base() + vitals::rva::StrainOf, uint8_t{0x90});
    vitals::Reader stranger;
    CHECK(stranger.read(other).issue == version);
    other.code(vitals::kSignatures[1]);
    CHECK(stranger.read(other).issue == version);
    return 0;
}

constexpr int64_t ms = 1'000'000, tick = 11 * ms;

// The cockpit of a solo mission: the feed into the real damage timeline.
struct Cockpit {
    vitals::Feed feed;
    CabinDamage damage;
    int64_t now{1000 * ms};
    CabinDamage::Output step(std::optional<vitals::Reading> r, bool shown = true, bool play = true) {
        now += tick;
        if (const auto c = feed.step({now, shown, play}, r)) damage.stage(vitals::frame<CabinDamage::Frame>(*c, now));
        return damage.present(now, true);
    }
    CabinDamage::Output run(int64_t time, std::optional<vitals::Reading> r, bool shown = true, bool play = true) {
        CabinDamage::Output o;
        for (const auto end = now + time; now < end;) o = step(r, shown, play);
        return o;
    }
};

int cockpit() {
    using vitals::Reading;
    const Reading full{Chr, 8900, 8900, 0, 0};
    const auto with = [&](int ap, float stagger = 0) { return Reading{Chr, ap, 8900, 0, stagger}; };
    Cockpit c;
    auto o = c.run(500 * ms, full);
    CHECK(o.lamps == 0 && !o.inhibit && !o.down && !o.event.radio.heavy);
    // The red instruments at 20 %, not before.
    CHECK(c.step(with(1781)).lamps == 0);
    CHECK(c.run(100 * ms, with(1780)).lamps == 1);
    CHECK(c.run(100 * ms, full).lamps == 0);  // repaired
    c.run(3100 * ms, full);                   // the burst of that big loss runs out
    // A small hit does nothing, 15 % at once is a surge for three seconds, a stagger while it lasts.
    CHECK(!c.step(with(8400)).event.radio.heavy);
    CHECK(c.step(with(7000)).event.radio.heavy);
    CHECK(c.run(2900 * ms, with(7000)).event.mode == CockpitSparks::Mode::Surge);
    CHECK(c.run(200 * ms, with(7000)).event.mode == CockpitSparks::Mode::Off);
    CHECK(c.run(200 * ms, with(7000, 1.f)).event.radio.staggered);
    CHECK(c.run(200 * ms, with(7000)).event.mode == CockpitSparks::Mode::Off);
    // One lost reading changes nothing, a longer gap is a normal cockpit. The input stays on.
    c.run(200 * ms, with(1000));
    CHECK(c.step({}).lamps == 1);
    o = c.run(300 * ms, {});
    CHECK(o.lamps == 0 && !o.inhibit);
    CHECK(c.run(100 * ms, with(1000)).lamps == 1);
    // Pause and loading: normal cockpit, input untouched.
    o = c.step(with(1000), false, false);
    CHECK(o.lamps == 0 && !o.inhibit);
    CHECK(c.run(100 * ms, with(1000)).lamps == 1);

    // Shot down: dark at once, the controls are gone too. It does not end by itself: nobody comes to help.
    o = c.step(with(0), true, false);
    CHECK(o.down && o.lamps == 2 && o.inhibit);
    CHECK(c.run(4900 * ms, with(0), true, false).lamps == 2);
    CHECK(c.step({}, true, false).lamps == 2);              // a lost reading does not flicker
    CHECK(c.run(1000 * ms, {}, true, false).lamps == 2);    // nor does a longer gap lift anybody up
    o = c.run(60000 * ms, with(0), true, false);            // behind MISSION FAILED, however long the pilot thinks
    CHECK(o.lamps == 2 && o.inhibit && o.down);
    // The load that follows ends it. While the next map is set up, the same AC still says 0: no second one.
    CHECK(c.run(100 * ms, with(0), false, false).lamps == 0);
    CHECK(c.run(100 * ms, with(0), true, false).lamps == 0);
    // Restarted in the same object, and shot down again.
    CHECK(c.run(200 * ms, full).lamps == 0);
    CHECK(c.step(with(0), true, false).lamps == 2);
    // The mission leaves the screen during the blackout: over, and it does not come back.
    o = c.step(with(0), false, false);
    CHECK(o.lamps == 0 && !o.inhibit);
    CHECK(c.run(100 * ms, with(0), true, false).lamps == 0);

    // A new AC that starts with AP 0 while its map is set up is not a shutdown.
    const Reading next{Chr2, 0, 8900, 0, 0};
    CHECK(c.run(300 * ms, next, true, true).lamps == 0);
    CHECK(c.run(300 * ms, Reading{Chr2, 8900, 8900, 0, 0}).lamps == 0);
    CHECK(c.step(next, true, false).lamps == 2);

    // In a co-op room the room's frame wins, whatever the order.
    for (const bool roomFirst : {false, true}) {
        CabinDamage d;
        vitals::Feed feed;
        const int64_t now = 5000 * ms;
        CHECK(!feed.step({now - tick, true, true}, full)->down);
        const auto solo = feed.step({now, true, false}, with(0));
        CHECK(solo && solo->down);
        CabinDamage::Frame room{now, 9, 9, CockpitSparks::Health{now, 9, 8000, 8900, false}, true, false};
        if (roomFirst) CHECK(d.stage(room, 42));
        CHECK(d.stage(vitals::frame<CabinDamage::Frame>(*solo, now)) == !roomFirst);
        if (!roomFirst) CHECK(d.stage(room, 42));
        const auto both = d.present(now, true, 42);
        CHECK(!both.down && !both.inhibit && both.lamps == 0);
    }
    return 0;
}

int scenes() {
    vitals::Result flying{vitals::Reading{Chr, 8900, 8900, 0, 0}, vitals::Issue::none, true};
    scene::Reading s;
    CHECK(!vitals::view(1, false, flying, s).shown);  // the scene is unknown
    s.known = true;
    const auto v = vitals::view(1, false, flying, s);
    CHECK(v.now == 1 && v.shown && v.play && !vitals::view(1, true, flying, s).shown);
    for (auto field : {&scene::Reading::cut, &scene::Reading::loading, &scene::Reading::paused}) {
        auto t = s;
        t.*field = true;
        CHECK(!vitals::view(1, false, flying, t).shown && !vitals::view(1, false, flying, t).play);
    }
    flying.control = false;
    CHECK(vitals::view(1, false, flying, s).shown && !vitals::view(1, false, flying, s).play);
    CHECK(!vitals::view(1, false, {{}, vitals::Issue::player}, s).shown);
    // A pause in the middle of a blackout changes nothing. A load ends it, and it does not come back.
    vitals::Feed feed;
    flying.control = true;
    int64_t t = ms;
    CHECK(feed.step(vitals::view(t, false, flying, s), flying.reading));
    flying.reading->ap = 0;
    auto c = feed.step(vitals::view(t += ms, false, flying, s), flying.reading);
    CHECK(c && c->down);
    for (const bool menu : {true, false}) {
        s.paused = menu;
        c = feed.step(vitals::view(t += ms, false, flying, s), flying.reading);
        CHECK(c && c->down);
    }
    s.loading = true;
    CHECK(!feed.step(vitals::view(t += ms, false, flying, s), flying.reading));
    s.loading = false;
    CHECK(!feed.step(vitals::view(t += ms, false, flying, s), flying.reading));
    // Another AC, and shot down again: an own shutdown. AP that comes back in the same AC ends it.
    flying.reading->ap = 8900;
    c = feed.step(vitals::view(t += ms, false, flying, s), flying.reading);
    CHECK(c && !c->down);
    flying.reading->ap = 0;
    c = feed.step(vitals::view(t += ms, false, flying, s), flying.reading);
    CHECK(c && c->down);
    flying.reading->ap = 4450;
    c = feed.step(vitals::view(t += ms, false, flying, s), flying.reading);
    CHECK(c && !c->down);
    return 0;
}
int rehearsals() {
    // The AC TEST of 2026-12-22 18:40: 8900 down to 5380. Three times the loss is red, then a shutdown.
    CHECK(!vitals::heavier({}, 3) && vitals::heavier(vitals::Reading{Chr, 8900, 8900}, 9)->ap == 8900);
    CHECK(vitals::heavier(vitals::Reading{Chr, 7918, 8900}, 1)->ap == 7918);
    CHECK(vitals::heavier(vitals::Reading{Chr, 7918, 8900}, 3)->ap == 5954);
    CHECK(vitals::heavier(vitals::Reading{Chr, 5625, 8900}, 3)->ap == 0);
    CHECK(vitals::heavier(vitals::Reading{Chr, 0, vitals::kMaxAp}, 9)->ap == 0);
    vitals::Rehearsal r;
    int64_t t = 0;
    const auto at = [&](int ap, bool shown = true) {
        return r.step({t += 20 * ms, shown, shown}, vitals::heavier(vitals::Reading{Chr, ap, 8900}, 3));
    };
    CHECK(!at(8900) && !at(7918) && !at(6528));  // 1784 of 8900 left: just above a fifth
    CHECK(at(6526) == 1 && !at(6400));
    CHECK(at(6000, false) == 0 && at(6000) == 1);  // a pause
    CHECK(at(5625) == 2 && !at(5400));
    for (int i = 0; i < 3000; ++i) CHECK(!at(5400));  // a minute behind MISSION FAILED: one line in the log
    CHECK(at(5400, false) == 0);                      // the load
    for (int i = 0; i < 300; ++i) CHECK(!at(5380));   // once per shutdown
    return 0;
}

int logging() {
    using vitals::Reading;
    vitals::Log log;
    const auto at = [](int ap, int strain, float stagger = 0) {
        return vitals::Result{Reading{Chr, ap, 8900, strain, stagger}, vitals::Issue::none};
    };
    uint64_t t = 1000;
    CHECK(log.due({{}, vitals::Issue::player}, t) && !log.due({{}, vitals::Issue::player}, t + 5000));
    CHECK(log.due(at(8900, 0), t += 10) && !log.due(at(8900, 0), t += 10));
    CHECK(!log.due(at(8800, 90), t += 10) && log.due(at(8700, 180), t += 600));
    CHECK(log.due(at(8700, 1500, 2.f), t += 10) && log.due(at(8700, 0), t += 10) && log.due(at(0, 0), t += 10));
    // A long fight uses up the lines for moving numbers, never the ones for events.
    unsigned moves = 0;
    for (int i = 0; i < 5000; ++i) moves += log.due(at(100, 1 + i), t += 600);
    CHECK(moves == vitals::Log::kMaxMoves);  // one was used above, the first here is an event (flying again)
    CHECK(log.due(at(0, 0), t += 10));
    return 0;
}
}  // namespace

int main() {
    if (memory() || cockpit() || scenes() || rehearsals() || logging()) return 1;
    std::puts("ac6_vitals ok");
}
