#pragma once
// The second eye uses the shadow maps that the frame has already drawn.
//
// The second eye is the frame's command lists run again (replay_stereo.cpp). Shadow maps are drawn from the light, not
// from the eye, so the second run draws the same maps once more: recording those draws costs the game's threads as much
// as the first time, and the GPU draws them twice. replay_stereo.cpp can leave them out (ReplaySkipShadowMap, a test
// option there): a map is a depth-only target with sides of a power of two, or of 16 bits.
//
// That is right only for a map that is drawn once a frame. One that serves two lights in turn holds the second light's
// picture by the end of the frame. So every map is watched first: 64 frames with no more than one clear each, of the
// whole map or of the same part of it. A map that is cleared more often is drawn twice as before, for good.
//
// On from the level "standard" of light_level.hpp. It has to be there when the game makes its maps: a game that was started
// with the level "off" draws them twice until the next start. For measurements AC6VR_KEEP_SHADOWS=0 off, 1 on, 1a three seconds
// on, three seconds off, to compare in one run.
#include <windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <utility>
#include "light_level.hpp"

namespace ac6::shadowkeep {

inline const light::Own& own() {
    static const light::Own v = light::own(L"AC6VR_KEEP_SHADOWS", 1);
    return v;
}
// For the whole session: 0 not there, 1 there, 2 taking turns.
inline int requested() {
    static const int level = own().value >= 0 ? own().value + own().turns : light::atStart().level >= light::Standard;
    return level;
}
// For the frames that begin now.
inline bool wanted() { return requested() && (own().value > 0 || light::level() >= light::Standard); }
inline bool resting(uint64_t milliseconds) { return requested() == 2 && milliseconds / 3000 % 2; }

class Maps {
    static constexpr int most = 64;
    static constexpr uint32_t window = 64;
    static constexpr uint32_t patience = 40;          // windows without a clear, half a minute: that map is gone, its place is free again
    std::array<std::atomic<uint64_t>, most> good{};   // views of maps that are drawn once a frame
    std::atomic<bool> on{};
    SRWLOCK lock = SRWLOCK_INIT;
    struct View { bool seen{}, twice{}; uint32_t idle{}; };
    std::map<uint64_t, View> views;
    std::map<std::pair<uint64_t, uint64_t>, uint32_t> clears;   // view, part -> in this window
    uint32_t frames{};

public:
    // Any recording thread, before the game's own clear. part: 0 the whole map, else any number for the rectangle.
    void cleared(uint64_t view, uint64_t part) {
        AcquireSRWLockExclusive(&lock);
        auto& v = views[view];
        v.seen = true;
        v.idle = 0;
        ++clears[{view, part}];
        ReleaseSRWLockExclusive(&lock);
    }
    // A view was made anew, maybe of another map: watched again.
    void made(uint64_t view) {
        AcquireSRWLockExclusive(&lock);
        views.erase(view);
        for (auto& g : good) if (g.load(std::memory_order_relaxed) == view) g.store(0);
        ReleaseSRWLockExclusive(&lock);
    }
    [[nodiscard]] bool keeps(uint64_t view) const {
        if (!view || !on.load(std::memory_order_relaxed)) return false;
        for (const auto& g : good) if (g.load(std::memory_order_relaxed) == view) return true;
        return false;
    }
    // Once a present. True when the number of maps that are kept has changed.
    bool frame(bool use) {
        on.store(use, std::memory_order_relaxed);
        AcquireSRWLockExclusive(&lock);
        bool changed = false;
        if (++frames >= window) {
            // Lists of the next frame may be recorded before this present: a few clears more are none too many.
            for (const auto& [key, n] : clears) if (n > window + window / 8) views[key.first].twice = true;
            for (auto& [view, v] : views) {
                std::atomic<uint64_t>*at = nullptr, *free = nullptr;
                for (auto& g : good) { const auto x = g.load(std::memory_order_relaxed); if (x == view) at = &g; else if (!x && !free) free = &g; }
                if (v.twice && at) { at->store(0); changed = true; }
                else if (!v.twice && v.seen && !at && free) { free->store(view); changed = true; }
            }
            for (auto i = views.begin(); i != views.end();) {
                if (++i->second.idle <= patience) { ++i; continue; }
                for (auto& g : good) if (g.load(std::memory_order_relaxed) == i->first) { g.store(0); changed = true; }
                i = views.erase(i);
            }
            clears.clear();
            frames = 0;
        }
        ReleaseSRWLockExclusive(&lock);
        return changed;
    }
    [[nodiscard]] std::pair<int, int> count() {   // kept, drawn twice
        AcquireSRWLockShared(&lock);
        std::pair<int, int> n{};
        for (const auto& [view, v] : views) if (v.twice) ++n.second;
        ReleaseSRWLockShared(&lock);
        for (const auto& g : good) n.first += g.load(std::memory_order_relaxed) != 0;
        return n;
    }
};
inline Maps maps;

} // namespace ac6::shadowkeep
