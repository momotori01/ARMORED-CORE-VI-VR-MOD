#pragma once
// Which depth views show the game's shadow maps, by their place in the descriptor heap.
//
// The replay had 64 numbers for them and used each once: a place that showed something else later on lost its number for good, and
// one that became a shadow map again took a new one. After enough of that no map was known any more, and all of them were drawn for
// the second eye again: slower, with nothing in the log. Here a number that is free is used again, and when all are taken the
// oldest gives way: the game may have dropped a whole heap, of which nobody tells. A map that is forgotten is only drawn twice.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace ac6::shadowviews {
class Views {
public:
    static constexpr int most = 64;
private:
    std::array<std::atomic<uint64_t>, most> at{};   // 0: free
    std::array<uint64_t, most> age{};               // the writer's
    std::atomic<int> used{};                        // of `at`, from the first
    uint64_t turn{};
    std::atomic<uint32_t> pushed{};
public:
    // Any recording thread.
    [[nodiscard]] bool has(uint64_t view) const noexcept {
        if (!view) return false;
        const int n = used.load(std::memory_order_acquire);
        for (int i = 0; i < n; ++i) if (at[size_t(i)].load(std::memory_order_relaxed) == view) return true;
        return false;
    }
    // A view was made at this place: of a shadow map, or of something else. One caller at a time.
    void note(uint64_t view, bool shadow) noexcept {
        if (!view) return;
        const int n = used.load(std::memory_order_relaxed);
        int free = -1, old = 0;
        for (int i = 0; i < n; ++i) {
            const uint64_t x = at[size_t(i)].load(std::memory_order_relaxed);
            if (x == view) {
                if (shadow) age[size_t(i)] = ++turn; else at[size_t(i)].store(0, std::memory_order_relaxed);
                return;
            }
            if (!x && free < 0) free = i;
            if (age[size_t(i)] < age[size_t(old)]) old = i;
        }
        if (!shadow) return;
        int to = free;
        if (to < 0 && n < most) to = n;
        if (to < 0) { to = old; pushed.fetch_add(1, std::memory_order_relaxed); }
        age[size_t(to)] = ++turn;
        at[size_t(to)].store(view, std::memory_order_release);
        if (to == n) used.store(n + 1, std::memory_order_release);
    }
    [[nodiscard]] int count() const noexcept { return int(std::count_if(at.begin(), at.end(), [](const auto& x) { return x.load(std::memory_order_relaxed) != 0; })); }
    // How many had to give way since the start.
    [[nodiscard]] uint32_t gave() const noexcept { return pushed.load(std::memory_order_relaxed); }
};
inline Views views;
}  // namespace ac6::shadowviews
