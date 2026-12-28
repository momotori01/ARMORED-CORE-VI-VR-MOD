#pragma once
// A squad begins a mission at the same moment (BACKLOG 216; the user, 2026-12-27: "a black picture until the mission begins would do,
// if only we are together"). Whoever has loaded it stays behind the game's own loading picture until all the others have loaded it, too.
// Then the world begins on every PC, with the film at its start. The same after "again" and "from the checkpoint". This takes the place
// of the wait in the dark cabin after the film (203, coop_start_wait.hpp), which is left for a game in which this cannot be done.
// docs/coop_game_link.md, the section on 216.
//
//   Gate    who is waited for, and until when. Pure.
//   Stage   holds the game (1.09.0.0): MoveMapStep has a list of its 20 stages in .data, each a function and its name. Number 16,
//           STEP_TexStabilizeWait, is called in every update until the textures are there, and only then the world runs (17). It begins with
//           a byte of the step, +0x163: not 0 means "not in this update", and takes it back (0x141270480). Here that byte is set before
//           each call for as long as somebody is missing. The rest of the stage goes on as always. No code is changed.
//
// Not waited for: who has left the lobby, has not been heard for kSilent, or stays somewhere else for kElsewhere after this PC has gone out:
// in the garage, in another mission, or in the world of the try before. Nobody waits longer than kLongest; who has waited so long takes all
// with him who wait there. On the evening of 2026-12-27 the four PCs were 0.2 to 9 s apart.
//
// step(), open(), packet(), said(): one thread. hear() may come from another one. Stage::run(): the game's thread.
#include "ac6_mem.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ac6::coopgate {
inline constexpr uint8_t kGate = 0x60, kVersion = 1;           // the first two bytes (build/tmp/ws-coop/PACKETS.md)
inline constexpr int32_t kGarage = 9001;

enum class State : uint8_t { loads, waits, through };          // through: its world runs
struct Here {
    State state{};
    int32_t mission{};                                         // of the last world that was loaded
    uint32_t visit{};                                          // another number for every world, and another one with every start of the game
    bool operator==(const Here&) const = default;
};
struct Word {
    enum class What : uint8_t { arrived, there, silent, elsewhere, left, all, with, longest, nobody };
    What what{};
    uint64_t pilot{};                                          // there .. left, with
    std::vector<uint64_t> of;                                  // arrived, with, longest: who is missing
    uint64_t after{};                                          // ms since this PC had loaded it
    int32_t mission{};
};
// `tag`: the four digits the log has for a pilot. No names, no numbers of Steam.
template<class Tag> [[nodiscard]] std::string line(const Word& w, Tag&& tag) {
    const auto who = [&](uint64_t id) { char b[8]{}; std::snprintf(b, sizeof b, "%04X", unsigned(tag(id)) & 0xFFFFu); return std::string(b); };
    std::string of;
    for (const auto id : w.of) of += (of.empty() ? "" : ",") + who(id);
    if (of.empty()) of = "none";
    const auto after = " after=" + std::to_string(w.after);
    using enum Word::What;
    switch (w.what) {
    case arrived: return "loaded mission=" + std::to_string(w.mission) + " waits for=" + of;
    case there: return who(w.pilot) + " has loaded it" + after;
    case silent: return who(w.pilot) + " is not heard any more" + after;
    case elsewhere: return who(w.pilot) + " is somewhere else" + after;
    case left: return who(w.pilot) + " has left" + after;
    case all: return "begins" + after + " all there";
    case with: return "begins" + after + " with " + who(w.pilot) + ", without=" + of;
    case longest: return "begins" + after + " the longest, without=" + of;
    default: return "begins" + after + " nobody else";
    }
}

