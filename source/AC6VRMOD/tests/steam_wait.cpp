// tests/steam_wait.hpp: the headset of the tests lets a late program wait as SteamVR did in the headset check of 42p. No headset, no GPU, no clock.
#include "steam_wait.hpp"
#include <cstdlib>
#include <iterator>
#include <vector>
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
struct Frame { int cpu, gpu; };   // 0.1 ms
constexpr Frame game[]{
#include "steam_wait_game.inc"
};
constexpr int64_t ms = 1'000'000, period = 1'000'000'000 / 75;
struct Shape { double some{}, inside{}, again{}, whole{}; };   // tenths with a frame of two refreshes, pictures a second in them, the next one too, all
Shape play(const char* rule, int64_t more) {
    steamwait::Gate gate;
    gate.set(rule);
    CHECK(bool(gate));
    std::vector<int> pictures, late;
    int64_t in = 0, last = -1;
    for (const auto& f : game) {
        const auto t = gate.next(in, period, last);
        CHECK(t.slot > last && t.slot * period >= in - 300'000);
        const auto tenth = size_t(t.slot * period / (100 * ms));
        pictures.resize(tenth + 1);
        late.resize(tenth + 1);
        ++pictures[tenth];
        late[tenth] |= t.slot - last > 1;
        last = t.slot;
        in = t.slot * period + std::max(f.cpu * ms / 10, f.gpu * ms / 10 + 900'000) + more;   // 0.9 ms of SteamVR on the GPU
    }
    Shape s;
    int n = 0, held = 0, next = 0;
    for (size_t i = 1; i + 1 < late.size(); ++i) if (late[i]) { ++n; held += pictures[i]; next += late[i + 1]; }
    s.some = 100. * n / double(late.size());
    s.inside = 10. * held / n;
    s.again = 100. * next / n;
    s.whole = double(std::size(game)) / (double(last * period) / 1e9);
    std::printf("%s: %.0f %% of the tenths have a late frame, in them %.1f pictures a second, the next one too %.0f %%, as a whole %.1f\n", rule,
                s.some, s.inside, s.again, s.whole);
    return s;
}
int main() {
    steamwait::Gate g;
    for (const char* none : {"", "0", "1", "0:3", "3:0", "1:8x", "on"}) { g.set(none); CHECK(!g); }
    g.set("1:3");
    CHECK(g);
    int64_t last = -1;
    const auto ask = [&](double after) {      // so many periods after its last slot opened
        const auto t = g.next(int64_t((double(last) + after) * period), period, last);
        const auto step = t.slot - last;
        last = t.slot;
        return steamwait::Turn{step, t.period};
    };
    CHECK(ask(1).slot == 1 && ask(.7).slot == 1 && ask(1.01).slot == 1 && !g.half());    // in time, also by a hair
    auto t = ask(1.2);
    CHECK(t.slot == 2 && t.period == period && g.half());                                // late: the next one that is still to open
    for (int i = 0; i < 3; ++i) { t = ask(.8); CHECK(t.slot == 2 && t.period == 2 * period); }   // held, though in time
    CHECK(!g.half() && ask(.8).slot == 1);                                               // three in time
    CHECK(ask(3.5).slot == 4 && g.half());                                               // a hitch
    ask(.8); ask(.8); CHECK(ask(1.4).slot == 2 && g.half()); ask(.8); ask(.8); CHECK(g.half()); ask(.8); CHECK(!g.half());
    g.set("half");
    for (int i = 0; i < 50; ++i) { t = ask(.5); CHECK(t.slot == 2 && t.period == 2 * period); }
    g.reset();
    CHECK(g.half());
    // The headset: 40.0 pictures a second in the tenths with a late frame, the next one too in 89 %.
    for (const char* rule : {"1:8", "2:20"}) {
        const auto s = play(rule, 0);
        CHECK(s.inside > 38 && s.inside < 44 && s.again > 85 && s.again < 95);
    }
    std::puts("steam_wait OK");
}
