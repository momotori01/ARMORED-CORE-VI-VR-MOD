#pragma once
// "The AC may not be started yet": who is out of the film at the start of a mission first waits in the dark cabin for the friends
// (coop_start_wait.hpp says when). The one word between the squad and the cabin: the starter, its lamp, the pad and the keys ask here.
//
// Nothing else of the cabin waits: SYSTEM, the radio, the head and the hands work. And nothing is started when it is over: that is for
// the pilot to do.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>

namespace ac6::starthold {
inline constexpr int64_t kFresh = 3000;                        // ms: said again in every frame. When nobody says it any more, nobody waits
[[nodiscard]] inline std::atomic<int64_t>& until() noexcept { static std::atomic<int64_t> at{}; return at; }
[[nodiscard]] inline int64_t clock() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
// On any thread.
[[nodiscard]] inline bool waits() noexcept {
    const auto at = until().load(std::memory_order_acquire);
    return at && clock() < at;
}
// The squad's side, once a frame.
inline void keep(bool on) noexcept { until().store(on ? clock() + kFresh : 0, std::memory_order_release); }
// For tests: until it is taken back.
inline void set(bool on) noexcept { until().store(on ? std::numeric_limits<int64_t>::max() : 0, std::memory_order_release); }
}  // namespace ac6::starthold
