#pragma once
// Does this sortie begin with a dark cabin, or with the AC already running? (docs/mission_power.md)
//
// The game itself powers the AC up at the start of a mission: after the loading picture its computer says
// "main system, activating combat mode", one line shared by all missions. So a cold cabin is the rule. The
// exceptions are fights that begin on a countdown, lessons that talk to a pilot at the controls, and every
// time the mission goes on without the garage in between (a retry, the next area, the next mission).
//
// Pure decisions on numbers, plus one small reader. Nothing is written.
#include "ac6_mem.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ac6::power {

enum class Start : uint8_t { cold, running };
enum class Why : uint8_t {
    sortie,      // from the garage: a loading picture with a word from the operator, then the boot voice
    prologue,    // the story's first landing: no garage before it, and the first time the AC is started
    abandoned,   // the pilot climbs into a scrapped AC
    lesson,      // training simulator: the instructor starts talking at once
    arena,       // arena simulator: the fight begins on a countdown
    trial,       // AC TEST: the player is there to try things out, the switches too
    onward,      // no garage since the last mission or map: the AC has been running all along
    chosen,      // the player's own list
    unknown      // a number this table does not have: as if from the garage
};

struct Row {
    int mission;
    Start start;
    Why why;
    bool ask;    // a matter of taste: listed for the player to choose (docs/mission_power.md)
};
// Mission numbers of MissionParam (1.09). Missions that are not here but lie in the story's range are sorties.
inline constexpr Row exceptions[] = {
    {2010, Start::cold, Why::prologue, false},
    {4200, Start::cold, Why::abandoned, true},
    {9100, Start::cold, Why::trial, true},
    {9200, Start::running, Why::lesson, true}, {9201, Start::running, Why::lesson, true},
    {9202, Start::running, Why::lesson, true}, {9203, Start::running, Why::lesson, true},
    {9204, Start::running, Why::lesson, true}, {9205, Start::running, Why::lesson, true},
    {9206, Start::running, Why::lesson, true},
};
inline constexpr int sorties[] = {
    2020, 2025, 2030, 2050, 2055, 2060, 2080, 2100, 2120, 2140, 2170, 2180, 2200, 2211, 2220, 2230, 2240, 2250,
    3011, 3030, 3043, 3230, 3320, 3420, 3430, 3500,
    4000, 4010, 4015, 4020, 4021, 4026, 4030, 4035, 4100, 4110,
    5010, 5020, 5030, 5040, 5050, 5100, 5105, 5110, 6000, 6010, 6020,
    7900, 7910, 7920, 7930, 7940, 7950, 7960, 7970, 7980, 7990,
};
constexpr int garage = 9001;                            // the garage has a row of its own
constexpr int arenaFirst = 9300, arenaLast = 9331;      // the arena's rows of MissionParam

[[nodiscard]] constexpr Row lookup(int mission) noexcept {
    for (const Row& r : exceptions) if (r.mission == mission) return r;
    for (int m : sorties) if (m == mission) return {m, Start::cold, Why::sortie, false};
    if (mission >= arenaFirst && mission <= arenaLast) return {mission, Start::running, Why::arena, true};
    return {mission, Start::cold, Why::unknown, false};
}

// The player's own list: "4200,9100". Anything that is not a number is skipped.
[[nodiscard]] inline std::vector<int> parse(std::wstring_view text) {
    std::vector<int> out;
    int n = 0, digits = 0;
    for (size_t i = 0; i <= text.size(); ++i) {
        const wchar_t c = i < text.size() ? text[i] : L',';
        if (c >= L'0' && c <= L'9' && digits < 8) { n = n * 10 + (c - L'0'); ++digits; }
        else { if (digits) out.push_back(n); n = digits = 0; }
    }
    return out;
}
struct Choice {
    std::vector<int> cold, running;
    bool onwardCold{};    // a retry or the next area also starts dark
};
#ifndef AC6_MEM_NO_WINDOWS
// AC6VR_POWER_RUNNING and AC6VR_POWER_COLD: mission numbers. AC6VR_POWER_RETRY=cold. Read once at start-up.
[[nodiscard]] inline Choice chosenByPlayer() {
    const auto text = [](const wchar_t* key) {
        wchar_t v[512]{};
        const DWORD n = GetEnvironmentVariableW(key, v, 512);
        return n && n < 512 ? std::wstring(v, n) : std::wstring{};
    };
    return {parse(text(L"AC6VR_POWER_COLD")), parse(text(L"AC6VR_POWER_RUNNING")), text(L"AC6VR_POWER_RETRY") == L"cold"};
}
#endif

struct Decision {
    Start start{Start::cold};
    Why why{Why::unknown};
    int mission{};
};

// watch() every frame with the number the game holds, at() once at scene::Step::sortie.
class Router {
    bool visited{true};   // the garage since the last sortie. True to begin with: nothing says otherwise yet
public:
    void watch(std::optional<int> mission) noexcept {
        if (mission && *mission == garage) visited = true;
    }
    [[nodiscard]] Decision at(std::optional<int> mission, const Choice& choice = {}) noexcept {
        if (!mission || *mission == garage) return {Start::cold, Why::unknown, mission.value_or(0)};   // keep `visited`
        const bool fromGarage = visited, again = last == *mission;
        visited = false;
        last = *mission;
        const auto in = [&](const std::vector<int>& list) { return std::find(list.begin(), list.end(), *mission) != list.end(); };
        if (in(choice.cold)) return {Start::cold, Why::chosen, *mission};
        if (in(choice.running)) return {Start::running, Why::chosen, *mission};
        const Row row = lookup(*mission);
        // An abandoned AC is not the one that was running before: dark however the pilot got there. On a retry
        // of that mission it has been started already.
        const bool another = row.why == Why::abandoned && !again;
        if (!fromGarage && !choice.onwardCold && !another) return {Start::running, Why::onward, *mission};
        return {row.start, row.why, *mission};
    }
    void reset() noexcept { *this = {}; }
private:
    int last{};
};

// GameMan (static pointer at exe+0x4E140B0): +0x1C is the mission the game is in, 9001 in the garage, -1 before the
// first one. It changes about 0.7 s before the loading begins, so it is there when the sortie does (live, 2026-12-22:
// garage to AC TEST). Not +0x18: that is the request, set for the 0.4 s of the change and -1 otherwise.
// Empty when it cannot be read
// or holds something that is no mission number. The caller checks mem::supported() once, as for every reader.
namespace rva { constexpr uint32_t GameMan = 0x4E140B0; }
namespace off { constexpr uint32_t Mission = 0x1C; }
[[nodiscard]] inline std::optional<int> mission(const mem::Memory& m) noexcept {
    const auto game = mem::ptr(m, m.base() + rva::GameMan);
    int32_t n{};
    if (!game || !mem::get(m, game + off::Mission, n) || n < 1000 || n > 99999) return {};
    return n;
}

[[nodiscard]] constexpr const char* name(Why w) noexcept {
    switch (w) {
    case Why::sortie: return "sortie";       case Why::prologue: return "prologue";
    case Why::abandoned: return "abandoned"; case Why::lesson: return "lesson";
    case Why::arena: return "arena";         case Why::trial: return "trial";
    case Why::onward: return "onward";       case Why::chosen: return "chosen";
    default: return "unknown";
    }
}

} // namespace ac6::power
