#pragma once
// What the PCs of a squad write into their own logs so that somebody can lay them side by side afterwards. Nothing of it is
// sent to anybody.
//
//   mark    the same six characters on every PC of one lobby, others for every lobby
//   tag     the same four characters for one pilot on every PC of that lobby
//
// Both are made from Steam's numbers and do not give them back: no name, no number and no address gets into the log.
//
// The clocks: a packet of movement has the time of its sender (coop_partner_stream.hpp). `lag` is the own clock minus that
// one, for the packet that was fastest. Half of the difference between the two PCs' lags is how far their clocks are apart,
// the sum of both is the way there and back.
#include <cstdint>
#include <utility>
#include <vector>

namespace ac6::cooprecord {
[[nodiscard]] constexpr uint64_t mixed(uint64_t h) noexcept {
    h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ULL;
    h = (h ^ (h >> 27)) * 0x94D049BB133111EBULL;
    return h ^ (h >> 31);
}
[[nodiscard]] constexpr uint32_t mark(uint64_t room) noexcept {
    const auto h = uint32_t(mixed(room + 0x9E3779B97F4A7C15ULL) & 0xFFFFFF);
    return !room ? 0 : h ? h : 1;
}
[[nodiscard]] constexpr uint32_t tag(uint64_t room, uint64_t pilot) noexcept {
    const auto h = uint32_t(mixed(mixed(room + 0x9E3779B97F4A7C15ULL) + pilot) & 0xFFFF);
    return !room || !pilot ? 0 : h ? h : 1;
}
struct Lobby {
    uint64_t room{}, self{}, host{};
    std::vector<uint64_t> others;
    bool operator==(const Lobby&) const = default;
};
// A line whenever the lobby is another one, or other pilots are in it, and every ten minutes: the first one at once.
class Due {
public:
    static constexpr uint64_t kAgain = 600000;
    [[nodiscard]] bool step(Lobby now, uint64_t ms) {
        if (said && now == last && ms - at < kAgain) return false;
        said = true;
        at = ms;
        last = std::move(now);
        return true;
    }
private:
    Lobby last;
    uint64_t at{};
    bool said{};
};
}  // namespace ac6::cooprecord
