#pragma once
// Leaves the garage for a mission the way the game does it when its own question "sortie?" is answered with yes
// (AC6 1.09.0.0, docs/coop_game_link.md chapter 3). Two calls on the game's thread; nothing of the game is changed.
// The same functions start story missions and AC TEST. The first one is what the menu runs before it asks: without it
// the map of the mission loads, and the game goes on as if it were the garage (run sortie-1, 2026-12-23): no enemies,
// no pause menu, and nothing that asks for the number of the mission works.
#include "ac6_mem.hpp"
#include <atomic>
#include <optional>
#include <vector>

namespace ac6::coopsortie {
namespace rva {
    constexpr uint32_t GameMan   = 0x4E140B0;
    constexpr uint32_t Prepared  = 0xD56CC0;   // void(Choice*): which mission it is now, and how it counts
    constexpr uint32_t Current   = 0xB90AC0;   // void(int32 mission): GameMan +0x1C. The first thing Prepared runs
    constexpr uint32_t Confirmed = 0xD4BAE0;   // void(const int32_t* mission): what the answer yes runs
}
namespace off {
    constexpr uint32_t Game_Request = 0x18;    // int32, -1; the mission asked for, until its load begins
    constexpr uint32_t Game_Mission = 0x1C;    // int32, the mission the game is in, the garage 9001
    constexpr uint32_t Game_Begun   = 0x20;    // bool; the first call clears it
    constexpr uint32_t Game_Other   = 0xEBE;   // bool, Choice::other
    constexpr uint32_t Game_Replay  = 0xEBF;   // bool, Choice::replay
}
// The function object of that step, as its menu makes it.
struct Choice {
    uint64_t table{};                          // not looked at by the function
    int32_t mission{};
    uint8_t other{};                           // GameMan +0xEBE: 0 in every list of the menu until its page is switched
    uint8_t replay{};                          // GameMan +0xEBF: 1 from REPLAY MISSION (0x140E9FEA0): a rank and no new parts at the end
    uint16_t rest{};
};
static_assert(sizeof(Choice) == 16);
using Prepared = void (*)(Choice*);
using Confirmed = void (*)(const int32_t* mission);
struct Start {
    Prepared prepare{};
    Confirmed yes{};
    [[nodiscard]] explicit operator bool() const noexcept { return prepare && yes; }
};
[[nodiscard]] inline Start gameStart(const mem::Memory& m) noexcept {
    constexpr mem::Signature code[]{
        // push rbx ; sub rsp,20 ; mov rbx,rcx ; mov ecx,[rcx+8]
        {rva::Prepared, 12, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x8B, 0x49, 0x08}},
        // call Current
        {rva::Prepared + 0xC, 5, {0xE8, 0xEF, 0x9D, 0xE3, 0xFF}},
        // cmp byte [rbx+C],1 ; sete cl
        {rva::Prepared + 0x18, 7, {0x80, 0x7B, 0x0C, 0x01, 0x0F, 0x94, 0xC1}},
        // movzx ecx,byte [rbx+D]
        {rva::Prepared + 0x24, 4, {0x0F, 0xB6, 0x4B, 0x0D}},
        // mov [rax+1C],ecx ; ret
        {rva::Current + 7, 4, {0x89, 0x48, 0x1C, 0xC3}},
        // sub rsp,58 ; mov rax,[rip+cookie]
        {rva::Confirmed, 7, {0x48, 0x83, 0xEC, 0x58, 0x48, 0x8B, 0x05}},
        // mov ecx,[rcx] ; lea rdx,[rsp+30] ; xor eax,eax ; xor r8d,r8d
        {rva::Confirmed + 0x13, 12, {0x8B, 0x09, 0x48, 0x8D, 0x54, 0x24, 0x30, 0x33, 0xC0, 0x45, 0x33, 0xC0}},
        // call StartMission (exe+0xB057C0)
        {rva::Confirmed + 0x40, 5, {0xE8, 0x9B, 0x9C, 0xDB, 0xFF}},
    };
    if (!mem::supported(m)) return {};
    for (const auto& c : code) if (!mem::matches(m, c)) return {};
    return {reinterpret_cast<Prepared>(m.base() + rva::Prepared), reinterpret_cast<Confirmed>(m.base() + rva::Confirmed)};
}

