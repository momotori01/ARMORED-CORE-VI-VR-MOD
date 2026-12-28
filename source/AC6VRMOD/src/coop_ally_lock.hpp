#pragma once
// The switch for the lock on friends (ally_lock.hpp) between the pilots. Pure: no game memory, no Steam.
//
// Every packet of the movement carries the state of the switch, Word{turn, on}: a lost, late or doubled packet changes
// nothing, the next one says it again. A pilot who is not heard for a second counts as one whose switch is off.
#include "ally_lock.hpp"
#include <map>

namespace ac6::allylock {
struct Word {
    uint32_t turn{};
    bool on{};
    [[nodiscard]] static constexpr uint32_t of(const View& v) noexcept { return v.turn << 1 | uint32_t(v.on); }
    [[nodiscard]] static constexpr Word from(uint32_t w) noexcept { return {w >> 1, (w & 1) != 0}; }
};
// When the pilot of this PC is warned of another one: each time that one switches it on, also when it was on before this
// PC heard of it, but not again within kApart. Is it still on then, the warning comes late rather than never.
class News {
public:
    static constexpr uint64_t kApart = 10000;                    // ms: the alert stands 5 s, and then there is a while without
    [[nodiscard]] bool hear(uint64_t pilot, uint32_t word, uint64_t ms) {
        const auto w = Word::from(word);
        if (!w.on) return false;
        const auto [it, first] = last.try_emplace(pilot, Last{w.turn, ms});
        if (first) return true;
        if (it->second.turn == w.turn || ms - it->second.ms < kApart) return false;
        it->second = {w.turn, ms};
        return true;
    }
    void left(uint64_t pilot) { last.erase(pilot); }
    void clear() { last.clear(); }
private:
    struct Last { uint32_t turn{}; uint64_t ms{}; };
    std::map<uint64_t, Last> last;
};
// When the own switch goes back by itself. Every frame, with or without a squad.
class Keeper {
public:
    struct Now {
        uint64_t load{};                                         // another number after every load
        bool sortie{};                                           // a mission or an AC TEST, not the garage
        bool cabin{};                                            // the view with the cockpit
        bool down{};                                             // the own AC is shut down or destroyed
        bool operator==(const Now&) const = default;
    };
    // True: another sortie has begun.
    bool step(Board& board, const Now& now) {
        const bool other = now.load != load;
        load = now.load;
        if (other) board.quiet();
        if (other || !now.sortie || !now.cabin || now.down) board.off();
        return other;
    }
private:
    uint64_t load{};
};
}  // namespace ac6::allylock
