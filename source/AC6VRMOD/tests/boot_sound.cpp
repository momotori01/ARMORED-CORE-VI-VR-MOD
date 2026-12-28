// src/boot_sound.hpp against a pretended sound engine: one sound for one press, its end, the sample in the pause menu,
// and an engine that is not there.
#include "boot_sound.hpp"
#include "ignition.hpp"
#include <iostream>
#include <string>
#include <vector>
using namespace ac6;
static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)

namespace fake {
struct Post { uint32_t event; uint64_t object; };
static std::vector<Post> posts;
static std::vector<uint64_t> objects;
static std::vector<uint32_t> stopped;
static std::vector<std::string> order;  // what the engine was told, in turn
static int answer = 1;
static bool awake = true, sounding = true;
static bool initialized() { return awake; }
static int registerObject(uint64_t o, const char*) { if (objects.empty() || objects.back() != o) objects.push_back(o); return answer; }
static int listeners(uint64_t, uint64_t* out, uint32_t& n) { CHECK(!out); n = 1; return 1; }
static uint32_t post(uint32_t event, uint64_t object, uint32_t flags, void* callback, void*, uint32_t externals, void*, uint32_t) {
    CHECK(!flags && !callback && !externals);
    posts.push_back({event, object});
    order.push_back("post");
    return uint32_t(100 + posts.size());
}
static void stop(uint32_t playing, int32_t fade, int curve) { CHECK(fade > 0 && curve == 4); stopped.push_back(playing); }
static float loud = 0, pause = 0, volume = .5f;
static int defaultListeners(uint64_t o) { CHECK(o == objects.back()); loud = 1; order.push_back("listeners"); return 1; }
static int gain(uint64_t o, uint64_t listener, float g) { CHECK(o == objects.back() && listener == ~0ull); loud = g; order.push_back("gain"); return 1; }
static int parameter(uint32_t id, uint64_t object, uint32_t playing, float& value, int& scope) {
    CHECK(object == ~0ull && !playing && scope == 1);
    if (id == boot::kPause) value = pause;
    else value = volume;
    return 1;
}
static uint32_t eventOf(uint32_t playing) { return sounding && playing == 100 + posts.size() ? posts.back().event : 0; }
static const boot::Engine engine{initialized, registerObject, listeners, post, stop, eventOf, defaultListeners, gain, parameter};
}  // namespace fake

int main() {
    using Said = boot::Player::Said;
    // The numbers are those of the names, and the fifth is the one that the user picked.
    for (const auto& c : boot::kChoices) CHECK(c.event == boot::number(std::string("Play_") + c.name) && c.gain >= 1 && c.gain <= boot::kMostGain);
    // As the game's own mixer names them (its init bank).
    static_assert(boot::kVolumes[1] == 560139250u && boot::kPause == 1729537865u);
    static_assert(boot::kChosen == 5 && boot::kCount == 6);

    boot::Player one(fake::engine);
    CHECK(one.usable() && one.watch(10).what == Said::Nothing);
    CHECK(one.play(1000, 0).what == Said::Silent && fake::posts.empty() && fake::objects.empty());
    const auto first = one.play(2000, 1);
    CHECK(first.what == Said::Started && first.event == boot::kChoices[0].event && first.listeners == 1);
    CHECK((fake::order == std::vector<std::string>{"listeners", "gain", "post"}) && fake::loud == boot::kChoices[0].gain && first.gain == fake::loud);
    CHECK(first.volume == .125f);
    CHECK(fake::posts.size() == 1 && fake::objects.size() == 1 && fake::posts[0].object == fake::objects[0] && fake::objects[0] >> 32);
    CHECK(one.watch(3000).what == Said::Nothing);
    fake::sounding = false;
    const auto end = one.watch(4100);
    CHECK(end.what == Said::Ended && end.ms == 2100 && end.playing == first.playing);
    for (int t = 0; t < 2000; t += 11) CHECK(one.watch(4111 + t).what == Said::Nothing);
    CHECK(fake::posts.size() == 1 && fake::stopped.empty());
    // Going through the choices: the one before makes room, the object stays the same.
    fake::sounding = true;
    for (int c = 1; c < boot::kCount; ++c) CHECK(one.play(7000 + c * 100, c).event == boot::kChoices[size_t(c - 1)].event);
    CHECK(fake::stopped.size() == size_t(boot::kCount - 2) && fake::objects.size() == 1);
    CHECK(one.play(8000, 0).what == Said::Silent && fake::stopped.back() == 100 + fake::posts.size() && one.watch(8100).what == Said::Nothing);
    CHECK(one.play(9000, 1).what == Said::Started && one.watch(9000 + 20000).what == Said::Ended);  // an end that never comes
    CHECK(one.play(9000, 99).what == Said::Silent);

    // Not ready, no functions, or an object that is refused: silence, and the next press asks again.
    const auto posts = fake::posts.size();
    boot::Player early(fake::engine);
    fake::awake = false;
    CHECK(early.play(1, 1).what == Said::NoEngine);
    fake::awake = true;
    fake::answer = 2;
    CHECK(early.play(2, 1).what == Said::Refused && fake::posts.size() == posts);
    fake::answer = 1;
    CHECK(early.play(3, 1).what == Said::Started);
    // Without the three newer functions, or with a volume that cannot be read, it plays all the same.
    auto older = fake::engine;
    older.gain = nullptr;
    older.parameter = nullptr;
    boot::Player quiet(older);
    const auto plain = quiet.play(4, 5);
    CHECK(plain.what == Said::Started && plain.gain == 0 && plain.volume == -1 && !quiet.muffled());
    fake::volume = 7;
    CHECK(early.play(5, 5).volume == -1);
    fake::volume = 0;
    CHECK(early.play(6, 5).volume == 0);
    CHECK(!early.muffled());
    fake::pause = 1;
    CHECK(early.muffled());
    boot::Player none(boot::Engine::of(GetModuleHandleW(nullptr)));  // this program is not the game
    CHECK(!none.usable() && none.play(1, 1).what == Said::NoEngine && none.watch(2).what == Said::Nothing);

    // What counts as a start (ignition.hpp): not a mission that begins with power, and not the restart after a wreck.
    Ignition s;
    s.running();
    CHECK(s.powered && !s.started);
    s.reset();
    s.reboot();
    CHECK(s.powered && !s.started);
    std::cout << (failed ? "FAILED\n" : "PASS boot sound\n");
    return failed != 0;
}
