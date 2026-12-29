// The limits of every sound that the MOD asks the game's engine for (src/sound_gate.hpp), against a pretended engine whose sounds never
// end by themselves; the same through each of the players; and the line that says how loud it is (src/sound_level.hpp). Nothing is played.
//   sound_gate_test --look : what Windows says of its outputs now, and what asking costs
#include "ally_sound.hpp"
#include "cabin_spark_sound.hpp"
#include "finger_feel.hpp"
#include "hide_sound.hpp"
#include "master_volume.hpp"
#include "sound_level.hpp"
#include <cstdio>
#include <iostream>
#include <limits>
#include <map>
#include <string>
using namespace ac6;
using soundgate::Ask;
using soundgate::Gate;
using soundgate::Kind;
using soundgate::Told;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL sound_gate line " << __LINE__ << ": " #x "\n"; std::exit(1); } } while (0)

namespace fake {
struct Post { uint32_t event; uint64_t object; float gain; bool on; int fades; };
static std::vector<Post> posts;
static std::map<uint64_t, float> gains;
static std::vector<Told> lines;
static bool takesGain = true, takesPost = true;
static uint32_t post(uint32_t event, uint64_t object, uint32_t, void*, void*, uint32_t, void*, uint32_t) {
    if (!takesPost) return 0;
    posts.push_back({event, object, gains.contains(object) ? gains[object] : 1.f, true, 0});
    return uint32_t(posts.size());
}
static void stop(uint32_t p, int32_t ms, int) { CHECK(p >= 1 && p <= posts.size() && ms > 0 && ms < 2000); posts[p - 1].on = false; posts[p - 1].fades = ms; }
static uint32_t eventOf(uint32_t p) { return p && p <= posts.size() && posts[p - 1].on ? posts[p - 1].event : 0; }
static int gain(uint64_t o, uint64_t, float g) { if (!takesGain) return 2; gains[o] = g; return 1; }
static int listeners(uint64_t, uint64_t* id, uint32_t& n) { if (id) id[0] = 7; n = 1; return 1; }
static spark::Engine engine() {
    spark::Engine e;
    e.initialized = [] { return true; };
    e.registerObject = [](uint64_t, const char*) { return 1; };
    e.listeners = listeners; e.post = post; e.stop = stop; e.eventOf = eventOf;
    e.defaultListeners = [](uint64_t o) { gains.erase(o); return 1; };
    e.gain = gain;
    e.setPlace = [](uint64_t, const spark::Place&) { return 1; };
    e.ears = [](uint64_t, spark::Place& p) { p = {{0, 0, 1}, {0, 1, 0}, {0, 0, 0}}; return 1; };
    return e;
}
static int sounding() { int n = 0; for (const auto& p : posts) n += p.on; return n; }
static void clear() { posts.clear(); gains.clear(); lines.clear(); takesGain = takesPost = true; }
}  // namespace fake

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--look") {
        CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
        soundlevel::Meters m;
        LARGE_INTEGER a, b, c, f;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&a);
        const auto n = m.find(0);            // the sounds of Windows itself: they have a place on every output
        QueryPerformanceCounter(&b);
        soundlevel::Peak p;
        for (int i = 0; i < 1000; ++i) p = m.read();
        QueryPerformanceCounter(&c);
        std::printf("outputs %zu, looked for in %.1f ms, read in %.1f us; now %.4f\n", n, 1e3 * double(b.QuadPart - a.QuadPart) / double(f.QuadPart),
                    1e3 * double(c.QuadPart - b.QuadPart) / double(f.QuadPart), p.all);
        return 0;
    }
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const auto engine = fake::engine();
    soundgate::listener = [](const Told& t) { fake::lines.push_back(t); };

    // Each limit is the loudest that is asked for today, and no more than a hundredth above it.
    const auto fits = [](float limit, float asked) { return asked <= limit && limit <= asked * 1.02f; };
    CHECK(fits(soundgate::rule(Kind::Start).game, boot::kChoices[boot::kChosen - 1].gain));
    const float crack = std::pow(10.f, (-2.f - 3.f + 4.5f) / 20) * 1.3f;
    CHECK(fits(soundgate::rule(Kind::Spark).own, crack) && fits(soundgate::rule(Kind::Spark).game, std::min(boot::kMostGain, crack * spark::kSounds[size_t(spark::kFirst - 1)].gain)));
    CHECK(fits(soundgate::rule(Kind::Fall).own, 1) && fits(soundgate::rule(Kind::Fall).game, spark::kFall.gain));
    CHECK(fits(soundgate::rule(Kind::Switch).own, 1.25f * fingerfeel::mostLouder) && soundgate::rule(Kind::Wheel).own >= .35f * fingerfeel::mostLouder);
    CHECK(fits(soundgate::rule(Kind::Up).own, fingerfeel::upLoud) && !soundgate::rule(Kind::Switch).game && !soundgate::rule(Kind::Wheel).game && !soundgate::rule(Kind::Up).game);
    CHECK(fits(soundgate::rule(Kind::Friend).own, allysound::plan(true)[0].gain) && fits(soundgate::rule(Kind::Friend).game, allysound::plan(false)[0].gain));
    CHECK(fits(soundgate::rule(Kind::Parts).own, 1) && fits(soundgate::rule(Kind::Parts).game, hidesound::kSounds[0].gain));
    CHECK(soundgate::kTakes == boot::kMostGain);
    // And none of our own is as long as the time after which it is cut.
    for (const auto& [kind, from, to] : {std::tuple{Kind::Spark, int(ownsound::Spark), int(ownsound::SparkLast)}, {Kind::Fall, ownsound::Fall, ownsound::Fall},
                                         {Kind::Switch, ownsound::Click, ownsound::ClickLast}, {Kind::Friend, ownsound::Alarm, ownsound::Alarm}, {Kind::Parts, ownsound::Hide, ownsound::Hide}})
        for (int k = from; k <= to; ++k) CHECK(ownsound::kTakes[size_t(k)].ms * 3 / 2 < soundgate::rule(kind).longest);

    for (int k = 0; k < int(Kind::Count); ++k) for (const bool own : {true, false}) {
        const auto kind = Kind(k);
        const auto& r = soundgate::rule(kind);
        const float most = own ? r.own : r.game;
        // No number, nought, below, above what the engine takes: silent, and the engine has not even been told a loudness.
        for (const float g : {nan, inf, -inf, 0.f, -1.f, 16.01f, 1e9f, std::numeric_limits<float>::denorm_min() * 0}) {
            fake::clear();
            Gate gate;
            const auto t = gate.post(engine, Ask{kind, own, 5, 9, g}, 1000);
            CHECK(t.held() && t.what == Told::Broken && !t.playing && fake::posts.empty() && fake::gains.empty() && fake::lines.size() == 1);
        }
        if (!(most > 0)) { fake::clear(); Gate gate; CHECK(gate.post(engine, Ask{kind, own, 5, 9, .1f}, 1000).held() && fake::posts.empty()); continue; }
        // As it is asked for up to the limit, at the limit above it. One line for each, with what is really played.
        for (const float g : {.01f, most * .5f, most, std::min(16.f, most * 1.01f), 16.f}) {
            fake::clear();
            Gate gate;
            const auto t = gate.post(engine, Ask{kind, own, 5, 9, g, 100, 0, 3}, 1000);
            CHECK(t.what == Told::Started && t.playing == 1 && t.gain == std::min(g, most) && fake::posts.size() == 1 && fake::posts[0].gain == t.gain);
            CHECK(fake::lines.size() == 1 && fake::lines[0].gain == t.gain && fake::lines[0].ms == 100 && fake::lines[0].kind == kind && std::abs(t.decibels - 3 - 20 * std::log10(t.gain)) < .01f);
        }
        // The engine does not take the loudness: it would sound as loud as the last time.
        fake::clear();
        fake::takesGain = false;
        {Gate gate; CHECK(gate.post(engine, Ask{kind, own, 5, 9, most}, 1000).what == Told::Unset && fake::posts.empty());}
        fake::takesGain = true;
        {Gate gate; CHECK(gate.post(engine, Ask{kind, own, 5, 9, most}, 1000, false).what == Told::Unset && fake::posts.empty());}
        // One with every picture for ten seconds, and none of them ever ends: so many at once, so many in a second, each cut, few lines.
        fake::clear();
        {
            Gate gate;
            std::vector<uint64_t> begun;
            uint64_t t = 100'000;
            unsigned untold = 0;
            for (int i = 0; i < 900; ++i, t += 11) {
                gate.watch(engine, t);
                if (gate.post(engine, Ask{kind, own, 5, 9, most}, t).playing) begun.push_back(t);
                CHECK(fake::sounding() <= r.atOnce);
            }
            for (int i = 0; i < 900; ++i, t += 11) gate.watch(engine, t);
            CHECK(!fake::sounding() && !begun.empty());
            size_t cut = 0, held = 0, started = 0;
            for (const auto& l : fake::lines) { cut += l.what == Told::Cut; held += l.held(); started += l.what == Told::Started; untold += l.more; }
            CHECK(started == begun.size() && cut == begun.size() && held <= 11 && untold + held + begun.size() >= 900 - 95);
        }
        // One with every picture, and each has ended before the next: so many in a second, and no fewer.
        fake::clear();
        {
            Gate gate;
            int n = 0;
            for (int i = 0; i < 910; ++i) if (const auto t = gate.post(engine, Ask{kind, own, 5, 9, most}, 1000 + 11 * uint64_t(i)); t.playing) { ++n; fake::posts[t.playing - 1].on = false; }
            CHECK(n <= 11 * r.inASecond && n >= 9 * r.inASecond);
        }
        // Refused by the engine: said, and it takes nobody's place.
        fake::clear();
        fake::takesPost = false;
        {Gate gate; for (int i = 0; i < 50; ++i) CHECK(gate.post(engine, Ask{kind, own, 5, 9, most}, 1000 + 11 * i).what == Told::Refused); CHECK(fake::lines.size() == 1);
         fake::takesPost = true; CHECK(gate.post(engine, Ask{kind, own, 5, 9, most}, 2000).playing);}
        // One that goes on until it is stopped: the engine is told of its end at once. Not one picture comes after it.
        fake::clear();
        {Gate gate; CHECK(gate.post(engine, Ask{kind, own, 5, 9, most, 0, 1700}, 1000).playing && fake::posts[0].fades == 1700 && fake::lines[0].ms == 1700);}
        // Its player has stopped it: the next one has its place.
        fake::clear();
        {Gate gate; for (int i = 0; i < r.inASecond; ++i) { const auto t = gate.post(engine, Ask{kind, own, 5, 9, most}, 1000); CHECK(t.playing); gate.gone(t.playing); }}
        // The clock goes back: nothing is left over, nothing hangs.
        fake::clear();
        {Gate gate; CHECK(gate.post(engine, Ask{kind, own, 5, 9, most}, 900'000).playing && gate.post(engine, Ask{kind, own, 5, 9, most}, 1000).playing);}
    }

    // The strike has its own emitter. Neither an unseen cockpit nor the
    // shutdown switches consume a contact or share the limiter with it.
    for (bool own : {false, true}) {
        fake::clear();
        spark::Player p{engine};
        CHECK(!p.kickFrame(900, false, true, own).playing && fake::posts.empty());
        CHECK(!p.kickFrame(1000, true, false, own).playing && fake::posts.empty());
        const auto s = p.kickFrame(1050, true, true, own);
        CHECK(s.playing && s.way.y < 0 && s.way.z > .8f && fake::posts.size() == 1);
        CHECK(fake::lines.back().kind == Kind::Kick && fake::posts.back().event ==
              (own ? ownsound::id('e', ownsound::Fall) : spark::kFall.event));
        CHECK(!p.kickFrame(1110, true, false, own).playing && fake::posts.size() == 1);
        CHECK(!p.kickFrame(1120, true, true, own).playing && fake::posts.size() == 1);
        const spark::Head seated{{1,0,0}, {0,1,0}, {0,0,1}, {0,1,0}};
        p.frame(1130'000'000, true, seated);
        CHECK(p.fall(1140'000'000, seated, own).playing && fake::posts[1].object != fake::posts[0].object);
        fake::posts[0].on = false;
        CHECK(p.kickFrame(2200, true, true, own).playing && fake::posts.size() == 3);
        CHECK(!p.kickFrame(3900, false, false, own).playing && !fake::posts[2].on);
    }
    fake::clear();
    {
        auto refused = engine;
        refused.post = [](uint32_t e, uint64_t o, uint32_t, void*, void*, uint32_t, void*, uint32_t) {
            return e == spark::kFall.event ? fake::post(e, o, 0, nullptr, nullptr, 0, nullptr, 0) : 0u;
        };
        spark::Player p{refused};
        CHECK(p.kickFrame(1200, true, true, true).playing && fake::posts.size() == 1 && fake::posts[0].event == spark::kFall.event);
        refused.ears = [](uint64_t, spark::Place&) { return 0; };
        spark::Player absent{refused};
        CHECK(!absent.kickFrame(1300, true, true, false).playing && fake::posts.size() == 1);
    }
    std::puts("kick audio: position, independent limiter, game fallback and missing listener OK");

    // Through the players. A broken loudness under a finger, a click with every picture, and what a hand may do at once.
    const spark::Head head{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 1.05f, -.28f}};
    constexpr int64_t ms = 1'000'000;
    const spark::Vec at{-.4f, .52f, .36f};
    fake::clear();
    {
        spark::Player p{engine};
        p.frame(1000 * ms, true, head);
        for (const float g : {nan, inf, -1.f, 0.f, 99.f}) CHECK(p.click(1000 * ms, 0, at, head, 1, g).what == spark::Player::Said::Silent);
        CHECK(fake::posts.empty() && !p.click(1000 * ms, 0, at, head, 1, nan).lost);
        for (int i = 0; i < 900; ++i) for (int hand : {0, 1}) {
            p.frame((2000 + 11 * i) * ms, true, head);
            p.click((2000 + 11 * i) * ms, hand, at, head, 1, 5);
            CHECK(fake::sounding() <= 2);
        }
        CHECK(fake::posts.size() <= 11 * 16 && !fake::posts.empty());
        for (const auto& post : fake::posts) CHECK(post.gain <= 1.77f);
        // Eight different ones in two seconds, as when the lamps come on: none is lost.
        const auto before = fake::posts.size();
        for (int i = 0; i < 8; ++i) { p.frame((20'000 + 250 * i) * ms, true, head); CHECK(p.click((20'000 + 250 * i) * ms, i & 1, at, head, 1, .5f).playing); }
        CHECK(fake::posts.size() == before + 8);
    }
    // The sparks by the game's own number, which go on until they are stopped, and then no picture any more: all are told to end.
    fake::clear();
    {
        spark::Player p{engine};
        p.frame(1000 * ms, true, head);
        for (const int choice : {2, 6}) {
            const auto s = p.crack({1000 * ms, 1, 1, CockpitSparks::Mode::Surge, CockpitSparkMounts::sites[0], false, false, 0}, head, choice);
            CHECK(s.playing && fake::posts.back().gain <= 16 && fake::posts.back().fades > 0 && fake::posts.back().fades < 2000);
        }
        CHECK(!fake::sounding());
    }
    // The start sound with every picture; the parts put away with every picture; the friend's alarm in a hundred warnings.
    fake::clear();
    {
        boot::Player b{engine};
        hidesound::Player h{engine};
        allysound::Player a{engine};
        for (int i = 0; i < 900; ++i) {
            const uint64_t t = 5000 + 11 * uint64_t(i);
            b.play(t, boot::kChosen); b.watch(t);
            h.frame(t, unsigned(i), 1, true);
            a.frame(t, 1 + uint32_t(i / 9), true, allysound::plan(false));
            CHECK(fake::sounding() <= 1 + 2 + 3);
        }
        for (const auto& post : fake::posts) CHECK(post.gain <= 8);
        std::map<int, size_t> of;
        for (const auto& l : fake::lines) of[int(l.kind)] += l.what == Told::Started;
        CHECK(of[int(Kind::Start)] && of[int(Kind::Parts)] && of[int(Kind::Friend)] && of[int(Kind::Start)] + of[int(Kind::Parts)] + of[int(Kind::Friend)] == fake::posts.size());
    }
    soundgate::listener = nullptr;

    // The volume lever: a place that there is not is the usual volume, and the engine is never given anything but the three.
    {
        static std::vector<float> given;
        mastervolume::Output o{[](uint64_t, float v) { given.push_back(v); return 1; }, [] { return true; }};
        uint64_t t = 1000;
        for (const float want : {1.15f, nan, 40.f, -3.f, .85f, inf}) for (int i = 0; i < 60; ++i) o.frame(want, t += 11);
        CHECK(given.size() > 30 && o.gain() == 1);
        for (const float v : given) CHECK(v >= .85f && v <= 1.15f);
    }

    // The line of each second.
    {
        soundlevel::Seconds s;
        uint64_t t = 1000;
        int lines = 0, loud = 0;
        const auto run = [&](int n, soundlevel::Peak p) { std::optional<soundlevel::Line> last; for (int i = 0; i < n; ++i, t += 10) if (const auto l = s.add(p, t)) { ++lines; loud += l->loud; last = l; } return last; };
        CHECK(!run(500, {}) && !lines);                                  // nothing to read: no line
        const auto calm = run(2000, {.03f, .025f, true});
        CHECK(lines >= 19 && lines <= 20 && !loud && calm && calm->all == .03f && calm->game == .025f && calm->reads >= 99);
        CHECK(!run(200, {.1f, .1f, true})->loud);                        // three times as loud: a fight
        s.add({.9f, .03f, true}, t);                                     // a hundredth of a second that is thirty times as loud, not of the game
        const auto noise = run(101, {.03f, .025f, true});    // to the end of its second
        CHECK(noise && noise->loud && noise->all == .9f && noise->game == .03f && noise->before == .1f && loud == 1);
        const auto broken = run(250, {nan, -5, true});
        CHECK(broken && broken->game == 0 && broken->all == 0 && !broken->loud);
        t = 0;
        run(300, {.03f, .02f, true});
        CHECK(loud == 1);
        // Next to nothing before it: heard only when it can be heard.
        soundlevel::Seconds q;
        for (t = 0; t < 9000; t += 10) CHECK(!q.add({t > 5000 ? .015f : .0001f, 0, true}, t).value_or(soundlevel::Line{}).loud);
    }
    std::cout << "PASS sound gate: limits, broken numbers, no piles, ends without pictures, one line each, the level of each second\n";
}
