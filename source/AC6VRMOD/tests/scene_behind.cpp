// The world behind a menu (src/scene_behind.hpp): the blur is left out in the cockpit only, for as long as the menu stands; and the seat stands still with the
// world, with everything that was under way in it going on afterwards as if there had been no menu.
// 155: 42n did it with a change in the game's code. The game puts its code back at some moment, and from then on every menu took the world away. The game here
// runs its own code, never changed, on its own memory; "Hook" is what 42n did, and has to fail in the runs in which it did.
#include "scene_behind.hpp"
#include "hook_watch.hpp"
#include "pitch_lock.hpp"
#include "camera_filter.hpp"
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::printf("scene_behind line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
float apart(Vec a, Vec b) { const auto d = minus(a, b); return std::sqrt(dot(d, d)); }
Camera at(Vec p) { return {{1,0,0},{0,1,0},{0,0,1},p}; }

// The game's memory: only what was put there can be read or written.
struct Fake final : mem::Memory {
    mutable std::map<uintptr_t, uint8_t> bytes;
    mutable unsigned writes{};
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        for (size_t i = 0; i < n; ++i) { const auto b = bytes.find(a + i); if (b == bytes.end()) return false; static_cast<uint8_t*>(out)[i] = b->second; }
        return true;
    }
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override {
        ++writes;
        for (size_t i = 0; i < n; ++i) { const auto b = bytes.find(a + i); if (b == bytes.end()) return false; b->second = static_cast<const uint8_t*>(in)[i]; }
        return true;
    }
    uintptr_t base() const noexcept override { return 0x140000000; }
    template<class T> void set(uintptr_t a, T v) { uint8_t b[sizeof(T)]; std::memcpy(b, &v, sizeof(T)); for (size_t i = 0; i < sizeof(T); ++i) bytes[a + i] = b[i]; }
    template<class T> T get(uintptr_t a) const { T v{}; if (!read(a, &v, sizeof(T))) std::puts("not there"); return v; }
};
constexpr uintptr_t kSteps = 0x7FF46EA00000, kMap = kSteps + 0x90000;
constexpr uintptr_t way(size_t i) { return kSteps + i*0x10000; }

// The game: 0x141277520 as it is in the exe, from the two answers of CSMenuMan to "the world is drawn".
struct Game {
    Fake m;
    unsigned lost{}, soft{}, drawn{};   // updates without the world, with a blurred one, all with it
    bool changed{true};                 // 42n's change in the code is in it (Hook only)
    Game() {
        m.set<uint64_t>(m.base() + worldends::kMain, way(0));
        const size_t n = std::size(worldends::kWay);
        for (size_t i = 0; i < n; ++i) {
            m.set<uint64_t>(way(i), m.base() + worldends::kWay[i].table);
            m.set<uint64_t>(way(i) + worldends::kWay[i].next, i + 1 < n ? way(i + 1) : kMap);
        }
        m.set<uint64_t>(kMap, m.base() + worldends::kMapTable); state(17, 17);
        m.set<float>(kMap + 0x2BC, 0); m.set<uint16_t>(kMap + 0x160, 0);
    }
    void state(int now, int next) { m.set<int32_t>(kMap + 0x48, now); m.set<int32_t>(kMap + 0x4C, next); }
    [[nodiscard]] float blur() const { return m.get<float>(kMap + 0x2BC); }
    void update(bool stops, bool blurs, float seconds) {
        m.set<uint8_t>(kMap + 0x161, stops);
        float v = blur();
        v = blurs ? v + seconds/.4f : v - seconds/.11f;
        v = 0 > v ? 0.f : v <= .9999f ? v : 1.f;
        m.set<float>(kMap + 0x2BC, v);
        v >= .9999f ? ++lost : ++drawn;
        soft += v > 0 && v < .9999f;
    }
};
// 42n: the answer about the blur is changed in the code, for as long as the change is there.
struct Hook { void picture(Game&, uint64_t, behind::View) {} bool answer(const Game& g, bool blurs) const { return blurs && !g.changed; } };
struct Now { behind::Outside outside; void picture(Game& g, uint64_t now, behind::View v) { (void)outside.picture(g.m, now, v); } bool answer(const Game&, bool blurs) const { return blurs; } };

