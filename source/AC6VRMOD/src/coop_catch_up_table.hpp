#pragma once
// The events of the mission scripts that coop_catch_up.hpp goes by. They are the game's, so they are not in here: at setup the launcher
// takes them out of the player's own game (tools/CatchUp.cs, the rules are in docs/coop_catch_up.md) and writes offline/addons/catch-up.txt.
// Without that file, or with one that is damaged, only the catching up is off. In here is what we decided ourselves (namespace ours).
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ac6::catchup {
// A line is the index of an instruction in its event.
struct Shut { uint16_t event{}, line{}; std::vector<uint16_t> gates; };   // once this one is done something is shut; the ways it hangs on
struct Warp { uint16_t event{}, line{}; };                                // once this one is done the game itself has moved the player
// The own events of one mission script (100 * XX + YY of m01_XX_YY_00).
struct Row {
    uint16_t script{};
    std::vector<uint16_t> events{};                                      // all that are in here, in order
    std::vector<uint16_t> ways{};                                        // the way on hangs on them, and they ask for what a player does in person
    std::vector<Shut> closing{};
    std::vector<Warp> scenes{};
    [[nodiscard]] bool isWay(int n) const noexcept { return n >= 0 && n < 65536 && std::binary_search(ways.begin(), ways.end(), uint16_t(n)); }
    [[nodiscard]] bool matters(int n) const noexcept { return n >= 0 && n < 65536 && std::binary_search(events.begin(), events.end(), uint16_t(n)); }
};
// Not from the scripts: read and judged by us, mission by mission.
namespace ours {
struct Range { uint16_t script, first, last; };
// Every pilot's own, although they ask for him: which zone he is in, who has seen him, whom he wakes, what only he hears.
inline constexpr Range alone[]{
    {70, 2111, 2111}, {70, 2132, 2132}, {70, 2139, 2139}, {70, 2150, 2150}, {70, 2171, 2171}, {70, 2242, 2242}, {70, 2901, 2901}, {70, 3500, 3500},
    {70, 3503, 3504}, {80, 2708, 2708}, {80, 2711, 2712}, {80, 2715, 2715}, {80, 2719, 2720}, {80, 3441, 3441}, {100, 2715, 2716}, {100, 2752, 2752},
    {110, 2213, 2215}, {110, 2221, 2221}, {110, 2252, 2257}, {110, 2270, 2271}, {110, 2280, 2280}, {110, 3810, 3812}, {130, 2122, 2122},
    {130, 2300, 2300}, {130, 2530, 2530}, {130, 2540, 2540}, {130, 2902, 2902}, {140, 2198, 2198}, {140, 2260, 2260}, {140, 2310, 2310},
    {140, 2600, 2600}, {140, 2682, 2682}, {140, 2701, 2701}, {140, 2720, 2720}, {140, 2722, 2722}, {140, 2833, 2833}, {140, 2844, 2844},
    {150, 2532, 2533}, {150, 2580, 2583}, {150, 2770, 2772}, {180, 2900, 2901}, {180, 2904, 2905}, {230, 2323, 2323}, {230, 2326, 2326},
    {230, 2328, 2330}, {230, 2332, 2332}, {230, 2336, 2336}, {230, 2370, 2371}, {250, 2725, 2726}, {250, 2730, 2730}, {250, 2780, 2784},
    {250, 2800, 2800}, {250, 2831, 2831}, {250, 2840, 2841}, {280, 2450, 2450}, {280, 2515, 2517}, {280, 2970, 2970}, {280, 3850, 3850},
    {350, 2303, 2303}, {350, 3200, 3207}, {350, 3250, 3257}, {350, 3500, 3500}, {360, 3000, 3000}, {360, 3200, 3200}, {360, 3210, 3210},
    {370, 2494, 2494}, {370, 2524, 2524}, {370, 2527, 2527}, {370, 2610, 2610}, {370, 2640, 2640}, {370, 2643, 2643}, {370, 2645, 2645},
    {370, 2677, 2677}, {370, 2752, 2752}, {390, 2675, 2676}, {400, 2723, 2723}, {400, 2730, 2730}, {400, 2781, 2781}, {400, 2811, 2811},
    {410, 2180, 2180}, {420, 2105, 2105}, {420, 2108, 2108}, {420, 2230, 2230}, {420, 3830, 3832}, {460, 2005, 2006}, {470, 2603, 2603},
    {470, 2800, 2803}, {470, 2810, 2816}, {470, 3100, 3102}, {470, 3110, 3110}, {470, 3420, 3420}, {470, 3440, 3440}, {470, 3450, 3450},
    {490, 2253, 2253}, {490, 2256, 2258}, {490, 2270, 2271}, {490, 2652, 2654}, {490, 2658, 2658}, {490, 2832, 2832}, {490, 2900, 2900},
    {490, 2906, 2907}, {490, 2911, 2911}, {490, 3710, 3710}, {490, 3853, 3854}, {490, 3880, 3883}, {490, 3885, 3888}, {490, 3902, 3902},
    {490, 3980, 3980}, {530, 2701, 2701}, {530, 2716, 2716}, {530, 2722, 2722}, {530, 2740, 2741}, {530, 2762, 2762}, {610, 2171, 2171},
    {610, 2173, 2173}, {610, 2550, 2550}, {610, 3800, 3804}, {620, 3950, 3950}, {620, 3952, 3952}, {620, 3980, 3980}, {620, 3985, 3985},
    {630, 2260, 2260}, {630, 2262, 2263}, {630, 2265, 2266}, {630, 2270, 2270}, {640, 2810, 2811}, {640, 2884, 2885}, {660, 2035, 2036},
    {660, 3400, 3404}, {660, 3709, 3709}, {660, 3737, 3737}, {660, 3754, 3754}, {660, 3761, 3761}, {660, 3787, 3787}, {720, 2906, 2906},
    {720, 3000, 3000}, {720, 3010, 3010}, {720, 3400, 3414}, {810, 2605, 2605}, {850, 3005, 3005}, {850, 3008, 3010}, {850, 3061, 3063},
    {850, 3066, 3066}, {850, 3820, 3820}, {860, 2300, 2304}, {860, 2310, 2311}, {860, 2313, 2314}, {860, 2317, 2317}, {860, 2320, 2323},
    {860, 2330, 2337}, {860, 2350, 2355}, {860, 2360, 2362}, {860, 2370, 2370}, {860, 2372, 2374}, {870, 2270, 2277}, {880, 2200, 2200},
    {880, 2960, 2960}, {890, 2009, 2009}, {890, 2660, 2660}, {890, 2711, 2712}, {890, 2755, 2756}, {890, 3037, 3037}, {890, 3060, 3063},
    {900, 2129, 2129}, {900, 2221, 2221}, {900, 2230, 2231}, {900, 2303, 2303}, {900, 3101, 3102}, {1000, 2700, 2701}, {1000, 2708, 2708},
    {1000, 2832, 2832}, {1020, 2105, 2105}, {1020, 2205, 2205}, {1040, 2300, 2300}, {1040, 2750, 2751}, {1060, 2750, 2750}, {1160, 2320, 2322},
    {1230, 2121, 2121}, {1230, 2810, 2810}, {1230, 3200, 3200}, {1230, 3203, 3203}, {1230, 3230, 3230}, {1230, 3300, 3300}, {1230, 3310, 3310},
    {1230, 3604, 3604},
};
// Nobody is shut out by these: the setting up, an opening, a wall where nobody is, the own passage behind one's back.
inline constexpr Range harmless[]{
    {70, 3310, 3310}, {80, 3440, 3440}, {100, 2040, 2040}, {110, 2315, 2315}, {110, 2510, 2510}, {280, 2100, 2100}, {320, 2000, 2000},
    {370, 2350, 2350}, {370, 2562, 2562}, {370, 2572, 2572}, {370, 2582, 2582}, {400, 2000, 2000}, {410, 2020, 2020}, {470, 2601, 2603},
    {470, 2611, 2611}, {470, 2710, 2710}, {470, 2720, 2720}, {470, 3010, 3010}, {470, 3811, 3811}, {490, 2251, 2253}, {490, 2256, 2258},
    {490, 2270, 2271}, {490, 3902, 3902}, {610, 2000, 2000}, {610, 2100, 2100}, {610, 2180, 2180}, {610, 2182, 2182}, {660, 2100, 2100},
    {680, 2100, 2100}, {720, 2201, 2201}, {720, 2906, 2906}, {720, 3815, 3815}, {760, 2000, 2000}, {760, 2010, 2010}, {760, 2210, 2210},
    {840, 2211, 2211}, {850, 3920, 3920}, {870, 2000, 2000}, {880, 2101, 2101}, {880, 2140, 2142}, {900, 2000, 2000}, {900, 2221, 2221},
    {900, 2301, 2303}, {1000, 2000, 2000}, {1020, 2000, 2000}, {1040, 2751, 2751}, {1060, 2000, 2000}, {1060, 2750, 2750}, {1070, 2000, 2000},
    {1090, 2100, 2100}, {1230, 2000, 2000}, {1230, 2810, 2810},
};
// Passed on, too: an enemy that nothing else wakes, a platform.
inline constexpr struct { uint16_t script, event; } more[]{
    {410, 2320}, {460, 2702}, {460, 2720},
};
// Where they wait until he has left a zone again, and so does what hangs on it: the line, as the game counts it while it waits there.
inline constexpr struct { uint16_t script, event, line; } leaving[]{
    {80, 3440, 9}, {850, 3003, 3},
};
[[nodiscard]] constexpr uint16_t leaves(int script, int event) noexcept {
    for (const auto& l : leaving) if (l.script == script && l.event == event) return l.line;
    return 0;
}
[[nodiscard]] constexpr bool in(auto& all, int script, int event) noexcept {
    for (const Range& r : all) if (r.script == script && event >= r.first && event <= r.last) return true;
    return false;
}
}  // namespace ours

class Table {
public:
    static constexpr size_t kMostBytes = 65536, kMostRows = 120, kMostWays = 100, kMostShut = 100;
    [[nodiscard]] const Row* of(int script) const noexcept {
        const auto at = std::lower_bound(rows.begin(), rows.end(), script, [](const Row& r, int s) { return r.script < s; });
        return at != rows.end() && at->script == script ? &*at : nullptr;
    }
    [[nodiscard]] const std::vector<Row>& all() const noexcept { return rows; }
    // Nothing, and why, when it is not the file that this version reads.
    [[nodiscard]] static std::optional<Table> read(std::string_view text, std::string* why = nullptr) {
        const auto no = [&](const char* what) { if (why) *why = what; return std::nullopt; };
        if (text.size() > kMostBytes) return no("too large");
        if (!text.starts_with("AC6CATCHUP 2\n")) return no("another version");
        const auto end = text.rfind("\nEND ");
        if (end == text.npos || text.size() != end + 14 || text.back() != '\n') return no("cut off");
        uint32_t sum = 0x811C9DC5, told{};
        for (const char c : text.substr(0, end + 1)) sum = (sum ^ uint8_t(c)) * 0x01000193u;
        const auto hex = text.substr(end + 5, 8);
        if (const auto r = std::from_chars(hex.data(), hex.data() + 8, told, 16); r.ec != std::errc{} || r.ptr != hex.data() + 8 || told != sum) return no("damaged");
        Table t;
        for (size_t at = 13; at <= end;) {
            const auto stop = text.find('\n', at);
            const auto line = text.substr(at, stop - at);
            at = stop + 1;
            std::vector<uint16_t> n;
            for (const char *p = line.data() + 1, *last = line.data() + line.size(); p < last;) {
                uint16_t v{};
                if (*p != ' ') return no("not a number");
                const auto r = std::from_chars(p + 1, last, v);
                if (r.ec != std::errc{} || v >= 10000) return no("not a number");
                n.push_back(v), p = r.ptr;
            }
            const char kind = line.empty() ? 0 : line[0];
            if (kind == 'S') {
                if (n.size() != 1 || t.rows.size() >= kMostRows || (!t.rows.empty() && t.rows.back().script >= n[0])) return no("the missions");
                t.rows.push_back({n[0]});
                continue;
            }
            if (t.rows.empty() || n.empty()) return no("a line without a mission");
            auto& r = t.rows.back();
            if (kind == 'W') {
                if (!r.ways.empty() || n.size() > kMostWays || n.back() >= 5000 || std::adjacent_find(n.begin(), n.end(), [](auto a, auto b) { return a >= b; }) != n.end()) return no("the ways");
                r.ways = std::move(n);
            } else if (kind == 'C') {
                if (n.size() < 2 || n[0] >= 5000 || r.closing.size() >= kMostShut || !std::all_of(n.begin() + 2, n.end(), [&](auto g) { return r.isWay(g); })) return no("what shuts");
                r.closing.push_back({n[0], n[1], {n.begin() + 2, n.end()}});
            } else if (kind == 'M') {
                if (n.size() != 2 || n[0] >= 5000 || r.scenes.size() >= kMostShut) return no("the scenes");
                r.scenes.push_back({n[0], n[1]});
            } else return no("a line of another kind");
        }
        if (t.rows.empty()) return no("empty");
        for (auto& r : t.rows) t.ourOwn(r);
        return t;
    }
private:
    static void ourOwn(Row& r) {
        const auto out = [&](uint16_t n) { return ours::in(ours::alone, r.script, n); };
        std::erase_if(r.ways, out);
        std::erase_if(r.closing, [&](const Shut& s) { return ours::in(ours::harmless, r.script, s.event); });
        std::erase_if(r.closing, [&](Shut& s) { return std::erase_if(s.gates, out) && s.gates.empty(); });      // comes by the own doing alone
        for (const auto& m : ours::more) if (m.script == r.script && !r.isWay(m.event)) r.ways.insert(std::upper_bound(r.ways.begin(), r.ways.end(), m.event), m.event);
        r.events = r.ways;
        for (const auto& s : r.closing) r.events.push_back(s.event);
        for (const auto& s : r.scenes) r.events.push_back(s.event);
        std::sort(r.events.begin(), r.events.end());
        r.events.erase(std::unique(r.events.begin(), r.events.end()), r.events.end());
    }
    std::vector<Row> rows;                                                // by script
};
}  // namespace ac6::catchup