class Gate {
public:
    static constexpr uint64_t kLongest = 30000;                // ms after the own load. The user's number for 203
    static constexpr uint64_t kSilent = 10000;                 // ms without a packet. A PC that loads is still heard (at most 2.4 s without, 12-26)
    static constexpr uint64_t kElsewhere = 6000;               // ms: the word to go out, or to begin again, has long come through
    static constexpr uint64_t kEvery = 500, kSoon = 60;        // ms between two packets; right after a change
    static constexpr unsigned kAgain = 6;
    static constexpr size_t kSize = 16;

    // Every frame. `all`: the others of this sortie who are still in the lobby.
    template<class Ids> void step(const Here& h, const Ids& all, uint64_t ms) {
        const std::scoped_lock hold(lock);
        time = ms;
        for (auto& [id, p] : pilots) {                         // also what came while this PC stood still
            if (std::exchange(p.spoke, false)) p.heard = std::max<uint64_t>(ms, 1);
            if (std::exchange(p.moved, false)) p.since = ms;
        }
        if (own.state != State::loads && (h.state == State::loads || h.visit != own.visit)) {   // the own world goes
            left = ms;
            for (auto& [id, p] : pilots) if (p.told && p.told->state != State::waits) p.before = p.told->visit;   // he who waits is ahead
        }
        const bool arrives = h.state == State::waits && h.visit != at;
        if (arrives) at = h.visit, since = ms, opened = false, last = {};
        if (h.state == State::waits && !opened) look(h, all, ms, arrives);
        if (!(h == own) || !serial) own = h, ++serial, again = kAgain, next = 0;
    }
    // The world of that visit may begin.
    [[nodiscard]] bool open(uint32_t visit) const { const std::scoped_lock hold(lock); return opened && at == visit; }
    // For all the others, when it is time for one.
    [[nodiscard]] std::optional<std::array<uint8_t, kSize>> packet() {
        const std::scoped_lock hold(lock);
        if (!serial || time < next) return {};
        next = time + (again ? kSoon : kEvery);
        if (again) --again;                                    // some of them may get lost on the way
        std::array<uint8_t, kSize> b{kGate, kVersion, uint8_t(own.state)};
        std::memcpy(b.data() + 4, &own.mission, 4);
        std::memcpy(b.data() + 8, &own.visit, 4);
        std::memcpy(b.data() + 12, &serial, 4);
        return b;
    }
    // Every packet of `id`, over a connection that proves it: it is there, whatever the packet is. True: it was one of these.
    bool hear(uint64_t id, std::span<const uint8_t> b) {
        const std::scoped_lock hold(lock);
        auto& p = pilots[id];
        const auto now = std::max<uint64_t>(time, 1);
        const bool late = p.heard && now - std::min(now, p.heard) > kSilent;
        p.spoke = true;
        if (b.size() != kSize || b[0] != kGate || b[1] != kVersion || b[2] > uint8_t(State::through)) return false;
        Here is{State(b[2])};
        uint32_t n{};
        std::memcpy(&is.mission, b.data() + 4, 4);
        std::memcpy(&is.visit, b.data() + 8, 4);
        std::memcpy(&n, b.data() + 12, 4);
        // Overtaken on the way. After a silence every number is good: that program may have been started again.
        if (p.told && !late && int32_t(n - p.serial) < 0) return true;
        p.moved = p.moved || !p.told || !(*p.told == is);
        p.told = is, p.serial = n;
        return true;
    }
    // What happened since the last call, for the log.
    [[nodiscard]] std::vector<Word> said() { const std::scoped_lock hold(lock); return std::exchange(words, {}); }

private:
    struct Pilot {
        std::optional<Here> told;
        uint32_t serial{};
        uint32_t before{};                                     // his world when the own last one went: he is not there as long as he is in that
        uint64_t heard{}, since{};                             // since: where he is now
        bool spoke{}, moved{};                                 // since the last step()
    };
    template<class Ids> void look(const Here& h, const Ids& all, uint64_t ms, bool arrives) {
        std::vector<uint64_t> missing;
        std::map<uint64_t, Word::What> why;
        std::optional<uint64_t> gone;                          // somebody whose world runs already
        for (const uint64_t id : all) {
            auto& p = pilots[id];
            const bool there = p.told && p.told->state != State::loads && p.told->mission == h.mission && p.told->visit != p.before;
            if (there) {
                why[id] = Word::What::there;
                if (p.told->state == State::through) gone = id;
                continue;
            }
            const auto quiet = ms - std::min(ms, p.heard ? p.heard : since);
            const bool away = p.told && p.told->state != State::loads && ms - std::min(ms, std::max(p.since, left)) >= kElsewhere;
            if (quiet > kSilent) why[id] = Word::What::silent;
            else if (away) why[id] = Word::What::elsewhere;
            else missing.push_back(id);
        }
        const auto after = ms - since;
        const bool crew = !all.empty() || !last.empty();
        if (arrives && crew) say({.what = Word::What::arrived, .of = missing, .mission = h.mission});
        else for (const auto id : last) if (std::find(missing.begin(), missing.end(), id) == missing.end()) {
            const auto w = why.find(id);
            say({.what = w == why.end() ? Word::What::left : w->second, .pilot = id, .after = after});
        }
        last = missing;
        Word::What how{};
        if (missing.empty()) how = why.empty() ? Word::What::nobody : Word::What::all;
        else if (gone) how = Word::What::with;
        else if (after >= kLongest) how = Word::What::longest;
        else return;
        opened = true;
        if (crew) say({.what = how, .pilot = gone.value_or(0), .of = missing, .after = after});
    }
    void say(Word w) { if (words.size() < 64) words.push_back(std::move(w)); }

