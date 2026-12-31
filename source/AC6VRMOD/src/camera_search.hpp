#pragma once
// Which of a picture's constant blocks are read to find the camera it was drawn with (ReplayStereoSceneCameras, CMakeLists.txt).
//
// The blocks lie in write-combined memory: a read costs some tenths of a microsecond, and a picture has thousands of them.
// The walk over all ended once six blocks had shown the camera, and in a mission's quiet parts a picture has fewer than six:
// 1.3 to 3 ms of the presenting thread, for every picture (42f, mission 3430, 2026-12-24).
//
// The block with the camera is one struct of the game's, so it always has the same size. Once a walk was sure of the camera
// the sizes it stood in are known, and from then on only blocks of these sizes are read. Where a picture has none, the constants
// the game's passes share are asked, as before, and all blocks only when those know nothing either: then not in every
// picture, for a dark screen has no camera at all.
//
// AC6VR_CAMERA_SEARCH=0: every block in every picture, as up to 42g.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include "light_level.hpp"

namespace ac6::camerasearch {

inline constexpr int kFirst = 1;   // the same cameras are found
[[nodiscard]] inline const light::Own& own() {
    static const auto at = light::own(L"AC6VR_CAMERA_SEARCH", 1);
    return at;
}
[[nodiscard]] inline bool requested() { return (own().value >= 0 ? own().value : kFirst) > 0; }

// What a walk came to. enough: the size of the block with which the one who asks was satisfied, 0: he would have gone on.
struct Got { int given{}; uint32_t enough{}; int read{}; };

// The presenting thread alone.
class Order {
    static constexpr int most = 90;        // cameras in one walk: with that many he has had enough of looking, and is not sure
    static constexpr unsigned rest = 63;   // pictures between two walks over all blocks that found nothing, at the most
    std::array<uint32_t, 4> sizes{};
    size_t oldest{};
    unsigned waits{}, tries{};
    struct { unsigned pictures{}, known{}, scene{}, whole{}, none{}; uint64_t read{}; int highest{}; } count;
    std::atomic<unsigned> empty{};         // read by other threads

    void learn(uint32_t bytes) {
        if (!bytes || has(bytes)) return;
        sizes[oldest] = bytes;
        oldest = (oldest + 1) % sizes.size();
    }
public:
    [[nodiscard]] bool has(uint32_t bytes) const { return bytes && std::find(sizes.begin(), sizes.end(), bytes) != sizes.end(); }
    [[nodiscard]] bool knows() const { return sizes[0] != 0; }
    // So many pictures in a row had a scene with a camera, but no thing in it: every thing the game draws brings a block of the known
    // size. 0 as well where it cannot be told: no size is known yet, or no camera at all (dark, a film). For scene_step.hpp, Stage.
    [[nodiscard]] unsigned bare() const { return empty.load(std::memory_order_relaxed); }

    // usual(wanted): reads the blocks for whose size wanted(bytes) is true. scene(): the constants the passes share.
    // Returns how many cameras were given.
    template <class Usual, class Scene> int operator()(Usual&& usual, Scene&& scene, bool on = requested()) {
        ++count.pictures;
        int read = 0;
        const auto walk = [&](const auto& wanted) { const Got g = usual(wanted); read += g.read; return g; };
        const auto end = [&](unsigned& by, int given) {
            ++by;
            empty.store(&by == &count.scene && on && knows() ? bare() + 1 : 0, std::memory_order_relaxed);
            count.read += uint64_t(read);
            count.highest = (std::max)(count.highest, read);
            return given;
        };
        const auto every = [&]() -> int {
            if (on && waits) { --waits; return 0; }
            const Got g = walk([](uint32_t) { return true; });
            if (g.given) waits = tries = 0;
            else waits = tries = (std::min)(2 * tries + 1, rest);
            if (g.given < most) learn(g.enough);
            return g.given;
        };
        const bool sure = on && knows();
        if (sure) if (const Got g = walk([this](uint32_t bytes) { return has(bytes); }); g.given) {
            waits = tries = 0;
            return end(count.known, g.given);
        }
        if (!sure) if (const int n = every()) return end(count.whole, n);
        const Got s = scene();
        read += s.read;
        if (s.given) return end(count.scene, s.given);
        if (sure) if (const int n = every()) return end(count.whole, n);
        return end(count.none, 0);
    }
    // One line for the log, and the counts begin anew. False: no picture was asked about.
    bool text(char* out, size_t size) {
        if (!count.pictures) return false;
        std::snprintf(out, size, "camera search: %u pictures, %u from blocks of the known sizes (%u %u %u %u B), %u after a walk over all, "
            "%u from the scene's constants, %u without | blocks read: %.0f a picture, most %d", count.pictures, count.known,
            sizes[0], sizes[1], sizes[2], sizes[3], count.whole, count.scene, count.none, double(count.read) / count.pictures, count.highest);
        count = {};
        return true;
    }
};
inline Order order;

} // namespace ac6::camerasearch
