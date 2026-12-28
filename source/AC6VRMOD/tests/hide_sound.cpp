// src/hide_sound.hpp against a pretended sound engine: one sound for one noise over the parts; none for how it stands at the start.
#include "hide_sound.hpp"
#include <iostream>
#include <vector>
using namespace ac6;
#define CHECK(x) do{if(!(x)){std::cerr<<"hide_sound line "<<__LINE__<<"  " #x "\n";std::exit(1);}}while(0)
namespace fake {
struct Post { uint32_t event; uint64_t object; float gain; uint64_t at; };
static std::vector<Post> posts;
static bool awake = true, takes = true;
static uint32_t done;      // up to this one all have ended
static uint64_t clock;     // and each one after its half second, as the real ones do
static float loud;
static bool initialized() { return awake; }
static int registerObject(uint64_t, const char*) { return 1; }
static int listeners(uint64_t, uint64_t*, uint32_t& n) { n = 1; return 1; }
static uint32_t post(uint32_t event, uint64_t object, uint32_t flags, void* callback, void*, uint32_t externals, void*, uint32_t) {
    CHECK(!flags && !callback && !externals);
    if (!takes) return 0;
    posts.push_back({event, object, loud, clock});
    return uint32_t(posts.size());
}
static void stop(uint32_t, int32_t, int) { CHECK(!"it is never cut"); }
static uint32_t eventOf(uint32_t p) { return p > done && clock - posts[p - 1].at < 491; }
static int defaultListeners(uint64_t) { loud = 1; return 1; }
static int gain(uint64_t, uint64_t listener, float g) { CHECK(listener == ~0ull); loud = g; return 1; }
static const boot::Engine engine{initialized, registerObject, listeners, post, stop, eventOf, defaultListeners, gain, nullptr};
}  // namespace fake
int main() {
    using Said = hidesound::Player::Said;
    struct Player : hidesound::Player {
        using hidesound::Player::Player;
        Said frame(uint64_t t, unsigned serial, int choice, bool own) { fake::clock = t; return hidesound::Player::frame(t, serial, choice, own); }
    };
    const auto total = [] { return fake::posts.size(); };
    for (const unsigned start : {0u, 1u, 15u}) {     // as it was saved: silent
        Player p(fake::engine);
        for (uint64_t t = 0; t < 3000; t += 11) CHECK(p.frame(t, start, 1, true).what == Said::Nothing);
    }
    CHECK(!total());
    Player p(fake::engine);
    uint64_t t = 5000;
    p.frame(t, 0, 1, true);
    // Each new number: one sound, the same one.
    size_t n = 0;
    for (const unsigned part : {1u, 2u, 4u, 8u}) for (const unsigned to : {part, 0u}) {
        const auto s = p.frame(t += 400, to, 1, true);
        CHECK(s.what == Said::Started && total() == ++n && fake::posts.back().event == ownsound::id('e', ownsound::Hide) && fake::posts.back().gain == 1);
        for (int k = 0; k < 30; ++k) CHECK(p.frame(t += 11, to, 1, true).what == Said::Nothing);
        fake::done = uint32_t(total());
        const auto e = p.frame(t += 11, to, 1, true);
        CHECK(e.what == Said::Ended && e.event == s.event && e.ms > 300 && p.frame(t += 11, to, 1, true).what == Said::Nothing);
    }
    // Numbers that follow each other in the next few pictures: once.
    CHECK(p.frame(t += 400, 15, 1, true).what == Said::Started && total() == ++n);
    CHECK(p.frame(t += 400, 0, 1, true).what == Said::Started && total() == ++n);
    for (const unsigned to : {1u, 3u, 7u, 15u}) p.frame(t += (to == 1 ? 400 : 11), to, 1, true);
    CHECK(total() == ++n && fake::posts.back().object != fake::posts[n - 2].object);
    // Two noises a quarter second apart: two, and the first goes on.
    p.frame(t += 400, 14, 1, true); p.frame(t += 250, 12, 1, true);
    CHECK(total() == (n += 2));
    // A change in the picture in which the last one ends is not lost.
    fake::done = uint32_t(total());
    CHECK(p.frame(t += 400, 0, 1, true).what == Said::Started && total() == ++n);
    // Another one of the four, the game's numbers without the table, none, and an engine that says no.
    for (int choice = 1; choice <= int(hidesound::kSounds.size()); ++choice) for (const bool own : {true, false}) {
        CHECK(p.frame(t += 400, unsigned(choice * 2 + own), choice, own).event == (own ? ownsound::id('e', ownsound::Hide + choice - 1) : hidesound::kSounds[size_t(choice - 1)].event));
        CHECK(total() == ++n);
    }
    p.frame(t += 400, 0, 0, true); p.frame(t += 400, 1, 9, true);
    CHECK(total() == n);
    fake::takes = false;
    CHECK(p.frame(t += 400, 0, 1, true).what == Said::Refused);
    fake::awake = false;
    CHECK(p.frame(t += 400, 1, 1, true).what == Said::NoEngine && Player(boot::Engine{}).frame(1, 1, 1, true).what == Said::Nothing);
    CHECK(total() == n && hidesound::pick(L"", 0) == hidesound::kFirst && hidesound::pick(L"0", 1) == 0 && hidesound::pick(L"1", 1) == 1 && hidesound::pick(L"2", 1) == hidesound::kFirst && hidesound::pick(L"10", 2) == hidesound::kFirst);
    // As long as the noise, or near it, and out by the menu's bus: that one is heard in the pause. Only the one that was chosen.
    CHECK(hidesound::kSounds.size() == 1 && ownsound::Click == ownsound::Hide + 1 && std::string_view(hidesound::kSounds[0].name) == "f000002100");
    for (int k = 0; k < int(hidesound::kSounds.size()); ++k) {
        const auto& take = ownsound::kTakes[size_t(ownsound::Hide + k)];
        CHECK(take.ms >= 250 && take.ms <= 500 && take.bus == 2989657491u && !take.placed && take.decibels > 0 && take.decibels < 6);
    }
    std::cout << "PASS hide sound: once for a change, once for all together, silent at the start, never cut\n";
}
