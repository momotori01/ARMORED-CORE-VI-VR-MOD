// src/xr_pace.hpp: when a pair is begun and which refresh it is for. No headset, no GPU, no clock.
#include "xr_pace.hpp"
#include "steam_wait.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
using namespace ac6::pace;
constexpr int64_t ms = 1'000'000;

struct Result { double repeated{}, latency{}, perSecond{}; };
// One pair: the game's CPU work, beside it the left eye on the GPU, after it the right eye and the copies.
Result drive(int64_t period, double cpu, double left, double right, double jitter, int pairs = 4000) {
    Clock clock;
    std::mt19937 rng(7);
    std::normal_distribution<double> noise;
    const auto some = [&](double x) { return int64_t(x * (1 + jitter * std::abs(noise(rng))) * ms); };
    std::vector<int64_t> done, meant, began;
    int64_t now = 0, gpu = 0;
    size_t told = 0;
    double latency = 0;
    for (int i = 0; i < pairs; ++i) {
        clock.refresh((now / period + 1) * period, period);
        while (told < done.size() && done[told] <= now) { clock.finished(done[told] - began[told]); ++told; }
        const auto s = clock.next(now);
        CHECK(s.at >= now && s.display % period == 0);
        CHECK(meant.empty() || s.display > meant.back());
        int64_t end = s.at + some(cpu);
        if (!done.empty()) end = std::max(end, done.back());   // its images must be back
        const auto l = std::max(std::max(s.at + int64_t(.3 * cpu * ms), gpu) + some(left), end);
        gpu = l + some(right);
        done.push_back(gpu);
        meant.push_back(s.display);
        began.push_back(s.at);
        latency += double(s.display - s.at) / ms / pairs;
        now = end;
    }
    size_t at = 0;
    int repeats = 0, all = 0;
    bool any = false;
    for (int64_t v = period; v <= now; v += period) {
        const auto before = at;
        while (at < done.size() && done[at] <= v - 3 * ms / 2 && due(meant[at], v, period)) ++at;
        if (v < 100 * period || !(any |= at > 0)) continue;
        ++all;
        repeats += at == before;
    }
    return {100. * repeats / all, latency, pairs / (double(now) / 1e9)};
}

// The real game's frames, one after the other, through both loops. The game copies a pair into its images at the end of its
// frame, when the GPU has given back the pair before; 10 ms of GPU work cannot run beside that one's.
struct Frame { int cpu, whole; };   // 0.1 ms
constexpr Frame game[]{
#include "xr_pace_game.inc"
};
Result replay(int64_t period, bool paced) {
    Clock clock;
    clock.refresh(period, period);
    int64_t target = period;
    const auto begin = [&](int64_t t) -> Clock::Start {
        if (paced) return clock.next(t);
        const auto at = std::max(t, target - period - 3 * ms);   // xrWaitFrame returns 3 ms before the refresh
        const auto display = std::max(target, (at + 3 * ms + period - 1) / period * period);
        target = display + period;
        return {at, display};
    };
    int64_t now = 0, gpu = 0, last = 0, first = 0;
    int all = 0;
    double latency = 0;
    for (const auto& f : game) {
        const auto s = begin(now);
        now = s.at + f.cpu * ms / 10;
        if (paced) now = std::max(now, gpu);
        gpu = std::max(s.at + f.whole * ms / 10, gpu + 10 * ms);
        if (paced) clock.finished(gpu - s.at);
        const auto ready = gpu + (paced ? Clock::guard : 3 * ms / 2);
        const auto shown = std::max(s.display, (ready + period - 1) / period * period);
        if (!first) first = shown;
        all += shown != last;
        last = shown;
        latency += double(shown - s.at) / ms / std::size(game);
    }
    const double refreshes = double((last - first) / period + 1);
    return {100 * (1 - all / refreshes), latency, all / (double(last - first) / 1e9)};
}

