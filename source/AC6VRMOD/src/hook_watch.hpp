#pragma once
// Does the game still run through the places in its code that this MOD changed? It is known to put its own code back at some of them, at no certain time
// (scene_behind.hpp, 155), and nothing told of it: a part of the MOD was off from then on. This only looks and tells; nothing is put in again.
#include "ac6_mem.hpp"
#include <array>
#include <cstdint>

namespace ac6::hookwatch {
inline constexpr uint64_t kEvery = 1000;   // ms

class Watch {
    struct Site { uintptr_t at; uint64_t since; std::array<uint8_t, 5> ours; bool gone; };
    std::array<Site, 24> sites{};
    size_t count{};
    uint64_t next{};
public:
    [[nodiscard]] size_t size() const noexcept { return count; }
    // Right after the change: what stands there now is ours.
    bool add(const mem::Memory& m, uintptr_t at, uint64_t now) noexcept {
        if (count == sites.size()) return false;
        Site s{at, now, {}, false};
        if (!mem::get(m, at, s.ours)) return false;
        sites[count++] = s;
        return true;
    }
    // tell(place, ms since it was changed, true: gone / false: back)
    template<class Tell> void look(const mem::Memory& m, uint64_t now, Tell&& tell) {
        if (now < next) return;
        next = now + kEvery;
        for (size_t i = 0; i < count; ++i) {
            auto& s = sites[i];
            std::array<uint8_t, 5> is{};
            if (!mem::get(m, s.at, is)) continue;
            if (const bool gone = is != s.ours; gone != s.gone) { s.gone = gone; tell(s.at, now - s.since, gone); }
        }
    }
};
}  // namespace ac6::hookwatch
