#pragma once
// The constant-buffer views of a frame, sorted and each once, for the second eye's camera patch.
//
// replay_stereo.cpp collects every view the game makes in a frame (ten thousand and more, most of them several times)
// and sorted them with std::sort on the presenting thread, while the GPU waits for the second eye. The addresses all lie
// in one ring of 512 MB, so counting by digits gives the same order in a fraction of the time. Only the bits in which the
// entries differ are sorted, and address and size go into one number of 8 bytes: half as much to move, fewer times
// (12-23: the presenting thread spent 2.3 % of a fight here). The result is the same list, entry for entry
// (tests/view_order.cpp).
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <utility>
#include <vector>

namespace ac6::views {

using View = std::pair<uint64_t, uint32_t>;   // address, bytes

inline void sortUnique(std::vector<View>& v) {
    const auto plain = [&v] {
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end()), v.end());
    };
    if (v.size() < 256) return plain();
    const View one = v.front();
    uint64_t low = one.first, high = one.first, odd = 0;
    uint32_t sizes = 0;
    for (const auto& [at, bytes] : v) {
        low = std::min(low, at);
        high = std::max(high, at);
        odd |= at ^ one.first;
        sizes |= bytes ^ one.second;
    }
    // The bits that are not the same everywhere: of the address from the lowest one up, above those of the size.
    const int skip = odd ? std::countr_zero(odd) : 0, wide = int(std::bit_width((high - low) >> skip));
    const int sizeSkip = sizes ? std::countr_zero(sizes) : 0, sizeWide = int(std::bit_width(sizes >> sizeSkip));
    const int bits = wide + sizeWide;
    if (bits > 60) return plain();   // no ring looks like that
    if (!bits) { v.resize(1); return; }
    const uint32_t mask = uint32_t((uint64_t{1} << sizeWide) - 1), same = one.second & ~(mask << sizeSkip);
    constexpr int most = 6;          // digits of 11 bits at the most, the least first
    const int digits = (bits + 10) / 11, width = (bits + digits - 1) / digits;
    const uint64_t digit = (uint64_t{1} << width) - 1;
    static_assert(most * 11 >= 60);
    thread_local std::vector<uint64_t> from, to;
    from.resize(v.size());
    to.resize(v.size());
    std::array<std::array<uint32_t, 2048>, most> count;
    for (int d = 0; d < digits; ++d) count[size_t(d)].fill(0);
    for (size_t i = 0; i < v.size(); ++i) {
        uint64_t key = (v[i].first - low) >> skip << sizeWide | (v[i].second >> sizeSkip & mask);
        from[i] = key;
        for (int d = 0; d < digits; ++d, key >>= width) ++count[size_t(d)][size_t(key & digit)];
    }
    for (int d = 0; d < digits; ++d) {
        auto& n = count[size_t(d)];
        const int shift = d * width;
        if (n[size_t(from[0] >> shift & digit)] == from.size()) continue;
        uint32_t at = 0;
        for (size_t c = 0; c <= digit; ++c) at += std::exchange(n[c], at);
        for (const uint64_t key : from) to[n[size_t(key >> shift & digit)]++] = key;
        from.swap(to);
    }
    size_t kept = 0;
    for (size_t i = 0; i < from.size(); ++i)
        if (!i || from[i] != from[i - 1]) v[kept++] = {low + (from[i] >> sizeWide << skip), same | uint32_t(from[i] & mask) << sizeSkip};
    v.resize(kept);
}

} // namespace ac6::views