    mutable std::mutex lock;
    Here own;
    uint32_t at{}, serial{};                                   // at: the visit that is waited in
    bool opened{};
    unsigned again{};
    uint64_t time{}, next{}, since{}, left{};                  // left: the own last world was gone
    std::map<uint64_t, Pilot> pilots;
    std::vector<uint64_t> last;                                // who was missing in the frame before
    std::vector<Word> words;
};

namespace rva {
    inline constexpr uint32_t Stages = 0x4E19B00;              // of MoveMapStep: 20 times a function and its name
    inline constexpr uint32_t Wait = 0x1270350;                // STEP_TexStabilizeWait
}
namespace off {
    inline constexpr uint32_t Step_Next = 0x4C;                // int32: the stage of the next update
    inline constexpr uint32_t Step_Mission = 0xE8;             // int32
    inline constexpr uint32_t Step_NotYet = 0x163;             // byte
}
inline constexpr int32_t kWait = 16;
// The list is data of the program itself (.data, which it may write). mem::ProcessMemory writes nothing there, for good reasons: until
// 2026-12-27 it was given to Stage, and nobody was ever held. So Stage asks for a memory that writes that one place of the list, too.
struct Table : mem::Memory {
    [[nodiscard]] static bool cell(uintptr_t base, uintptr_t address, size_t size) noexcept { return base && size == 8 && address == base + rva::Stages + 16u * kWait; }
protected:
    ~Table() = default;
};
#ifndef AC6_MEM_NO_WINDOWS
struct GameTable final : Table {
    bool read(uintptr_t address, void* out, size_t size) const noexcept override { return mem::process().read(address, out, size); }
    bool write(uintptr_t address, const void* in, size_t size) const noexcept override {
        return cell(base(), address, size) ? mem::detail::guardedCopy(reinterpret_cast<void*>(address), in, size) : mem::process().write(address, in, size);
    }
    uintptr_t base() const noexcept override { return mem::process().base(); }
};
[[nodiscard]] inline const GameTable& gameTable() noexcept { static const GameTable t; return t; }
#endif