// The runs of 2026-12-25 with 42n: when menus were opened (seconds since the start, each for 6 s), and the last moment at which the change may have gone.
struct Run { const char* name; std::vector<int> menus; int gone; unsigned left; };   // left: menus after it
const Run kRuns[]{
    {"HMD 08:25", {374, 783, 1014, 1140, 1320, 2075, 2198}, 1130, 4},
    {"fit-body-3 06:38", {114, 194, 279}, 100, 3},
    {"markers-hitch-1 05:54", {146}, 140, 1},
    {"bodycam-behind-3 06:06", {88, 104, 111, 118, 129}, 0, 0},
};
template<class How> unsigned without(const Run& run, bool pictureFirst) {
    Game g; How how; unsigned bad = 0; uint64_t now = 100000;
    for (const int opens : run.menus) {
        const auto lost = g.lost, soft = g.soft;
        for (int i = -75; i < 8*75; ++i) {                              // from a second before it to two seconds after it
            now += 13; const float t = float(opens) + float(i)/75; const bool menu = i >= 0 && i < 6*75;
            g.changed = !run.gone || t < float(run.gone);
            if (pictureFirst) how.picture(g, now, behind::View::cockpit);
            g.update(menu, how.answer(g, menu), 1.f/75);
            if (!pictureFirst) how.picture(g, now, behind::View::cockpit);
        }
        bad += g.lost != lost || g.soft != soft;
    }
    return bad;
}
}
int main() {
    using behind::Event; using behind::View;
    for (const auto& run : kRuns) for (const bool first : {false, true}) {
        const auto before = without<Hook>(run, first), now = without<Now>(run, first);
        if (first) std::printf("%s: %u of %zu menus took the world away in 42n, %u now\n", run.name, before, run.menus.size(), now);
        CHECK(before == run.left && now == 0);
    }
    // One menu, and what is told of it; the number is only written where it belongs, and the game itself makes nothing of it but 0.
    {
        Game g; behind::Outside o; uint64_t now = 5000;
        g.update(false, false, .013f); CHECK(o.picture(g.m, now += 13, View::cockpit) == Event::none && o.held() && g.blur() == behind::kNone && !o.stands(g.m));
        g.update(true, true, .013f); CHECK(g.blur() == 0 && o.stands(g.m) && o.picture(g.m, now += 13, View::cockpit) == Event::opened && o.menus == 1 && !o.blurred);
        g.update(true, true, .013f); CHECK(o.picture(g.m, now += 13, View::cockpit) == Event::none);
        g.update(false, false, .013f); CHECK(!o.stands(g.m) && o.picture(g.m, now += 13, View::cockpit) == Event::closed && !o.blurred && o.menus == 1 && g.lost + g.soft == 0);
        // With friends the menu stops nothing: the seat goes on, and so does the picture.
        for (int i = 0; i < 400; ++i) { g.update(false, true, .013f); CHECK(!o.stands(g.m)); (void)o.picture(g.m, now += 13, View::cockpit); }
        CHECK(g.lost + g.soft == 0 && o.menus == 1);
    }
    // A minute of a menu over the cockpit: never any blur, the world drawn in every update, also with a frame of three seconds in the middle and right as it opens.
    for (const int slow : {-1, 0, 1, 2000}) {
        Game g; behind::Outside o; uint64_t now = 100000;
        const auto frame = [&](bool menu, uint64_t ms) { now += ms; g.update(menu, menu, float(ms)/1000); (void)o.picture(g.m, now, View::cockpit); };
        for (int i = 0; i < 100; ++i) frame(false, 16);
        for (int i = 0; i < 3750; ++i) frame(true, i == slow ? 3000 : 16);
        frame(false, 16); frame(true, 16); CHECK(!g.lost && !g.soft && !o.blurred && o.menus == 2);
    }
    // The headset gives no picture for a while (it is taken off, or a slow moment) with the menu open: the world stays. A picture without the write in between
    // costs a few hundredths of blur in that one update and is told of.
    {
        Game g; behind::Outside o; uint64_t now = 100000;
        for (int i = 0; i < 50; ++i) { g.update(i > 20, i > 20, .016f); (void)o.picture(g.m, now += 16, View::cockpit); }
        for (int i = 0; i < 2000; ++i) { g.update(true, true, .016f); (void)o.picture(g.m, now += 16, View::other); }
        CHECK(!g.lost && !g.soft && o.held() && !o.blurred);
        g.update(true, true, .016f); g.update(true, true, .016f); (void)o.picture(g.m, now += 16, View::cockpit);
        CHECK(!g.lost && g.soft == 1 && o.blurred == 1 && o.most > .03f && o.most < .05f);
        g.update(false, false, .016f); (void)o.picture(g.m, now += 16, View::cockpit); g.update(true, true, .016f);
        CHECK(o.picture(g.m, now += 16, View::cockpit) == Event::opened && !o.blurred && !o.most);     // the next menu is counted anew
    }
    // Without the cockpit: as the game has it, for good, and nothing is written. Nor long after the last picture from it (the garage), nor when it is switched off.
    for (const int how : {0, 1, 2}) {
        Game g; behind::Outside o; uint64_t now = 100000; o.on = how != 2;
        if (how == 1) { (void)o.picture(g.m, now, View::cockpit); g.update(false, false, .016f); now += 5000; }
        g.m.writes = 0;
        for (int i = 0; i < 100; ++i) { g.update(true, true, .016f); (void)o.picture(g.m, now += 16, how == 0 ? View::game : how == 1 ? View::other : View::cockpit); }
        CHECK(!g.m.writes && !o.held() && g.lost > 70 && o.menus == unsigned(how != 2) && o.stands(g.m) == (how != 2));
    }
    // The cockpit is left behind the menu, for the normal view on a monitor, and comes back: the blur of the game, and none again at once.
    {
        Game g; behind::Outside o; uint64_t now = 100000;
        const auto frame = [&](bool menu, View v) { g.update(menu, menu, .016f); (void)o.picture(g.m, now += 16, v); };
        for (int i = 0; i < 100; ++i) frame(i > 50, View::cockpit);
        for (int i = 0; i < 11; ++i) frame(true, View::game); CHECK(g.blur() > .3f && !g.lost);
        for (int i = 0; i < 50; ++i) frame(true, View::game); CHECK(g.lost > 20);
        const auto lost = g.lost, soft = g.soft; for (int i = 0; i < 60; ++i) frame(true, View::cockpit); CHECK(g.lost == lost + 1 && g.soft == soft);
    }
    // Only in the step that runs the map, and only while the map is in play: loading, its end, another table, a way that is broken, none at all.
    for (int how = 0; how < 8; ++how) {
        Game g; behind::Outside o; g.update(true, true, .016f);
        if (how == 0) g.state(12, 13);
        if (how == 1) g.state(17, 18);
        if (how == 2) g.state(18, 19);
        if (how == 3) g.m.set<uint64_t>(kMap, g.m.base() + 0x1234560);
        if (how == 4) g.m.set<uint64_t>(way(4) + worldends::kWay[4].next, 0);
        if (how == 5) g.m.set<uint64_t>(way(2), 0);
        if (how == 6) g.m.set<uint64_t>(g.m.base() + worldends::kMain, 0);
        if (how == 7) g.m.bytes.clear();
        CHECK(!behind::step(g.m) && !o.stands(g.m) && o.picture(g.m, 5000, View::cockpit) == Event::none && !o.held() && !g.m.writes);
    }
    { Game g; CHECK(behind::step(g.m) == kMap); }
    // The watch over the places that are still changed in the code: told once when the game puts its own back, and once if it is ours again.
    {
        Fake m; for (uintptr_t a = 0x141000000; a < 0x141000040; ++a) m.set<uint8_t>(a, 0xE9);
        hookwatch::Watch w; std::vector<std::pair<uintptr_t, bool>> told; uint64_t after = 0;
        const auto look = [&](uint64_t now) { w.look(m, now, [&](uintptr_t at, uint64_t ms, bool gone) { told.push_back({at, gone}); after = ms; }); };
        CHECK(w.add(m, 0x141000000, 1000) && w.add(m, 0x141000010, 1000) && !w.add(m, 0x150000000, 1000) && w.size() == 2);
        look(1000); look(2000); CHECK(told.empty());
        m.set<uint8_t>(0x141000014, 0x48); look(2500); CHECK(told.empty()); look(3000); CHECK(told.size() == 1 && told[0].first == 0x141000010 && told[0].second && after == 2000);
        look(9000); CHECK(told.size() == 1); m.set<uint8_t>(0x141000014, 0xE9); look(20000); CHECK(told.size() == 2 && !told[1].second);
        for (int i = 0; i < 30; ++i) (void)w.add(m, 0x141000000, 0); CHECK(w.size() == 24); look(40000); CHECK(told.size() == 2 && !m.writes);
    }
    // The seat, with the torso of an AC that is struck and falls: the menu opens in the middle of it, for two seconds, and nothing moves; afterwards every
    // frame is what it would have been without the menu.
    {
        constexpr XrTime frame = 11111111; constexpr float units = Limits{}.unitsPerMetre;
        const auto run = [&](int opens, int closes, bool clocked, bool held, float& step, float& moved) {
            behind::Clock clock; behind::Still still; pitchlock::Sway sway; pitchlock::Lock lock; CameraFilter filter;
            std::vector<Camera> seats; int world = 0; step = moved = 0;
            for (int i = 0; i < 700; ++i) {
                const XrTime time = 1000 + XrTime(i)*frame; const bool stands = i >= opens && i < closes;
                if (i && !stands) ++world;
                const float s = float(world)/90, fall = std::clamp((s - 1)/.6f, 0.f, 1.f), x = 300*std::sin(s*.7f);
                const auto ground = at({x*units, 0, 0}); auto torso = at({x*units, (9.4f - 3.f*fall)*units, 2.f*fall*units});
                const auto now = clocked ? clock.at(time, stands) : time;
                const bool hit = s >= 1 && s < 2.5f;
                if (const auto level = lock.apply(now, ground, torso, torso, 7, pitchlock::Heading::hold, true)) torso = *level;
                torso.position = plus(torso.position, sway.apply(now, torso.position, ground, 7, hit ? pitchlock::Sway::kStruck : 0.f, units));
                const auto kept = held ? still.look(ground, 7, stands) : std::nullopt;
                const auto seat = kept ? *kept : filter.apply(now, torso, true, units);
                if (held) still.put(seat, ground, 7);
                if (i) { const float d = apart(seat.position, seats.back().position)/units; (stands ? moved : step) = std::max(stands ? moved : step, d); }
                seats.push_back(seat);
            }
            return seats;
        };
        float s0, m0, s1, m1, s2, m2;
        const auto plain = run(-1, -1, true, true, s0, m0), menu = run(130, 310, true, true, s1, m1);
        CHECK(m1 == 0 && s1 <= s0 + 1e-4f);
        float off = 0; for (int i = 310; i < 700; ++i) off = std::max(off, apart(menu[i].position, plain[i - 180].position)/units);
        CHECK(off < 2e-3f);
        // The fault it is for: the clock of the headset, and the seat worked out anew.
        run(130, 310, false, false, s2, m2); CHECK(m2 > .005f);
        std::printf("a menu for 2 s in the middle of a fall: the seat moves by %.4f m behind it (without: %.3f m a frame), %.4f m off afterwards\n", m1, m2, off);
    }
    // Another AC behind the menu: not the seat of the one before. And the seat of before the menu, not one from inside of it.
    {
        const auto foot = at({1,0,0});
        behind::Still s; CHECK(!s.look(foot, 1, true)); s.put(at({1,2,3}), foot, 1);
        CHECK(!s.look(foot, 1, false)); s.put(at({4,5,6}), foot, 1);
        CHECK(s.look(foot, 1, true)->position.x == 4); s.put(at({7,8,9}), foot, 1); CHECK(s.look(foot, 1, true)->position.x == 4);
        // The AC takes one more step, and a turn to the right, after the menu has the world: the seat is on it, not where it was in the map.
        const Camera on{{0,0,-1},{0,1,0},{1,0,0},{101,0,0}};
        const auto is = *s.look(on, 1, true); CHECK(apart(is.position, {107,5,-3}) < 1e-5f && apart(is.forward, {1,0,0}) < 1e-6f && apart(is.right, {0,0,-1}) < 1e-6f);
        CHECK(!s.look(foot, 2, true)); s.put(at({1,1,1}), foot, 2); CHECK(s.look(foot, 2, true)->position.x == 1);
        auto torn = foot; torn.position.x = std::nanf(""); CHECK(!s.look(torn, 2, true)); s.reset(); CHECK(!s.look(foot, 2, true));
    }
    // The clock never goes back, and stands only while the menu does.
    {
        behind::Clock c; XrTime t = 5000, was = 0;
        for (int i = 0; i < 1000; ++i) { const bool stands = i%100 > 60; const XrTime d = 1 + i%7; const auto now = c.at(t += d, stands); CHECK(i ? now == was + (stands ? 0 : d) : now == t); was = now; }
        const auto again = c.at(t, false); CHECK(again == was && c.at(t, true) == was);
    }
    std::printf("scene_behind ok\n");
}
