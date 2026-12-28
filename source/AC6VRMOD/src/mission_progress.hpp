#pragma once
// How far the mission is, as the game itself keeps it. Read only: nothing here writes, calls the game or needs a hook.
// The numbers and where they come from: docs/mission_progress.md. Not tied to co-op: src/coop_*.hpp takes from here.
#include "ac6_mem.hpp"
#include "coop_boss_names.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

namespace ac6::progress {

namespace rva {
constexpr uint32_t GameMan = 0x4E140B0, EventState = 0x4E12B20, Running = 0x4E139A8, EventFlagMan = 0x4E13070, FeMan = 0x4E15708;
constexpr uint32_t DisplayVtable = 0x39B1698;                            // the HUD's display side, [CSFeMan + 0x28]
}
namespace off {
constexpr uint32_t Request = 0x18;                                       // GameMan: the mission asked for, for some frames, else -1
constexpr uint32_t Mission = 0x1C;                                       // GameMan: the mission the game is in, 9001 the garage, but see garageMap
constexpr uint32_t Map = 0xA5B4;                                         // WorldChrMan: the map the own AC stands in, -1 until 1 to 5 s after it was built
constexpr uint32_t Saved = 0xE90, SavedMission = 0xEA0, SavedPlace = 0xEA4;   // GameMan: the checkpoint's data, 0 = none
constexpr uint32_t Script = 0x2C;                                        // Running: the mission's script while it runs, else -1
constexpr uint32_t Retries = 0x28, Deaths = 0x2C, Again = 0x34, Resumed = 0x35;   // CSEventState
constexpr uint32_t FlagsPer = 0x1C, GroupSize = 0x20, GroupCount = 0x24, GroupData = 0x28, GroupTree = 0x38;   // CSEventFlagMan
// The texts the HUD announces. The scripts put them into CSFeMan +0x2CE0, but the display empties that again in the same frame.
// It has a player for each kind; what it is playing now (some seconds): the number, -1 none, and its row at +8.
constexpr uint32_t Display = 0x28, Text = 0x4F0 + 0x128F8 + 0x80, TextStep = 0x170;
constexpr uint32_t Boss = 0x3A30, BossStep = 0x20;                       // CSFeMan: three gauges, name at +0 (-1 none), handle at +8
}
constexpr int garage = 9001;
// Home from a mission, the number of that mission stays until the next sortie (four PCs, 2026-12-27): only the first garage after the start
// of the game says 9001. The map always tells.
constexpr uint32_t garageMap = 0x000A0000;
constexpr int missionNotice = 3;       // the kind of MISSION START / UPDATE (with the goal's text), COMPLETED (11), FAILED (12)
constexpr int completedText = 11, failedText = 12;
// The numbers every mission's script has in common. Below them, 0..4999 are the mission's own steps.
namespace common { constexpr int begun = 5401, over = 5402, wonWay = 5403, won = 5406, lost = 5490, losing = 5414, wonShown = 5424, lostShown = 5425, lostShownToo = 5427; }
// The state of the script that opens RESULT, or the menu of MISSION FAILED, sets one of these (machines 0x7ffffff9 and 0x7ffffff5).
namespace common { constexpr int wonPage = 5405, lostPage = 5415; }
// lost is the script's own word for a failure. A destroyed machine has none: 0.1 s after it the body is over (5402), and losing is
// the first number that tells it from a success, 10 s after it, 2 s before MISSION FAILED (mission 3430, 2026-12-24).
// won and lost are words of the scripts only: of the maps none has the event 5406, and two have 5490. What comes after a success is
// wonWay, on the way to RESULT and after the last words over the radio that wait for something; no failure goes there (the scripts of 55
// maps, 2026-12-24). wonShown may never come: thirteen missions end with a film instead of COMPLETED, and 4030 goes straight on into
// 4200.
constexpr int ownSteps = 5000, ownFlags = 10000;

enum class Kind : uint8_t {
    started,      // the mission's body runs; number: Start
    goal,         // the game shows a goal; number: its text (row of FeTextEffectParam). After the first one: the last goal is done
    step,         // one of the mission's own events is done; number: 0..4999
    checkpoint,   // the game kept a checkpoint; number: its place
    succeeded,    // decided, before the game shows it; number: the flag that said so
    failed,
    abandoned,    // back to the garage with nothing decided, told when the garage is asked for; number: 9001
    restarting,   // the same mission is asked for again, before it loads; number: Start
    ended,        // the body is gone; number: the mission the game is in now
    boss,         // a boss's gauge is shown; number: its name (row of the NPC names), slot: which of the three
    bossGone      // and taken away; the same number and slot
};
enum class Start : int { fresh, again, checkpoint };
struct Event {
    uint32_t sequence{};   // counts on over missions, never 0
    Kind kind{};
    int mission{}, number{};
    uint8_t slot{};
};
enum class Outcome : uint8_t { open, succeeded, failed, abandoned };
struct Boss { int name{-1}; uint64_t handle{~0ull}; };   // name -1: no gauge

struct State {
    int mission{-1};         // GameMan's number; -1 before the first map. It changes before the old world is gone
    uint32_t load{};         // another number for every world that was loaded: sortie, again, checkpoint, garage. 0 = none yet
    bool loaded{};           // the machine is there; false while the next world comes, when `load` is still the old one
    bool running{};          // the body runs: from the end of the way in to the end of the result
    int script{};            // 110 = m01_01_10_00, 0 = not running
    int attempt{};           // 1 at the sortie, +1 with every retry
    Start start{};
    Outcome outcome{};
    int goal{};              // the text shown last, 0 = none yet
    bool checkpoint{};       // there is one to go back to
    int place{-1};
    int retries{}, deaths{};
    std::array<Boss, 3> bosses{};
};

// CSEventFlagMan, as the game's own reader 0x140B07CF0 goes through it: id / 1000 is a key of a tree, its node says where
// the group's 125 bytes are, and the flag is bit 7 - (rest & 7) of byte rest / 8.
struct Flags {
    uintptr_t data{}, tree{};
    uint32_t per{}, size{}, count{};
    [[nodiscard]] static std::optional<Flags> open(const mem::Memory& m) noexcept {
        const auto man = mem::ptr(m, m.base() + rva::EventFlagMan);
        Flags f;
        if (!man || !mem::get(m, man + off::FlagsPer, f.per) || !mem::get(m, man + off::GroupSize, f.size) ||
            !mem::get(m, man + off::GroupCount, f.count)) return {};
        f.data = mem::ptr(m, man + off::GroupData);
        f.tree = mem::ptr(m, man + off::GroupTree);
        if (f.per != 1000 || f.size < 125 || f.size > 0x1000 || !f.count || f.count > 0x100000 || !f.data || !f.tree) return {};
        return f;
    }
    [[nodiscard]] uintptr_t group(const mem::Memory& m, uint32_t key) const noexcept {
        uintptr_t at = mem::ptr(m, tree + 8);
        for (int depth = 0; at && at != tree && depth < 64; ++depth) {
            uint8_t nil{1};
            uint32_t own{}, kind{}, index{};
            if (!mem::get(m, at + 0x19, nil) || nil || !mem::get(m, at + 0x20, own)) return 0;
            if (own != key) { at = mem::ptr(m, at + (own < key ? 0x10 : 0)); continue; }
            if (!mem::get(m, at + 0x28, kind)) return 0;
            if (kind == 2) return mem::ptr(m, at + 0x30);
            return kind == 1 && mem::get(m, at + 0x30, index) && index < count ? data + uintptr_t(size) * index : 0;
        }
        return 0;
    }
    [[nodiscard]] std::optional<bool> get(const mem::Memory& m, uint32_t id) const noexcept {
        const auto at = group(m, id / per);
        const uint32_t rest = id % per;
        uint8_t b{};
        if (!at || !mem::get(m, at + rest / 8, b)) return {};
        return (b >> (7 - (rest & 7)) & 1) != 0;
    }
};

// m01_XX_YY_00 -> 100 * XX + YY; 0 for anything else.
[[nodiscard]] constexpr int scriptOf(uint32_t block) noexcept {
    const uint32_t area = block >> 24, xx = block >> 16 & 0xFF, yy = block >> 8 & 0xFF;
    return area == 1 && xx < 100 && yy < 100 ? int(100 * xx + yy) : 0;
}
// The id of a script's own flag, as 0x140AD4C90 makes it.
[[nodiscard]] constexpr uint32_t flagOf(int script, int number) noexcept {
    return (uint32_t(210000) + uint32_t(script)) * 10000u + uint32_t(number);
}

// update() once a frame, from any one thread, also while the machine is not there: it asks nothing of the caller, and the
// end of a mission falls into the time without a machine. It says what happened since the last call; now() is how things stand.
class Watch {
public:
    // `loads`: the number before that of the first world. Default: they count from 1.
    explicit Watch(uint32_t loads = 0) noexcept : first(loads) {}
    static constexpr size_t most = 48;   // events of one frame; more are counted in dropped()
private:
    static constexpr int groups = ownFlags / 1000, bytes = 125;
    using Bits = std::array<uint8_t, size_t(groups) * bytes>;
    uint32_t first{};
    State s{};
    Bits bits{};
    std::array<uintptr_t, groups> at{};
    std::array<Event, most> out{};
    size_t outCount{};
    uintptr_t data{}, tree{};
    int atScript{}, turn{}, lastMission{-1}, asked{-1};
    uintptr_t world{};
    uint32_t sequence{}, lost{};
    uint64_t saved{};

