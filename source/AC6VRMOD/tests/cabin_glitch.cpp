// The picture noise of the monitor (cabin_glitch.hpp) through CabinDamage: same causes and same length as the sparks
// and the radio noise. No D3D, no game. With an argument: AP recording (t_ms, ap, max, staggered) in, level out.
#include "cabin_damage.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace ac6;
using Time = CabinDamage::Time;
using Mode = CockpitSparks::Mode;
constexpr Time ms = 1'000'000;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

struct Cabin {
    CabinDamage damage;
    Time now = 1000 * ms;
    CockpitSparks::Id room{};
    CabinGlitch::Value last{};
    static constexpr Time frame = 11'111'111;  // 90 Hz

    CabinDamage::Output step(int ap, bool stagger = false, bool active = true, bool down = false, bool known = true, int max = 8900) {
        now += frame;
        CabinDamage::Frame f{now, 3, 7, {}, active, down};
        if (known) f.health = VoiceDamage::Sample{now, 7, ap, max, stagger};
        CHECK(damage.stage(f, room));
        const auto o = damage.present(now, true, room);
        const auto& g = o.glitch;
        CHECK(std::isfinite(g.level) && g.level >= 0 && g.level <= 1);
        CHECK(g.seed >= last.seed && g.seed - last.seed <= 1);  // never set back, never skipped
        CHECK(g.level <= 0 || (g.since > 0 && g.since <= now));
        CHECK(!active || down || !known || (o.event.mode == Mode::Surge) == (o.event.radio.heavy || o.event.radio.staggered));
        CHECK(o.event.mode != Mode::Surge || g.level > 0 || last.level < 1e-3f);  // lasts as long as the sparks and the radio noise
        CHECK(o.event.mode == Mode::Surge || o.event.mode == Mode::LowAP || g.level == 0);
        const auto twice = damage.present(now, true, room).glitch;  // the other eye
        CHECK(twice.level == g.level && twice.since == g.since && twice.seed == g.seed);
        last = g;
        return o;
    }
};

static void heavy() {
    Cabin c;
    for (int i = 0; i < 90; ++i) CHECK(c.step(8900).glitch.level == 0);
    CHECK(c.step(8900 - 1334).glitch.level == 0);  // one point short of 15 %
    const int ap = 8900 - 1334 - 1335;
    auto o = c.step(ap);
    CHECK(o.event.radio.heavy && o.glitch.level == 1 && o.glitch.since == c.now);
    const unsigned seed = o.glitch.seed;
    const Time start = c.now;
    float before = 1;
    while (c.now + Cabin::frame - start < 2990 * ms) {
        o = c.step(ap);
        CHECK(o.glitch.level < before && o.glitch.level > 0 && o.glitch.seed == seed && o.glitch.since == start);
        before = o.glitch.level;
    }
    CHECK(before < .001f);
    for (int i = 0; i < 300; ++i) CHECK(c.step(ap).glitch.level == 0);
}

// Gunfire as recorded on 2026-12-22: 35 AP about seven times a second.
static void gunfire() {
    Cabin c;
    int ap = 8900;
    for (int i = 0; i < 400; ++i) CHECK(c.step(i % 13 ? ap : ap -= 35).glitch.level == 0);
    ap -= 1400;
    CHECK(c.step(ap).glitch.level == 1);
    const unsigned seed = c.last.seed;
    float before = 1;
    for (int i = 1; i <= 600; ++i) {  // 6.7 s under fire: settles to a low noise and never jumps
        const float level = c.step(i % 13 ? ap : ap -= 5).glitch.level;
        CHECK(level <= before + .04f && c.last.seed == seed);
        if (i > 270) CHECK(level > .2f && level <= .25f);
        before = level;
    }
    for (int i = 0; i < 270; ++i) c.step(ap);
    CHECK(c.last.level == 0);
}

static void stagger() {
    Cabin c;
    c.step(8000);
    CHECK(c.step(8000, true).glitch.level == 1);
    const unsigned seed = c.last.seed;
    for (int i = 0; i < 150; ++i) CHECK(c.step(8000, true).glitch.level >= .3f && c.last.seed == seed);
    CHECK(c.step(8000 - 1283, true).glitch.level > .95f && c.last.seed == seed + 1);  // the recorded direct hit
    for (int i = 0; i < 100; ++i) CHECK(c.step(8000 - 1283, true).glitch.level >= .3f && c.last.seed == seed + 1);
    for (int i = 0; i < 300; ++i) c.step(8000 - 1283);
    CHECK(c.last.level == 0);
    CHECK(c.step(6000, true).glitch.level == 1);  // without a hit counted before it
    CHECK(c.step(6000 - 1).glitch.level > 0);
}