// Both loops on a headset that lets a late program wait as SteamVR does (steam_wait.hpp), with the frames of a fight. The pump's thread
// is the one the runtime sees; the game begins its pairs when Clock says so. `later`: the runtime's display times are so much later than
// the test headset's. `strict`: it wants its next frame asked for so much earlier, and says nothing about it.
struct Work { int cpu, gpu; };      // 0.1 ms
constexpr Work fight[]{
#include "steam_wait_game.inc"
};
struct Seen { double fresh{}, repeated{}, latency{}, half{}; int64_t told{}; };   // new pictures a second, % of the refreshes, ms, % of the waits
Seen headset(const char* rule, bool paced, int64_t later = 0, int64_t strict = 0) {
    constexpr int64_t period = 1'000'000'000 / 75, lead = 3 * ms, compositor = 3 * ms / 2;
    steamwait::Gate gate;
    gate.set(rule);
    const auto wait = [&](int64_t in, int64_t last) {
        if (gate) return gate.next(in + strict, period, last);
        return steamwait::Turn{std::max(last + 1, in / period), period};
    };
    const auto shownAt = [&](int64_t slot) { return slot * period + period + lead; };
    struct Pair { int64_t at{}, display{}, done{}; };
    std::vector<Pair> pairs;
    int64_t slot = -1, gpu = 0;
    Seen s;
    double waits = 0;
    int64_t newest = -1, fresh = 0;
    const auto draw = [&](int64_t at, int64_t display, const Work& w) {
        const int64_t before = pairs.empty() ? 0 : pairs.back().done, end = std::max(at + w.cpu * ms / 10, before);   // its images must be back
        gpu = std::max(at + w.cpu * ms * 3 / 100, gpu) + w.gpu * ms / 10 + 900'000;                                    // with SteamVR's 0.9 ms
        pairs.push_back({at, display, std::max(gpu, end)});
        return end;
    };
    const auto show = [&](int64_t pair, int64_t vsync) {
        if (pair <= newest) return;
        newest = pair;
        ++fresh;
        s.latency += double(vsync - pairs[size_t(pair)].at) / ms;
    };
    if (!paced) {
        int64_t in = 0;
        for (const auto& w : fight) {
            const auto t = wait(in, slot);
            slot = t.slot;
            ++waits;
            s.half += t.period > period;
            in = draw(std::max(in, slot * period), shownAt(slot), w);
            // the first refresh from its own on that finds it finished
            const auto ready = pairs.back().done + compositor;
            const auto own = shownAt(slot);
            show(int64_t(pairs.size()) - 1, ready <= own ? own : own + (ready - own + period - 1) / period * period);
        }
    } else {
        Clock clock;
        int64_t in = 0, ours = 0;
        size_t next = 0;
        const auto play = [&](int64_t until) {
            while (clock.known() && ours <= until && next < std::size(fight)) {
                const auto a = clock.next(ours);
                ours = draw(a.at, a.display, fight[next++]);
                clock.finished(pairs.back().done - a.at);
            }
        };
        while (next < std::size(fight)) {
            const auto t = wait(in, slot);
            slot = t.slot;
            ++waits;
            s.half += t.period > period;
            const auto woke = std::max(in, slot * period), display = shownAt(slot) + later;
            play(woke);
            clock.refresh(display, t.period);
            const auto until = clock.until(display, woke);
            clock.need(display - until);
            ours = std::max(ours, woke - period);
            play(until);
            int64_t pick = newest, end = until;
            for (int64_t i = newest + 1; i < int64_t(pairs.size()); ++i) {
                const auto& p = pairs[size_t(i)];
                if (p.done > until || !due(p.display, display, clock.period())) break;
                pick = i;
                end = std::max(woke, p.done);
            }
            show(pick, shownAt(slot));
            in = end + 100'000;
        }
        s.told = clock.period();
    }
    const auto refreshes = double(slot + 1);
    s.latency /= double(fresh);
    s.half *= 100 / waits;
    s.repeated = 100 * (1 - double(fresh) / refreshes);
    s.fresh = double(fresh) * 75 / refreshes;
    std::printf("%s%s%s, %s: %.1f new pictures a second, %.1f %% of the refreshes repeat, %.1f ms from the pose to its refresh, half rate %.0f %%\n",
                *rule ? rule : "a late frame starts at once", later ? ", display time meant 10 ms later" : "", strict ? ", asked for earlier" : "", paced ? "own thread" : "direct", s.fresh, s.repeated, s.latency, s.half);
    return s;
}

