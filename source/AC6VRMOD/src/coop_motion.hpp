#pragma once
// Pure receiver-side timing for pilot and enemy position streams.
// Values are sender milliseconds. Neither timestamps nor packets change.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace ac6::coopmotion {
// Preserve the playback time as the fastest observed route changes.
// Adjust only the remaining delay, not the whole queue in one frame.
inline void pace(double& fastest, double& behind, double least, double want, double low, double high) {
    behind = std::clamp(behind + (fastest - least), low, high);
    fastest = least;
    behind += std::clamp(want - behind, -0.2, 2.0);
}

// A difference between PCs (or a correction after extrapolation) does
// not imply a teleport. Compare consecutive *received* map positions.
template<class Samples, class Changed>
[[nodiscard]] bool crossed(const Samples& samples, double from, double to, Changed changed) {
    if (samples.size() < 2 || !(to > from) || from >= samples.rbegin()->first) return false;
    auto b = samples.upper_bound(uint32_t(std::max(0., from)));
    for (; b != samples.end() && b->first <= to; ++b) {
        if (b == samples.begin()) continue;
        const auto& [t, a] = *std::prev(b);
        if (changed(a, b->second, b->first - t)) return true;
    }
    return false;
}
} // namespace ac6::coopmotion
