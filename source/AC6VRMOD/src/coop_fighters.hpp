#pragma once
// How many pilots of a sortie can fight right now. The enemies' attacks are made for that number (coop_foes_trial.hpp,
// BACKLOG 61); this only counts. docs/coop_game_link.md chapter 5.
//
// Who counts: in this mission with the controls in hand once since it was loaded, not shot down, and heard. A film or the
// menu takes nobody out; a load does. Who is up again counts when the pilot has the controls again.
//
// Every PC tells all the others how it is, and what it counts. The host's count is everybody's as long as the host is
// heard and in the same mission, also while the host itself is down. Without the host everybody counts alone, from the same
// news. How things stand, not events: a lost packet costs half a second.
//
// Knows neither Steam nor the game. step(), packet() and hear() on one thread; now() on any.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <span>

namespace ac6::coopfighters {
inline constexpr uint8_t kFighters = 0x5A, kVersion = 1;       // the first two bytes
inline constexpr unsigned kMost = 4;

// What the enemies' side reads.
//   0      no sortie of the lobby: alone, or in the garage. As for one.
//   1..4   that many. 1 also while nobody can fight, and always 1 with DIFFICULTY SCALING off.
inline std::atomic<unsigned>& board() noexcept { static std::atomic<unsigned> n{}; return n; }
[[nodiscard]] inline unsigned now() noexcept { return board().load(std::memory_order_acquire); }
// crew, made for: SteamSquad::crew() and difficulty().
[[nodiscard]] constexpr unsigned shown(unsigned crew, unsigned madeFor, unsigned fighting) noexcept {
    return !crew ? 0 : madeFor <= 1 ? 1 : std::clamp(fighting, 1u, std::min(crew, kMost));
}

// The same number whatever DIFFICULTY SCALING says: shown() with kMost for `madeFor`. The strain of the enemies does not go by that
// choice (coop_foes_strain.hpp, guardMs).
inline std::atomic<unsigned>& ableBoard() noexcept { static std::atomic<unsigned> n{}; return n; }
[[nodiscard]] inline unsigned able() noexcept { return ableBoard().load(std::memory_order_acquire); }

struct Here {
    int32_t mission{};                                         // 0: none, or the garage
    uint64_t load{};                                           // another number after every load
    bool plays{};                                              // the pilot has the controls in this moment
    bool down{};
    bool host{};
};
class Fighters {
public:
    static constexpr uint64_t kEvery = 500, kSoon = 60;        // ms between two packets; right after a change
    static constexpr uint64_t kSilent = 5000;                  // ms without a packet: that connection is gone (lobby::kSilent)
    static constexpr size_t kSize = 12;
    // Every frame. `others`: the ids of the others on this sortie.
    template<class Ids> void step(const Here& h, const Ids& others, uint64_t ms) {
        time = ms;
        if (h.mission != here.mission || h.load != here.load || h.down) in = false;
        if (h.plays && !h.down && h.mission > 0) in = true;
        here = h;
        std::erase_if(pilots, [&](const auto& p) { return std::find(others.begin(), others.end(), p.first) == others.end(); });
        unsigned n = in;
        const Told* host = nullptr;
        for (const auto& [id, p] : pilots) {
            if (!heard(p) || p.mission != h.mission) continue;
            n += p.fights;
            if (p.host) host = &p;
        }
        n = h.mission > 0 ? std::min(n, kMost) : 0;
        count = !h.host && h.mission > 0 && host ? host->count : n;
        const Told is{h.mission, in, uint8_t(n)};
        if (is.mission != own.mission || is.fights != own.fights || is.count != own.count) {
            own = is;
            ++serial;
            again = 3;                                         // one of them may get lost on the way
            next = 0;
        }
    }
    // How many can fight, 0 to 4. 0 outside a mission.
    [[nodiscard]] unsigned total() const noexcept { return count; }
    [[nodiscard]] bool fights() const noexcept { return in; }   // this pilot
    // For all the others, when it is time for one.
    [[nodiscard]] std::optional<std::array<uint8_t, kSize>> packet() {
        if (!serial || time < next) return {};
        next = time + (again ? kSoon : kEvery);
        if (again) --again;
        std::array<uint8_t, kSize> b{kFighters, kVersion, uint8_t(own.fights), own.count};
        std::memcpy(b.data() + 4, &own.mission, 4);
        std::memcpy(b.data() + 8, &serial, 4);
        return b;
    }
    // A packet that `id` sent, over a connection that proves it. `host`: it is the host of the lobby. False: not one of these.
    bool hear(uint64_t id, bool host, std::span<const uint8_t> b) {
        if (b.size() != kSize || b[0] != kFighters || b[1] != kVersion || b[2] > 1 || b[3] > kMost) return false;
        Told p{0, b[2] == 1, b[3]};
        std::memcpy(&p.mission, b.data() + 4, 4);
        std::memcpy(&p.serial, b.data() + 8, 4);
        if (p.mission < 0) return false;
        auto& was = pilots[id];
        // Overtaken on the way. After a silence every number is good: that program may have been started again.
        if (was.at && heard(was) && int32_t(p.serial - was.serial) < 0) return true;
        p.at = std::max<uint64_t>(time, 1);
        p.host = host;
        was = p;
        return true;
    }
private:
    struct Told {
        int32_t mission{};
        bool fights{};
        uint8_t count{};
        uint32_t serial{};
        uint64_t at{};
        bool host{};
    };
    [[nodiscard]] bool heard(const Told& p) const noexcept { return p.at && time <= p.at + kSilent; }
    Here here;
    Told own;
    std::map<uint64_t, Told> pilots;
    bool in{};
    unsigned count{}, again{};
    uint32_t serial{};
    uint64_t time{}, next{};
};
}  // namespace ac6::coopfighters