// One in a program. Says nothing and holds nobody before attach() and without expects().
class Stage {
public:
    using Run = void (*)(void* step, const void* seconds);
    static constexpr uint64_t kFresh = 10000;                  // ms: said again in every picture. Nobody stays here because our side is gone
    static constexpr uint64_t kHard = Gate::kLongest + 10000;
    // `first`: where the numbers of the visits begin, another one with every start of the game. `in`: what is called in the place of `wait`.
    [[nodiscard]] bool attach(const Table& memory, Run in, uint32_t first) {
        constexpr mem::Signature code{rva::Wait, 16, {0x48, 0x8B, 0xC4, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D}};
        const auto place = memory.base() + rva::Stages + 16u * kWait;
        uint64_t is{};
        if (wait || !in) return false;
        why_ = !mem::supported(memory) || !mem::matches(memory, code) ? Why::version : !mem::get(memory, place, is) ? Why::unread : !is ? Why::early :
               is != memory.base() + rva::Wait ? Why::other : Why::refused;
        if (why_ != Why::refused) return false;
        m = &memory;
        visits.store(first ? first : 1, std::memory_order_relaxed);
        wait = reinterpret_cast<Run>(is);
        if (mem::put(memory, place, uint64_t(reinterpret_cast<uintptr_t>(in)))) { why_ = Why::held; return true; }
        wait = nullptr;
        return false;
    }
    // What came of attach(). early: the list is not filled yet, and it is worth asking again. The rest stays as it is.
    enum class Why : uint8_t { early, held, version, unread, other, refused };
    [[nodiscard]] Why why() const noexcept { return why_; }
    // The game closes: its own function again.
    void release() noexcept { if (wait) (void)mem::put(*m, m->base() + rva::Stages + 16u * kWait, uint64_t(m->base() + rva::Wait)); }
    [[nodiscard]] bool attached() const noexcept { return wait != nullptr; }
    // In every update of that stage, on the game's thread.
    void run(void* step, const void* seconds, uint64_t ms) noexcept {
        const auto at = reinterpret_cast<uintptr_t>(step);
        if (!inside.load(std::memory_order_relaxed)) {
            since = ms;
            mission_.store(mem::getOr(*m, at + off::Step_Mission, int32_t{}), std::memory_order_relaxed);
            visits.fetch_add(1, std::memory_order_relaxed);
            inside.store(true, std::memory_order_release);
        }
        const auto word = expected.load(std::memory_order_acquire);
        const bool holds = mission_.load(std::memory_order_relaxed) != kGarage && word && ms - std::min(ms, word) < kFresh && ms - since < kHard &&
                           let.load(std::memory_order_acquire) != visits.load(std::memory_order_relaxed);
        if (holds) (void)mem::put(*m, at + off::Step_NotYet, uint8_t{1});
        wait(step, seconds);
        if (mem::getOr(*m, at + off::Step_Next, int32_t{-1}) != kWait) inside.store(false, std::memory_order_release);
    }
    // The rest: on our side, once a picture. `now`: the stage the map is in (world_ends.hpp), -1 if there is none.
    [[nodiscard]] Here here(int32_t now) noexcept {
        if (now > kWait || (now >= 0 && now < kWait - 1)) inside.store(false, std::memory_order_release);   // also if it was called off
        const bool is = inside.load(std::memory_order_acquire);
        return {is ? State::waits : now == kWait + 1 ? State::through : State::loads, mission_.load(std::memory_order_relaxed), visits.load(std::memory_order_relaxed)};
    }
    // Is there anybody to wait for? ms: as run() has it.
    void expects(bool on, uint64_t ms) noexcept { expected.store(on ? std::max<uint64_t>(ms, 1) : 0, std::memory_order_release); }
    void open(uint32_t visit) noexcept { let.store(visit, std::memory_order_release); }

private:
    const Table* m{};
    Why why_{};
    Run wait{};
    uint64_t since{};                                          // the game's thread only
    std::atomic<bool> inside{};
    std::atomic<int32_t> mission_{};
    std::atomic<uint32_t> visits{}, let{};
    std::atomic<uint64_t> expected{};
};
}  // namespace ac6::coopgate
