// CPU only. The game's slow motion: read, told, and ended when friends are in the mission.
#include "slow_motion.hpp"
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ac6;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

namespace {
struct Fake : mem::Memory {
    mutable std::map<uintptr_t, std::vector<unsigned char>> blocks;
    mutable int writes{};
    bool deaf{};
    unsigned char* at(uintptr_t a, size_t n) const {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return nullptr;
        --it;
        return a + n > it->first + it->second.size() ? nullptr : it->second.data() + (a - it->first);
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        const auto p = at(a, n);
        if (p) std::memcpy(out, p, n);
        return p != nullptr;
    }
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override {
        ++writes;
        const auto p = deaf ? nullptr : at(a, n);
        if (p) std::memcpy(p, in, n);
        return p != nullptr;
    }
    uintptr_t base() const noexcept override { return 0x140000000ull; }
    template<class T> void set(uintptr_t a, T v) { std::memcpy(at(a, sizeof v), &v, sizeof v); }
    template<class T> T get(uintptr_t a) const { T v; std::memcpy(&v, at(a, sizeof v), sizeof v); return v; }
};
constexpr uintptr_t heap = 0x7ff4f0000000ull;
struct Game : Fake {
    Game() {
        blocks[base() + slow::rva::Clock].assign(8, 0);
        blocks[heap].assign(0x300, 0);
        set(base() + slow::rva::Clock, heap);
        set(heap, base() + slow::rva::ClockVtable);
        set(heap + slow::off::Factor, 1.f);
    }
    void ask(float factor, float seconds) {
        set(heap + slow::off::Factor, factor);
        set(heap + slow::off::Left, seconds);
    }
    // One frame of the game's own update (exe+0x175FB8F), as slow_poke.py's stand-in does it.
    void frame(float dt = .0111f) {
        auto left = get<float>(heap + slow::off::Left);
        if (left > 0) left -= dt;
        else set(heap + slow::off::Factor, 1.f);
        set(heap + slow::off::Left, left < 0 ? 0.f : left);
    }
};
using Event = slow::Watch::Event;

void alone() {
    Game g;
    slow::Watch w;
    int began{}, over{}, slowFrames{};
    for (int i = 0; i < 300; ++i) {
        if (i == 50) g.ask(.2f, .5f);
        const auto s = w.step(g, false, false);
        began += s.event == Event::began;
        over += s.event == Event::over;
        slowFrames += s.clock.slow();
        REQUIRE(s.event != Event::ended);
        g.frame();
    }
    REQUIRE(began == 1 && over == 1 && slowFrames > 40 && slowFrames < 50 && g.writes == 0);
}
void together() {
    Game g;
    slow::Watch w;
    int ended{}, slowFrames{};
    const auto run = [&](int frames, bool friends, bool garage) {
        for (int i = 0; i < frames; ++i) {
            ended += w.step(g, friends, garage).event == Event::ended;
            g.frame();
            slowFrames += slow::clock(g)->slow();
        }
    };
    run(50, true, false);
    REQUIRE(ended == 0 && g.writes == 0);
    // The script's four steps, one after the other.
    for (const auto& [factor, seconds] : {std::pair{.2f, .5f}, {.3f, .3f}, {.5f, .2f}, {.8f, .1f}}) {
        g.ask(factor, seconds);
        run(20, true, false);
        REQUIRE(g.get<float>(heap + slow::off::Factor) == 1 && g.get<float>(heap + slow::off::Left) == 0);
    }
    REQUIRE(ended == 4 && slowFrames == 0);
    // The friend's link drops: still no slow motion. Back in the garage, and alone again: the game's own.
    g.ask(.2f, .5f);
    run(5, false, false);
    REQUIRE(ended == 5 && w.together());
    run(5, false, true);
    REQUIRE(!w.together());
    g.ask(.2f, .5f);
    run(5, false, false);
    REQUIRE(ended == 5 && slowFrames == 5);
    // Joined in the middle of it.
    run(1, true, false);
    REQUIRE(ended == 6 && !slow::clock(g)->slow());
}
// The other way: an animation asks in every frame, the clock takes it and forgets it.
void animation() {
    constexpr auto at = heap + slow::off::Asked;
    for (const bool friends : {false, true}) {
        Game g;
        g.set(at, 1.f);
        slow::Motion w;
        int began{}, over{}, ended{};
        float slowest = 1, told = 1;
        uint64_t ms = 1000;
        for (int i = 0; i < 400; ++i, ms += 11) {
            slowest = std::min(slowest, g.get<float>(at));  // the clock goes on ...
            g.set(at, 1.f);
            if (i >= 50 && i < 250) g.set(at, i < 80 ? .08f : .08f + .92f*float(i - 80)/170);  // ... the character asks ...
            const auto s = w.step(g, ms, friends);          // ... and the camera is written
            began += s.event == slow::Event::began;
            ended += s.event == slow::Event::ended;
            if (s.event == slow::Event::over) ++over, told = s.factor;
        }
        REQUIRE(over == 1 && told == .08f && began + ended == 1 && (ended == 1) == friends);
        REQUIRE(friends ? slowest == 1 && g.writes == 200 : slowest == .08f && g.writes == 0);
    }
    // A clock that is none, and values that are none of its business.
    for (const float v : {1.f, 2.f, -1.f, NAN}) {
        Game g;
        g.set(at, v);
        REQUIRE(slow::Motion{}.step(g, 1000, true).event == slow::Event::none && g.writes == 0);
    }
    Game g;
    g.set(at, .1f);
    g.set(heap, uintptr_t{0x1234});
    REQUIRE(slow::Motion{}.step(g, 1000, true).event == slow::Event::none && g.writes == 0);
}
void odd() {
    const auto none = [](auto&& damage) {
        Game g;
        g.ask(.2f, .5f);
        damage(g);
        slow::Watch w;
        const auto s = w.step(g, true, false);
        return !slow::clock(g) && s.event == Event::none && g.writes == 0;
    };
    REQUIRE(none([](Game& g) { g.set(g.base() + slow::rva::Clock, uintptr_t{0}); }));
    REQUIRE(none([](Game& g) { g.set(g.base() + slow::rva::Clock, uintptr_t{0x7ff000000000}); }));
    REQUIRE(none([](Game& g) { g.set(heap, uintptr_t{0x1234}); }));
    REQUIRE(none([](Game& g) { g.ask(0.f, .5f); }));
    REQUIRE(none([](Game& g) { g.ask(-1.f, .5f); }));
    REQUIRE(none([](Game& g) { g.ask(NAN, .5f); }));
    REQUIRE(none([](Game& g) { g.ask(.2f, 1e9f); }));
    // A write that does not go through is no "ended", and is tried again.
    Game g;
    g.ask(.2f, .5f);
    g.deaf = true;
    slow::Watch w;
    REQUIRE(w.step(g, true, false).event == Event::none && w.step(g, true, false).event == Event::none && g.writes == 4);
    // A faster clock is not this one's business.
    Game quick;
    quick.ask(2.f, .5f);
    REQUIRE(slow::Watch{}.step(quick, true, false).event == Event::none && quick.writes == 0);
}
}  // namespace

int main() {
    try {
        alone();
        together();
        animation();
        odd();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "slow_motion failure: %s\n", e.what());
        return 1;
    }
    std::puts("slow_motion ok");
    return 0;
}
