// src/ally_sound.hpp against a pretended sound engine: the alarm in time with the words, once for one warning, hushed with it.
#include "ally_sound.hpp"
#include <algorithm>
#include <iostream>
#include <vector>
using namespace ac6;
static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)

namespace fake {
struct Post { uint32_t event; uint64_t object; float gain; };
static std::vector<Post> posts;
static std::vector<uint64_t> objects;
static std::vector<uint32_t> stopped;
static bool awake = true, sounding = true;
static int answer = 1;
static float loud;
static bool initialized() { return awake; }
static int registerObject(uint64_t o, const char*) {
    if (answer == 1 && std::find(objects.begin(), objects.end(), o) == objects.end()) objects.push_back(o);
    return answer;
}
static int listeners(uint64_t, uint64_t*, uint32_t& n) { n = 1; return 1; }
static uint32_t post(uint32_t event, uint64_t object, uint32_t flags, void* callback, void*, uint32_t externals, void*, uint32_t) {
    CHECK(!flags && !callback && !externals);
    posts.push_back({event, object, loud});
    return uint32_t(100 + posts.size());
}
static void stop(uint32_t playing, int32_t fade, int curve) { CHECK(fade > 0 && curve == 4); stopped.push_back(playing); }
static uint32_t eventOf(uint32_t) { return sounding; }
static int defaultListeners(uint64_t) { loud = 1; return 1; }
static int gain(uint64_t, uint64_t listener, float g) { CHECK(listener == ~0ull); loud = g; return 1; }
static const boot::Engine engine{initialized, registerObject, listeners, post, stop, eventOf, defaultListeners, gain, nullptr};
}  // namespace fake

int main() {
    using Said = allysound::Player::Said;
    const std::vector<allysound::Cue> plan{{0, 11, 2.f}, {1200, 22, 1.f}, {2200, 22, 1.f}};
    for (const bool own : {true, false}) {  // with the words each time they come on: one alarm, always as loud, and nothing else
        const auto cues = allysound::plan(own);
        int alarms = 0;
        for (const auto& c : cues) CHECK(c.event == cues[0].event && c.gain == cues[0].gain && c.atMs == 1000 * alarms++);
        CHECK(alarms == 5 && cues[0].event == (own ? ownsound::id('e', ownsound::Alarm) : boot::number("play_f000000007")));
    }
    int last = 0;
    for (const auto& c : allysound::plan(true)) { CHECK(c.event && c.gain > 0 && c.gain <= boot::kMostGain && c.atMs >= last && c.atMs <= 4200); last = c.atMs; }  // .79 s each: the plate goes after five

    allysound::Player p(fake::engine);
    uint64_t t = 1000;
    const auto run = [&](int ms, uint32_t warning, bool stands) { for (int i = 0; i < ms; i += 11, t += 11) p.frame(t, warning, stands, plan); };
    run(3000, 0, false);
    CHECK(fake::posts.empty() && fake::objects.empty());
    // One warning: three sounds at their times, and never again while the same number stands.
    const uint64_t at = t;
    CHECK(p.frame(t, 1, true, plan).what == Said::Started && fake::posts.size() == 1);
    run(1190, 1, true);
    CHECK(fake::posts.size() == 1);
    run(33, 1, true);
    CHECK(fake::posts.size() == 2 && t - at >= 1200);
    run(3500, 1, true);
    CHECK(fake::posts.size() == 3 && fake::posts[0].event == 11 && fake::posts[1].event == 22 && fake::posts[0].gain == 2.f && fake::posts[2].gain == 1.f);
    CHECK(fake::posts[0].object != fake::posts[1].object && fake::posts[0].object >> 32 && fake::stopped.empty());
    fake::sounding = false;  // all of them have come to their end: told, one after another
    for (size_t i = 0; i < 3; ++i) {
        const auto end = p.frame(t, 1, true, plan);
        CHECK(end.what == Said::Ended && end.cue == i && end.event == plan[i].event && end.ms >= 2200 && end.ms < 5000);
    }
    CHECK(p.frame(t, 1, true, plan).what == Said::Nothing);
    run(200, 1, false);
    CHECK(fake::stopped.empty());
    fake::sounding = true;
    // Shot down, or out of the cabin, in the middle of it: quiet, and it does not come back with the picture.
    run(500, 2, true);
    CHECK(fake::posts.size() == 4);
    CHECK(p.frame(t, 2, false, plan).what == Said::Hushed && fake::stopped.size() == 1);
    run(3000, 2, true);
    CHECK(fake::posts.size() == 4 && fake::objects.size() == 3);
    // Others while the first still sounds, as when somebody pushes over and over: it goes on, nothing is cut or begun anew.
    run(1500, 3, true);
    CHECK(fake::posts.size() == 6);
    CHECK(p.frame(t, 4, true, plan).what == Said::Nothing && fake::stopped.size() == 1);
    run(1000, 5, true);
    CHECK(fake::posts.size() == 7 && fake::posts.back().event == 22 && fake::stopped.size() == 1);
    // All has been said: the next one begins from the start again.
    fake::sounding = false;
    run(100, 5, true);
    fake::sounding = true;
    CHECK(p.frame(t, 6, true, plan).what == Said::Started && fake::posts.size() == 8 && fake::posts.back().event == 11);
    // The game stood still for two seconds: the word that is long overdue is left out, the next one comes in time.
    t += 2000;
    CHECK(p.frame(t, 6, true, plan).what == Said::Late && fake::posts.size() == 8);
    run(400, 6, true);
    CHECK(fake::posts.size() == 9);
    // A warning that came while nothing could be heard is not made up for.
    run(300, 7, false);
    run(3000, 7, true);
    CHECK(fake::posts.size() == 9);
    // No engine, or a refusal: silent, without harm, and the next sound asks again.
    fake::awake = false;
    CHECK(p.frame(t, 8, true, plan).what == Said::NoEngine);
    fake::awake = true;
    fake::answer = 2;
    allysound::Player shy(fake::engine);
    CHECK(shy.frame(t, 7, true, plan).what == Said::Refused && fake::posts.size() == 9);
    fake::answer = 1;
    CHECK(shy.frame(t + 1200, 7, true, plan).what == Said::Started && fake::posts.size() == 10);
    allysound::Player none{boot::Engine{}};
    CHECK(none.frame(t, 1, true, plan).what == Said::NoEngine);
    CHECK(none.frame(t, 2, true, {}).what == Said::Nothing);
    std::cout << (failed ? "FAILED\n" : "PASS ally sound\n");
    return failed != 0;
}
