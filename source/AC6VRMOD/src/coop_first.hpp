#pragma once
// Friends whose saves are new begin the story together (BACKLOG 206, docs/coop_first.md).
//
// A new save goes from the title straight into its first mission: there is no garage to meet in. So the lobby is also
// there at the title and in that mission, and the common sortie begins the mission again from its beginning, at the same
// time on all PCs. Who has a garage goes out of it as always (Trip).
//
//   Again     what the pause menu runs behind "restart the mission" and "yes": 0x140B00660. How the mission counts stays as
//             it was: for a new save it is its own one, and winning it is kept.
//   Journey   Trip and Again as one: where this PC is, and its way into a mission of the lobby.
//
// Nothing of the game is changed. ask(), watch() and where() on the presenting thread, the two work() on the game's.
#include "coop_sortie_native.hpp"

namespace ac6::coopsortie {
class Again {
public:
    using Call = bool (*)();
    static constexpr uint32_t kRestart = 0xB00660;             // bool(): the mission of the moment, from its beginning
    [[nodiscard]] static Call game(const mem::Memory& m) noexcept {
        constexpr mem::Signature code{kRestart, 16, {0x40, 0x53, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0xC7, 0x44, 0x24, 0x28, 0xFE, 0xFF, 0xFF}};
        return mem::supported(m) && mem::matches(m, code) ? reinterpret_cast<Call>(m.base() + kRestart) : nullptr;
    }
    explicit Again(Call c) noexcept : call(c) {}
    // False: another version of the game, or on the way already.
    bool ask(int32_t mission) noexcept {
        if (!call || mission <= 0 || step.load(std::memory_order_acquire) != Step::Idle) return false;
        wanted.store(mission, std::memory_order_relaxed);
        answered.store(-1, std::memory_order_relaxed);
        ++count;
        since = now;
        step.store(Step::Asked, std::memory_order_release);
        return true;
    }
    // In the update of the own AC, in a mission.
    void work(const mem::Memory& m) noexcept {
        auto is = Step::Asked;
        if (step.load(std::memory_order_acquire) != is) return;
        const auto game = mem::ptr(m, m.base() + rva::GameMan);
        int32_t request{}, mission{};
        // Another world is asked for already, or it is another mission: then this one is off.
        const bool free = game && mem::get(m, game + off::Game_Request, request) && mem::get(m, game + off::Game_Mission, mission) &&
                          request == -1 && mission == wanted.load(std::memory_order_relaxed);
        if (!step.compare_exchange_strong(is, Step::Calling)) return;
        const bool taken = free && call();
        answered.store(!free ? 2 : taken ? 1 : 0, std::memory_order_relaxed);
        step.store(free ? Step::Called : Step::Idle, std::memory_order_release);
    }
    // Once per frame. `loading`: the world of the own AC is being made.
    void watch(bool loading, uint64_t ms) noexcept {
        now = ms;
        switch (step.load(std::memory_order_acquire)) {
        case Step::Asked:
            if (auto is = Step::Asked; ms - since > kAnswer) step.compare_exchange_strong(is, Step::Idle);
            break;
        case Step::Called:                                     // what it says is not known for certain: the load is the proof
            if (loading || ms - since > kBegins) step.store(Step::Idle, std::memory_order_release);
            break;
        case Step::Idle: case Step::Calling: break;
        }
    }
    [[nodiscard]] bool under() const noexcept { return step.load(std::memory_order_acquire) != Step::Idle; }
    // For the log. said: -1 the game has not come by, 1 it said yes, 0 it said no, 2 not asked: another world, or another mission.
    struct Told { unsigned asked{}; int32_t said{-1}; bool operator==(const Told&) const = default; };
    [[nodiscard]] Told tell() const noexcept { return {count, answered.load(std::memory_order_relaxed)}; }
private:
    enum class Step : uint8_t { Idle, Asked, Calling, Called };
    static constexpr uint64_t kAnswer = 3000, kBegins = 10000;
    const Call call;
    std::atomic<Step> step{};
    std::atomic<int32_t> wanted{}, answered{-1};
    unsigned count{};
    uint64_t now{}, since{};
};

// Does the mission of the moment count as a replay? The same byte as Choice::replay.
[[nodiscard]] inline bool replays(const mem::Memory& m) noexcept {
    const auto game = mem::ptr(m, m.base() + rva::GameMan);
    return game && mem::getOr(m, game + off::Game_Replay, uint8_t{0}) != 0;
}

class Journey {
public:
    static constexpr uint64_t kTitle = 500;                    // ms without a mission: between two worlds there is none for a moment
    struct Now {
        std::optional<bool> garage;                            // as Trip::watch() has it; empty while that cannot be read
        int32_t mission{-1};                                   // GameMan's, -1 from the start of the game until the first map. Back at the
                                                               // title it is still that of the map before, and the load does not end
        bool loading{}, plays{};                               // plays: the world runs, without a film
        bool list{};                                           // the title's own list stands (coop_title.hpp)
    };
    Journey(Start s, Again::Call c) noexcept : trip(s), again(c) {}
    bool ask(int32_t mission) noexcept {
        const auto at = where();
        return at == Where::Own ? mission == kFirstMission && again.ask(mission) : at != Where::Title && trip.ask(mission);
    }
    void work(const mem::Memory& m) noexcept { trip.work(m); }       // in the garage
    void workOut(const mem::Memory& m) noexcept { again.work(m); }   // in a mission
    void watch(const Now& n, uint64_t ms) noexcept {
        trip.watch(n.garage, ms);
        again.watch(n.loading, ms);
        // Asked for out of the garage, the game calls itself by the new mission before it leaves.
        if (n.mission != kFirstMission) first = false; else if (n.loading || title) first = true;
        if (n.mission > 0) titleAt = 0; else if (!titleAt) titleAt = ms;
        title = n.list || (titleAt && ms - titleAt >= kTitle);
        plays = n.plays && !n.loading;
    }
    [[nodiscard]] Where where() const noexcept {
        const auto at = trip.where();
        if (at == Where::Asked || again.under()) return Where::Asked;
        if (title) return Where::Title;                        // first: the garage may have gone while nothing could be read
        return at == Where::Garage ? at : !first ? Where::Away : plays ? Where::Own : Where::Busy;
    }
    [[nodiscard]] bool begins() const noexcept { return again.under(); }
    [[nodiscard]] Trip::Told tell() const noexcept { return trip.tell(); }
    [[nodiscard]] Again::Told tellAgain() const noexcept { return again.tell(); }
private:
    Trip trip;
    Again again;
    uint64_t titleAt{};
    bool title{}, first{}, plays{};
};
}  // namespace ac6::coopsortie