int main() {
    {   // on the headset's grid, one refresh after the other, not before it is needed
        Clock c;
        CHECK(!c.known());
        c.refresh(1000 * ms, 13 * ms);
        CHECK(c.known() && c.period() == 13 * ms);
        for (int i = 0; i < 60; ++i) c.finished(8 * ms);
        CHECK(c.usual() == 8 * ms && c.slow() == 8 * ms);
        const auto a = c.next(980 * ms);
        CHECK(a.display == 1000 * ms && a.at == 1000 * ms - 8 * ms - Clock::guard - Clock::margin);
        const auto b = c.next(980 * ms);
        CHECK(b.display == 1013 * ms);
        // the grid's answers may drift against the last one given out
        c.refresh(1013 * ms + 200'000, 13 * ms);
        CHECK(c.next(990 * ms).display == 1026 * ms + 200'000);
        // a stall: the next reachable refresh, no catching up
        const auto d = c.next(1500 * ms);
        CHECK(d.display >= 1500 * ms + 8 * ms + Clock::guard && d.display < 1500 * ms + 8 * ms + Clock::guard + 13 * ms && d.at >= 1500 * ms);
        // a loading hitch is not a pair's duration, one slow pair does not move the usual one
        c.finished(900 * ms);
        c.finished(30 * ms);
        CHECK(c.usual() == 8 * ms && c.slow() == 8 * ms);
        c.refresh(-5, 13 * ms);
        c.refresh(2000 * ms, 0);
        CHECK(c.period() == 13 * ms);
    }
    CHECK(due(100 * ms, 100 * ms, 13 * ms) && due(80 * ms, 100 * ms, 13 * ms) && !due(113 * ms, 100 * ms, 13 * ms));
    struct Case { double hz, cpu, left, right; double worst; };
    for (const auto& c : {Case{75, 5, 3, 3, 1}, Case{75, 8.8, 3.6, 3.2, 1}, Case{75, 10, 5, 5, 2}, Case{90, 7, 3.5, 3.5, 1},
                          Case{90, 8.8, 3.6, 3.2, 2}}) {
        const auto r = drive(int64_t(1e9 / c.hz), c.cpu, c.left, c.right, .08);
        std::printf("%.0f Hz cpu %.1f left %.1f right %.1f: repeated %.2f%%, pose to refresh %.1f ms, %.1f pairs/s\n", c.hz, c.cpu,
                    c.left, c.right, r.repeated, r.latency, r.perSecond);
        CHECK(r.repeated <= c.worst);
        CHECK(r.latency < c.cpu + c.right + 11);
    }
    // More than a refresh of CPU work: nothing helps but cheaper frames, and none may be thrown away by waiting.
    for (const auto& c : {Case{75, 13.6, 3, 2}, Case{90, 12, 2, 1}, Case{90, 13, 5, 4}}) {
        const auto r = drive(int64_t(1e9 / c.hz), c.cpu, c.left, c.right, .08);
        const double most = 1000 / (c.cpu * (1 + .08 * .798));
        std::printf("%.0f Hz cpu %.1f, too slow: repeated %.2f%%, %.1f pairs/s of %.1f\n", c.hz, c.cpu, r.repeated, r.perSecond, most);
        CHECK(r.perSecond > .97 * most);
    }
    {   // the direct loop of this model repeats what the test headset counted in that run: 9.8 %
        const auto now = replay(1'000'000'000 / 75, false), then = replay(1'000'000'000 / 75, true);
        std::printf("the game's frames at 75 Hz: direct %.1f%% repeated, %.1f ms; paced %.1f%%, %.1f ms\n", now.repeated, now.latency,
                    then.repeated, then.latency);
        CHECK(now.repeated > 8 && now.repeated < 12);
        CHECK(then.repeated < 2.5 && then.latency < 28);
        const auto fast = replay(1'000'000'000 / 90, true);
        std::printf("at 90 Hz: paced %.1f%%, %.1f ms\n", fast.repeated, fast.latency);
        CHECK(fast.repeated < 7);
    }
    {   // Twice the period for a moment is SteamVR's way with a late program, not the headset's rate; for good it is.
        Clock c;
        c.refresh(1000 * ms, 13 * ms);
        for (int i = 0; i < Clock::patience - 1; ++i) c.refresh((1026 + 26 * i) * ms, 26 * ms);
        CHECK(c.period() == 13 * ms);
        c.refresh(9000 * ms, 13 * ms);
        for (int i = 0; i < Clock::patience - 1; ++i) { c.refresh((9026 + 26 * i) * ms, 26 * ms); CHECK(c.period() == 13 * ms); }
        c.refresh(20'000 * ms, 26 * ms);
        CHECK(c.period() == 26 * ms);
        c.refresh(20'026 * ms, 26 * ms);
        CHECK(c.period() == 26 * ms);
        c.refresh(20'039 * ms, 13 * ms);
        CHECK(c.period() == 13 * ms);                   // back at once
        c.refresh(20'050 * ms, 11 * ms);
        CHECK(c.period() == 11 * ms);
        c.refresh(20'063 * ms, 13 * ms);
        CHECK(c.period() == 13 * ms);                   // 90 and 75 Hz are not twice one another
        // Half rate although it was asked in time: the frames are ended earlier, a millisecond at once and one more every 25 answers, up to
        // 2/5 of a period; a minute later as before. Asked too late, or in the first moment after a change of the loop: that says nothing.
        CHECK(c.until(100 * ms, 80 * ms) == 80 * ms + 13 * ms - Clock::back);
        for (int i = 0; i < 8; ++i) c.refresh((20'089 + 26 * i) * ms, 26 * ms);
        CHECK(c.until(100 * ms, 80 * ms) == 80 * ms + 13 * ms - Clock::back - 1 * ms);
        for (int i = 8; i < 60; ++i) c.refresh((20'089 + 26 * i) * ms, 26 * ms);
        CHECK(c.until(100 * ms, 80 * ms) == 80 * ms + 13 * ms - Clock::back - 3 * ms);
        for (int i = 60; i < Clock::patience - 1; ++i) c.refresh((20'089 + 26 * i) * ms, 26 * ms);
        CHECK(c.until(100 * ms, 80 * ms) == 80 * ms + 13 * ms - Clock::back - 13 * ms * 2 / 5);
        CHECK(c.until(85 * ms, 80 * ms) == 85 * ms - Clock::guard);
        for (int i = 0; i < 6000; ++i) c.refresh((24'000 + 13 * i) * ms, 13 * ms);
        CHECK(c.until(100 * ms, 80 * ms) == 80 * ms + 13 * ms - Clock::back);
        for (int i = 0; i < 60; ++i) c.refresh((102'000 + 26 * i) * ms, 26 * ms, false);
        CHECK(c.until(100 * ms, 80 * ms) == 80 * ms + 13 * ms - Clock::back);
        c.refresh(104'000 * ms, 13 * ms);
        c.begin();
        for (int i = 0; i < 39; ++i) c.refresh((104'026 + 26 * i) * ms, 26 * ms);
        CHECK(c.until(100 * ms, 80 * ms) == 80 * ms + 13 * ms - Clock::back);
        // needed earlier: at once; later again: slowly, never under `guard` nor over a period
        CHECK(c.ahead() == Clock::guard);
        c.need(9 * ms);
        CHECK(c.ahead() == 9 * ms);
        c.need(4 * ms);
        CHECK(c.ahead() < 9 * ms && c.ahead() > 8 * ms);
        c.need(80 * ms);
        CHECK(c.ahead() == 13 * ms);
        for (int i = 0; i < 400; ++i) c.need(0);
        CHECK(c.ahead() >= Clock::guard && c.ahead() < Clock::guard + ms / 10);
    }
    {   // A frame that takes nearly a refresh, 12.3 to 13.5 ms: the game does not run away from the headset, and has a pair for every refresh.
        constexpr int64_t p75 = 1'000'000'000 / 75;
        Clock c;
        int64_t t = p75, oldest = 0, before = 0;
        int skipped = 0;
        for (int i = 0; i < 6000; ++i) {
            c.refresh((t / p75 + 2) * p75, p75);
            const auto a = c.next(t);
            if (i > 100) { oldest = std::max(oldest, a.display - a.at); skipped += a.display - before > p75 * 3 / 2; }
            before = a.display;
            const int64_t took = 12'900'000 + (i * 7919 % 13 - 6) * 100'000;
            c.finished(took);
            t = a.at + took;
        }
        std::printf("  12.9 ms a frame: the oldest pose %.1f ms before its refresh, %d refreshes left out\n", double(oldest) / ms, skipped);
        CHECK(oldest < 30 * ms && skipped == 0);
    }
    {
        headset("", false);
        headset("", true);
        for (const char* rule : {"1:8", "2:20"}) {
            const auto direct = headset(rule, false), own = headset(rule, true), late = headset(rule, true, 10 * ms);
            CHECK(direct.half > 20);                    // the headset check: held at half rate again and again
            CHECK(own.half < 1 && late.half < 1);
            CHECK(own.fresh > direct.fresh + 5 && late.fresh > direct.fresh + 5);
            CHECK(own.latency < direct.latency + 14 && late.latency < direct.latency + 24);
            // A deadline 2 or 4 ms earlier than anybody said: found within a second, and kept.
            for (const int64_t strict : {2 * ms, 4 * ms}) {
                const auto found = headset(rule, true, 0, strict);
                CHECK(found.half < 6 && found.fresh > headset(rule, false, 0, strict).fresh + 5);
            }
        }
        // motion smoothing: 37.5 pictures a second are asked for, and that many come
        const auto smooth = headset("half", true);
        CHECK(smooth.told > 26 * ms && smooth.fresh > 36);
    }
    // Which loop a connection gets: the pump, unless AC6VR_PACED=0 was written, the layer of AC6VR_OFXR is there, or it did not work.
    static_assert(chosen(L"", false, false, false) && chosen(L"1", false, false, false) && !chosen(L"0", false, false, false));
    static_assert(!chosen(L"", true, false, false) && !chosen(L"", false, true, false) && !chosen(L"", false, false, true) && !chosen(L"1", false, false, true));
    std::puts("xr_pace OK");
}