// What the loaded save says about its missions (read only; the game asks the same table in exe+0x10D4410).
struct Marks {
    static constexpr uint32_t kTable = 0x4E17078;     // -> {rows*, uint32 count}
    static constexpr uint8_t kOpen = 1, kDone = 2, kShut = 4;   // kShut: the story has gone another way (0x1410D51C0)
    struct Row { uint8_t bits; uint8_t pad[3]; int32_t mission; };
    static_assert(sizeof(Row) == 8);
    std::vector<Row> rows;
    // Empty: the table is not there, or is not one.
    [[nodiscard]] static std::optional<Marks> read(const mem::Memory& m) {
        const auto table = mem::ptr(m, m.base() + kTable);
        const auto first = table ? mem::ptr(m, table) : 0;
        uint32_t n{};
        if (!first || !mem::get(m, table + 8, n) || !n || n > 4096) return std::nullopt;
        Marks out;
        out.rows.resize(n);
        if (!m.read(first, out.rows.data(), n * sizeof(Row))) return std::nullopt;
        return out;
    }
    [[nodiscard]] bool has(int32_t mission, uint8_t bit) const noexcept {
        for (const auto& r : rows) if (r.mission == mission) return r.bits & bit;
        return false;
    }
    // What the menu offers under MISSION (0x1410D3F70).
    [[nodiscard]] bool next(int32_t mission) const noexcept { return has(mission, kOpen) && !has(mission, kDone) && !has(mission, kShut); }
    [[nodiscard]] size_t count(uint8_t bit) const noexcept {
        size_t n = 0;
        for (const auto& r : rows) n += r.mission && (r.bits & bit);
        return n;
    }
};

// What the menu offers under MISSION is open in the own save, not done and not shut by the story. Any other one goes out the
// way REPLAY MISSION does it: the game then keeps the clear (0x1410D4820) and the flags of the story, 6000 to 6999 and
// 8000 to 8999 (0x140AD4DD0, asked by all of its writers), out of the save.
inline constexpr int32_t kAcTest = 9100;
[[nodiscard]] inline bool asReplay(const std::optional<Marks>& marks, int32_t mission) noexcept {
    return mission != kAcTest && (!marks || !marks->next(mission));
}