static void lowAp() {
    Cabin c;
    c.step(1781);
    CHECK(c.step(1780).event.mode == Mode::LowAP && c.last.level == 0);
    unsigned seed = c.last.seed, count = 0;
    Time begin = 0, previous = 0;
    bool on = false;
    for (int i = 0; i < 90 * 120; ++i) {  // two minutes
        const auto g = c.step(1780).glitch;
        if (g.seed != seed) {
            CHECK(!on && g.level >= .15f && g.level <= .25f);
            begin = c.now;
            CHECK(!previous || (begin - previous >= 4000 * ms && begin - previous < 9020 * ms));
            previous = begin;
            seed = g.seed;
            ++count;
        }
        on = g.level > 0;
        CHECK(!on || (g.level <= .25f && c.now - begin < 200 * ms));
    }
    CHECK(count >= 13 && count <= 30);
    CHECK(c.step(1780 - 1335).glitch.level == 1);  // a heavy hit takes over
    c.step(1780 - 1335, false, false);
    CHECK(c.last.level == 0);
}

static void silent() {
    Cabin c;
    c.step(8900);
    CHECK(c.step(7000).glitch.level == 1);
    CHECK(c.step(7000, false, false).glitch.level == 0);  // paused, cut scene, loading
    for (int i = 0; i < 30; ++i) CHECK(c.step(7000).glitch.level == 0);  // does not come back
    CHECK(c.step(5000).glitch.level == 1);
    CHECK(c.step(5000, false, true, false, false).glitch.level == 0);  // values unknown
    c.step(5000);
    c.step(5000);
    CHECK(c.step(3000, true).glitch.level == 1);
    const auto o = c.step(0, false, true, true, false);  // shot down
    CHECK(o.lamps == 2 && o.glitch.level == 0);
    c.now += Cabin::frame;
    CHECK(c.damage.present(c.now, true).glitch.level == 0);  // nothing staged (End key, no player)
    const unsigned seed = c.last.seed;
    c.damage.reset();
    c.step(8900);
    CHECK(c.step(7000).glitch.level == 1 && c.last.seed == seed + 1);
}

// The room's path gives the same values as the solo path.
static void room() {
    Cabin solo, coop;
    coop.room = 77;
    int ap = 8900;
    for (int i = 0; i < 4500; ++i) {  // the last 1700 frames are low AP without hits
        if (i == 200 || i == 900) ap -= 1500;
        else if (i < 2800 && i % 40 == 0) ap -= 60;
        const bool stagger = i > 1200 && i < 1500;
        const auto a = solo.step(ap, stagger).glitch, b = coop.step(ap, stagger).glitch;
        CHECK(a.level == b.level && a.since == b.since && a.seed == b.seed);
    }
    CHECK(solo.last.seed >= 4);
}

static int replay(const char* in, const char* out) {
    std::FILE* f = nullptr;
    std::FILE* g = nullptr;
    CHECK(!fopen_s(&f, in, "r") && !fopen_s(&g, out, "w"));
    CabinDamage damage;
    double t = 0;
    int ap = 0, max = 0, staggered = 0;
    std::fprintf(g, "t_ms\tap\tlevel\tseed\theavy\tstaggered\tred\n");
    while (std::fscanf(f, "%lf %d %d %d", &t, &ap, &max, &staggered) == 4) {
        const Time now = Time(t * 1e6);
        CabinDamage::Frame frame{now, 3, 7, VoiceDamage::Sample{now, 7, ap, max, staggered != 0}, true, ap <= 0};
        if (!damage.stage(frame)) continue;
        const auto o = damage.present(now, true);
        std::fprintf(g, "%.1f\t%d\t%.4f\t%u\t%d\t%d\t%d\n", t, ap, o.glitch.level, o.glitch.seed, o.event.radio.heavy, o.event.radio.staggered, o.event.red);
    }
    std::fclose(f);
    std::fclose(g);
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 3) return replay(argv[1], argv[2]);
    heavy();
    gunfire();
    stagger();
    lowAp();
    silent();
    room();
    std::puts("cabin_glitch ok");
}
