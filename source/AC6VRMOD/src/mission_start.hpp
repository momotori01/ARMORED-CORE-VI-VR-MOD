#pragma once
// Does this sortie begin with a dark cabin, or with the AC already running? (docs/mission_start.md)
//
//  1. The mission goes on (from a checkpoint, or in its next area): running.
//  2. The next mission, and no garage in between: running. Not when the pilot changes into another AC (4200).
//  3. From the garage, or the mission again from its beginning: the table, which the player can edit.
//  4. A mission the table does not have, or no number: dark, as before.
//
// Replaces mission_power.hpp. Pure decisions, one file parser and one small reader. Nothing is written.
#include "ac6_mem.hpp"
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ac6::start {

enum class Power : uint8_t { cold, running };
enum class Why : uint8_t {
    table,     // rule 3, the built-in table
    file,      // rule 3, a line of the player's file
    midway,    // rule 1
    onward,    // rule 2
    unknown    // rule 4
};

constexpr int garage = 9001, acTest = 9100;
constexpr int firstMission = 1000, lastMission = 99999;
[[nodiscard]] constexpr bool isMission(int n) noexcept { return n >= firstMission && n <= lastMission && n != garage; }

struct Rule {
    int first, last;   // mission numbers, both included
    Power power;
};
// Missions that are under way when they begin: in the air, a fight from the first moment, or an AC that has just come down or
// slid in by itself. All others start dark. Of the 59 of the story 30 begin running, 29 dark.
// Chapter 1, progress 1: show the startup even after the slide in (7920 and 7970).
inline constexpr Rule builtIn[] = {
    {3230, 3230, Power::running}, {5040, 5040, Power::running}, {6000, 6000, Power::running},
    {6020, 6020, Power::running}, {7940, 7940, Power::running},
    // The opening shows the AC on its way in, and it has stood for three seconds when the pilot gets it: its power is on
    // (the player, 2026-12-24; read from the scripts and the positions in the openings, docs/mission_start.md).
    {2050, 2050, Power::running}, {2055, 2055, Power::running}, {2080, 2080, Power::running},
    {2211, 2211, Power::running}, {2220, 2220, Power::running}, {2230, 2230, Power::running},
    {2250, 2250, Power::running}, {3011, 3011, Power::running}, {3030, 3030, Power::running},
    {3320, 3320, Power::running}, {3420, 3420, Power::running}, {3430, 3430, Power::running},
    {4030, 4030, Power::running}, {4035, 4035, Power::running}, {4100, 4100, Power::running},
    {5010, 5010, Power::running}, {5020, 5020, Power::running}, {5050, 5050, Power::running},
    {5100, 5100, Power::running}, {5105, 5105, Power::running}, {6010, 6010, Power::running},
    {7930, 7930, Power::running},   // the player, 2026-12-31: under fire during the start-up
    {7950, 7950, Power::running},
    {7980, 7980, Power::running}, {7990, 7990, Power::running},
    {acTest, acTest, Power::running},   // the player, 2026-12-24: no start-up for every change of a part
    {9200, 9206, Power::running},   // training: the instructor starts talking at once
    {9300, 9331, Power::running},   // arena: starts on a signal
};
// The pilot takes over an AC that stood still. It was not running before, whatever came before.
constexpr int anotherAc = 4200;

// The player's file, AC6VR.mission.txt beside the add-on: "5030 起動済み  # note", "9300-9331 running".
// UTF-8. A line it cannot read is skipped and counted. The last line about a mission wins.
struct Table {
    std::vector<Rule> rules;
    int skipped{};
    [[nodiscard]] std::optional<Power> of(int mission) const noexcept {
        for (size_t i = rules.size(); i-- > 0;)
            if (mission >= rules[i].first && mission <= rules[i].last) return rules[i].power;
        return {};
    }
    // AC6VR_COLD_TEST=1: a start to try the start-up (HMD確認.cmd). AC TEST begins dark, whatever the file says.
    void coldTest() { rules.push_back({acTest, acTest, Power::cold}); }
};
constexpr size_t fileLimit = 65536, ruleLimit = 1000;

namespace detail {
[[nodiscard]] inline std::string_view word(std::string_view& s) noexcept {
    // A blank is a space, a tab, or the wide space of a Japanese keyboard (E3 80 80).
    const auto blank = [&](size_t i) -> size_t {
        if (s[i] == ' ' || s[i] == '\t' || s[i] == '\r') return 1;
        return s.substr(i, 3) == "\xE3\x80\x80" ? 3 : 0;
    };
    size_t i = 0;
    while (i < s.size()) { const size_t n = blank(i); if (!n) break; i += n; }
    const size_t from = i;
    while (i < s.size() && !blank(i)) ++i;
    const auto out = s.substr(from, i - from);
    s.remove_prefix(i);
    return out;
}
[[nodiscard]] inline std::optional<int> number(std::string_view s) noexcept {
    if (s.empty() || s.size() > 5) return {};
    int n = 0;
    for (char c : s) { if (c < '0' || c > '9') return {}; n = n * 10 + (c - '0'); }
    return n >= firstMission ? std::optional<int>{n} : std::nullopt;
}
}  // namespace detail

[[nodiscard]] inline std::optional<Rule> parseLine(std::string_view s) noexcept {
    const auto who = detail::word(s), what = detail::word(s);
    const size_t dash = who.find('-');
    const auto a = detail::number(who.substr(0, dash));
    const auto b = dash == std::string_view::npos ? a : detail::number(who.substr(dash + 1));
    if (!a || !b || *b < *a) return {};
    // 切 / 起動済み / 起動, as UTF-8 bytes: the meaning must not hang on how this file is compiled.
    if (what == "cold" || what == "\xE5\x88\x87") return Rule{*a, *b, Power::cold};
    if (what == "running" || what == "\xE8\xB5\xB7\xE5\x8B\x95\xE6\xB8\x88\xE3\x81\xBF" ||
        what == "\xE8\xB5\xB7\xE5\x8B\x95") return Rule{*a, *b, Power::running};
    return {};
}
[[nodiscard]] inline Table parse(std::string_view text) {
    Table t;
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    while (!text.empty()) {
        const size_t end = text.find('\n');
        auto line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        line = line.substr(0, line.find('#'));
        auto rest = line;
        if (detail::word(rest).empty()) continue;   // blank, or a note only
        const auto rule = parseLine(line);
        if (rule && t.rules.size() < ruleLimit) t.rules.push_back(*rule);
        else ++t.skipped;
    }
    return t;
}
// No file, or one that is too large: an empty table, so the built-in one decides.
[[nodiscard]] inline Table load(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::string text(fileLimit + 1, '\0');
    if (!in) return {};
    in.read(text.data(), std::streamsize(text.size()));
    text.resize(size_t(in.gcount()));
    return text.size() > fileLimit ? Table{} : parse(text);
}

// GameMan (static pointer at exe+0x4E140B0). Live 2026-12-22, garage to AC TEST: +0x1C is the mission the game is in
// (9001 in the garage, -1 before the first map), +0x18 the mission asked for (set for 0.4 s of the change, else -1).
// From the code only: +0xEA0 and +0xEB0 are the mission and the map of the last checkpoint, -1 when there is none.
// "Again from the beginning" (0x140B00660) clears them before it asks for the mission, "from the checkpoint"
// (0x140B003E0) needs them and leaves them.
namespace rva { constexpr uint32_t GameMan = 0x4E140B0; }
namespace off { constexpr uint32_t Request = 0x18, Mission = 0x1C, SavedMission = 0xEA0, SavedMap = 0xEB0; }
struct Game {
    int mission{-1}, request{-1}, savedMission{-1}, savedMap{-1};
};
[[nodiscard]] inline std::optional<Game> game(const mem::Memory& m) noexcept {
    const auto p = mem::ptr(m, m.base() + rva::GameMan);
    int32_t mission{}, request{}, savedMission{}, savedMap{};
    if (!p || !mem::get(m, p + off::Mission, mission) || !mem::get(m, p + off::Request, request) ||
        !mem::get(m, p + off::SavedMission, savedMission) || !mem::get(m, p + off::SavedMap, savedMap)) return {};
    return Game{mission, request, savedMission, savedMap};
}

struct Decision {
    Power power{Power::cold};
    Why why{Why::unknown};
    int mission{};
};

// watch() every frame, at() once at scene::Step::sortie.
class Router {
    bool visited{};   // the garage since the last sortie
    bool resumed{};   // the last request was for a checkpoint
    int asked{};      // the mission of the last request since the last sortie, 0 = none seen
    int last{};       // the mission of the last sortie, 0 = none yet
public:
    void watch(const std::optional<Game>& g) noexcept {
        if (!g) return;
        if (g->mission == garage) visited = true;
        if (!isMission(g->request)) return;
        asked = g->request;
        resumed = g->savedMap != -1 && g->savedMission == g->request;
    }
    [[nodiscard]] Decision at(const std::optional<Game>& g, const Table& table = {}) noexcept {
        if (!g || !isMission(g->mission)) return {Power::cold, Why::unknown, g ? g->mission : 0};   // forget nothing
        const int m = g->mission, before = last;
        const bool fromGarage = visited, wanted = asked == m, checkpoint = wanted && resumed;
        visited = resumed = false;
        asked = 0;
        last = m;
        if (checkpoint) return {Power::running, Why::midway, m};
        if (!fromGarage && before == m && !wanted) return {Power::running, Why::midway, m};
        if (!fromGarage && before && before != m && m != anotherAc) return {Power::running, Why::onward, m};
        if (const auto own = table.of(m)) return {*own, Why::file, m};
        for (const Rule& r : builtIn) if (m >= r.first && m <= r.last) return {r.power, Why::table, m};
        return {Power::cold, Why::table, m};
    }
    void reset() noexcept { *this = {}; }
};

[[nodiscard]] constexpr const char* name(Why w) noexcept {
    switch (w) {
    case Why::table: return "table";     case Why::file: return "file";
    case Why::midway: return "midway";   case Why::onward: return "onward";
    default: return "unknown";
    }
}

}  // namespace ac6::start