// The one mission a new save begins with, before it has a garage.
inline constexpr int32_t kFirstMission = 2010;
// Asked: the game has not taken the request yet. The last three only with Journey (coop_first.hpp): at the title, or on the way
// to the first map; in the first mission, where it can begin again; there too, but it loads or shows a film.
enum class Where : uint8_t { Garage, Asked, Away, Title, Own, Busy };
// The own game's way out and back. ask() and watch() on the drawing thread, work() in the update of the AC that stands
// in the garage.
class Trip {
public:
    explicit Trip(Start start) noexcept : call(start) {}
    // False: not from here (no garage, on the way already, another version of the game).
    bool ask(int32_t mission) noexcept {
        if (!call || mission <= 0 || where() != Where::Garage) { told.denied = true; return false; }
        wanted.store(mission, std::memory_order_relaxed);
        answered.store(-1, std::memory_order_relaxed);
        ++told.asked;
        told.mission = mission;
        told.denied = false;
        since = now;
        left = false;
        step.store(Step::Asked, std::memory_order_release);
        return true;
    }
    void work(const mem::Memory& m) noexcept {
        auto is = Step::Asked;
        if (step.load(std::memory_order_acquire) != is) return;
        const int32_t mission = wanted.load(std::memory_order_relaxed);
        const auto game = mem::ptr(m, m.base() + rva::GameMan);
        const auto request = [&] {
            int32_t v{};
            return game && mem::get(m, game + off::Game_Request, v) ? std::optional(v) : std::nullopt;
        };
        const auto before = request();
        struct { int32_t mission; uint8_t begun, other, replay; } was{};   // all that the first call writes
        const bool known = game && mem::get(m, game + off::Game_Mission, was.mission) && mem::get(m, game + off::Game_Begun, was.begun) &&
                           mem::get(m, game + off::Game_Other, was.other) && mem::get(m, game + off::Game_Replay, was.replay);
        const bool free = before == -1 && known;
        // Taken back meanwhile, or the player has just confirmed a sortie: then this one is off.
        if (!step.compare_exchange_strong(is, Step::Calling)) return;
        if (free) {
            Choice c{0, mission, 0, asReplay(Marks::read(m), mission), 0};
            call.prepare(&c);
            call.yes(&mission);
        }
        const bool taken = free && request() == mission;
        if (free && !taken) {                          // still in the garage: as it was
            (void)mem::put(m, game + off::Game_Mission, was.mission);
            (void)mem::put(m, game + off::Game_Begun, was.begun);
            (void)mem::put(m, game + off::Game_Other, was.other);
            (void)mem::put(m, game + off::Game_Replay, was.replay);
        }
        found.store(before.value_or(-2), std::memory_order_relaxed);
        answered.store(free ? taken ? 1 : 0 : known ? 2 : 3, std::memory_order_relaxed);
        step.store(taken ? Step::Taken : Step::Idle, std::memory_order_release);
    }
    // For the log, on the present thread. said: -1 the game has not come by yet, 1 it goes, 0 the game did not take it, 2 another
    // sortie was asked for already (`before`), 3 not to be read. denied: asked for from somewhere else than the garage, and not begun.
    struct Told {
        unsigned asked{};
        int32_t mission{}, said{-1}, before{-1};
        bool denied{};
        bool operator==(const Told&) const = default;
    };
    [[nodiscard]] Told tell() const noexcept {
        auto t = told;
        t.said = answered.load(std::memory_order_relaxed);
        if (t.said >= 0) t.before = found.load(std::memory_order_relaxed);
        return t;
    }
    // Once per frame. `garage`: the garage is there and stands still; empty while that cannot be read.
    void watch(std::optional<bool> garage, uint64_t ms) noexcept {
        now = ms;
        if (!garage) { steady = ms; return; }
        if (*garage != seen) { seen = *garage; steady = ms; }
        if (ms - steady < kSteady) return;            // one odd reading is not a journey
        home = seen;
        switch (step.load(std::memory_order_acquire)) {
        case Step::Asked:
            if (auto is = Step::Asked; ms - since > kAnswer) step.compare_exchange_strong(is, Step::Idle);
            break;
        case Step::Taken:
            if (!home) left = true;
            else if (left || ms - since > kLeave) step.store(Step::Idle, std::memory_order_release);
            break;
        case Step::Idle: case Step::Calling: break;
        }
    }
    [[nodiscard]] Where where() const noexcept {
        switch (step.load(std::memory_order_acquire)) {
        case Step::Asked: case Step::Calling: return Where::Asked;
        case Step::Taken: return Where::Away;
        case Step::Idle: break;
        }
        return home ? Where::Garage : Where::Away;
    }
private:
    enum class Step : uint8_t { Idle, Asked, Calling, Taken };
    static constexpr uint64_t kSteady = 300, kAnswer = 3000, kLeave = 30000;
    const Start call;
    std::atomic<Step> step{};
    std::atomic<int32_t> wanted{}, answered{-1}, found{-1};
    Told told;
    uint64_t now{}, since{}, steady{};
    bool home{}, seen{}, left{};
};
}  // namespace ac6::coopsortie