    static bool bit(const Bits& b, int n) noexcept { return n >= 0 && n < ownFlags && (b[size_t(n / 8)] >> (7 - (n & 7)) & 1); }
    void tell(Kind k, int number, size_t slot = 0) noexcept {
        if (!++sequence) ++sequence;
        if (outCount < most) out[outCount++] = {sequence, k, lastMission, number, uint8_t(slot)};
        else ++lost;
    }
    // The 10000 flags of a script. False = not all of them could be read: this frame says nothing.
    bool read(const mem::Memory& m, int script, Bits& to) noexcept {
        const auto f = Flags::open(m);
        if (!f) return false;
        const uint32_t first = flagOf(script, 0) / 1000;
        if (script != atScript || f->data != data || f->tree != tree) {
            for (int i = 0; i < groups; ++i) at[size_t(i)] = f->group(m, first + uint32_t(i));
            atScript = script, data = f->data, tree = f->tree;
        } else {   // one group a frame is looked up again, in case the game gave it another place
            turn = (turn + 1) % groups;
            at[size_t(turn)] = f->group(m, first + uint32_t(turn));
        }
        for (int i = 0; i < groups; ++i) {
            const auto part = to.data() + i * bytes;
            if (!at[size_t(i)]) std::memset(part, 0, bytes);   // the game has no such group: its reader says "off"
            else if (!m.read(at[size_t(i)], part, bytes)) return false;
        }
        return true;
    }
    void abandon() noexcept {
        if (s.outcome == Outcome::open) s.outcome = Outcome::abandoned, tell(Kind::abandoned, garage);
    }
    void end() noexcept {
        if (s.running) {
            if (s.mission == garage) abandon();
            tell(Kind::ended, s.mission);
        }
        s.running = false, s.script = 0;
    }
    void see(const mem::Memory& m, uintptr_t fe) noexcept {   // the bosses' gauges
        struct Slot { int32_t name; uint32_t gap; uint64_t handle; uint64_t rest[2]; };
        static_assert(sizeof(Slot) == off::BossStep);
        std::array<Slot, 3> now{};
        if (!fe || !mem::get(m, fe + off::Boss, now)) return;
        for (size_t i = 0; i < now.size(); ++i) {
            // "NAME 2" is a number of our own (coop_boss_names.hpp): here and for the friends it is the mission's boss.
            const Boss next = s.running && now[i].name > 0 ? Boss{coopfoes::BossNames::mission(now[i].name), now[i].handle} : Boss{};
            Boss& b = s.bosses[i];
            if (b.name != next.name && b.name > 0) tell(Kind::bossGone, b.name, i);
            if (b.name != next.name && next.name > 0) tell(Kind::boss, next.name, i);
            b = next;
        }
    }

public:
    [[nodiscard]] std::span<const Event> update(const mem::Memory& m) noexcept {
        outCount = 0;
        const auto game = mem::ptr(m, m.base() + rva::GameMan), run = mem::ptr(m, m.base() + rva::Running);
        int32_t mission{}, request{-1};
        uint32_t block{~0u};   // no holder while there is no world: nothing runs
        if (!game || !mem::get(m, game + off::Mission, mission) || (run && !mem::get(m, run + off::Script, block))) return {};
        const auto w = mem::worldChrMan(m), player = mem::localPlayer(m);
        if (uint32_t map{}; w && player && mem::get(m, w + off::Map, map) && map == garageMap) mission = garage;
        if (!player) s.loaded = false;
        else if (!s.loaded || w != world) {
            s.loaded = true, world = w;
            if (!(s.load = (s.load ? s.load : first) + 1)) ++s.load;
        }
        const int script = mission == garage ? 0 : scriptOf(block);
        Bits now{};
        const bool have = script && read(m, script, now);
        if (script && !have) return {};
        s.mission = mission;
        if (mem::get(m, game + off::Request, request) && request != asked) {
            asked = request;
            if (s.running && request == garage) abandon();
            if (s.running && request == lastMission) {   // "again" takes the checkpoint away before it asks, "from the checkpoint" keeps it
                uint64_t left{};
                tell(Kind::restarting, int(mem::get(m, game + off::Saved, left) && left ? Start::checkpoint : Start::again));
            }
        }
        if (s.running && (!script || script != s.script || mission != lastMission || !bit(now, common::begun))) end();
        // What the checkpoint and the counters say, also outside a mission.
        uint64_t kept{};
        int32_t keptMission{-1}, place{-1};
        const bool sawKept = mem::get(m, game + off::Saved, kept) && mem::get(m, game + off::SavedMission, keptMission) &&
                             mem::get(m, game + off::SavedPlace, place);
        uint8_t again{}, resumed{};
        if (const auto e = mem::ptr(m, m.base() + rva::EventState)) {
            (void)mem::get(m, e + off::Retries, s.retries);
            (void)mem::get(m, e + off::Deaths, s.deaths);
            (void)mem::get(m, e + off::Again, again);
            (void)mem::get(m, e + off::Resumed, resumed);
        }
        struct Text { int32_t number; uint32_t gap; uint64_t row; } text{};
        const auto fe = mem::ptr(m, m.base() + rva::FeMan), display = fe ? mem::ptr(m, fe + off::Display) : 0;
        if (uint64_t kind{}; !display || !mem::get(m, display, kind) || kind != m.base() + rva::DisplayVtable ||
                             !mem::get(m, display + off::Text + missionNotice * off::TextStep, text) || !text.row) text = {};
        if (sawKept) s.checkpoint = kept != 0 && keptMission == mission, s.place = s.checkpoint ? place : -1;

        if (!s.running && script && bit(now, common::begun)) {
            s.attempt = mission == lastMission && s.attempt ? s.attempt + 1 : 1;
            s.start = resumed ? Start::checkpoint : s.attempt > 1 || again ? Start::again : Start::fresh;
            s.running = true, s.script = script, s.outcome = Outcome::open, s.goal = 0;
            lastMission = mission, bits = now, saved = kept;
            tell(Kind::started, int(s.start));
        }
        see(m, fe);
        if (!s.running) {
            if (mission != lastMission) s.attempt = 0;
            return {out.data(), outCount};
        }
        for (int n = 0; n < ownSteps; n += 8) {
            const uint8_t up = uint8_t(now[size_t(n / 8)] & ~bits[size_t(n / 8)]);
            for (int k = 0; up && k < 8; ++k) if (up >> (7 - k) & 1) tell(Kind::step, n + k);
        }
        if (sawKept && kept && keptMission == mission && (kept != saved)) tell(Kind::checkpoint, place);
        if (sawKept) saved = kept;
        if (text.number > failedText && text.number != s.goal) s.goal = text.number, tell(Kind::goal, text.number);
        if (s.outcome == Outcome::open) {
            for (const int n : {common::won, common::wonWay, common::wonShown}) if (s.outcome == Outcome::open && bit(now, n))
                s.outcome = Outcome::succeeded, tell(Kind::succeeded, n);
            for (const int n : {common::lost, common::losing, common::lostShown, common::lostShownToo}) if (s.outcome == Outcome::open && bit(now, n))
                s.outcome = Outcome::failed, tell(Kind::failed, n);
        }
        bits = now;
        return {out.data(), outCount};
    }
    [[nodiscard]] const State& now() const noexcept { return s; }
    // Is an event of the running mission done? Also true for those from before a checkpoint.
    [[nodiscard]] bool done(int number) const noexcept { return s.running && bit(bits, number); }
    [[nodiscard]] uint32_t dropped() const noexcept { return lost; }
};

// The page of the game at the end of a mission: RESULT, or the menu of MISSION FAILED. Neither pauses anything, and the machine
// may still count as driven behind it. Without a mission's script, in the garage too, there is none. After a load the flags of
// the last try can stand for a moment more: only what comes up under the eyes of this class is a page.
class FinalPage {
    uint64_t at{};
    bool fresh{}, up{};   // fresh: both flags have been seen off in this world
public:
    static constexpr uint64_t every = 100;   // ms
    [[nodiscard]] bool step(const mem::Memory& m, uint64_t ms, bool loading) noexcept {
        if (loading) return fresh = up = false;
        if (at && ms - at < every) return up;
        at = ms;
        const auto game = mem::ptr(m, m.base() + rva::GameMan), run = mem::ptr(m, m.base() + rva::Running);
        int32_t mission{garage};
        uint32_t block{};
        const int script = game && run && mem::get(m, game + off::Mission, mission) && mission != garage && mem::get(m, run + off::Script, block) ? scriptOf(block) : 0;
        if (!script) return fresh = up = false;
        const auto f = Flags::open(m);
        const auto won = f ? f->get(m, flagOf(script, common::wonPage)) : std::nullopt, lost = f ? f->get(m, flagOf(script, common::lostPage)) : std::nullopt;
        if (!won || !lost) return up;   // unreadable for a moment: as it was
        const bool on = *won || *lost;
        fresh |= !on;
        up = on && fresh;
        return up;
    }
    // This mission says when its page opens, and has not said it yet.
    [[nodiscard]] bool tells() const noexcept { return fresh && !up; }
};

[[nodiscard]] constexpr const char* name(Kind k) noexcept {
    switch (k) {
    case Kind::started: return "started";       case Kind::goal: return "goal";
    case Kind::step: return "step";             case Kind::checkpoint: return "checkpoint";
    case Kind::succeeded: return "succeeded";   case Kind::failed: return "failed";
    case Kind::abandoned: return "abandoned";   case Kind::restarting: return "restarting";
    case Kind::boss: return "boss";             case Kind::bossGone: return "boss gone";
    default: return "ended";
    }
}

}  // namespace ac6::progress
