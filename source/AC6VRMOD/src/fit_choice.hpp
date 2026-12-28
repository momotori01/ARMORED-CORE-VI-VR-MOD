#pragma once
// AC6VR_FIT_PROJECTION: the game's camera looks 4.7 degrees down, so that no row above what the lenses show is drawn (projection::fitParallel).
// camera.cpp reads it for every picture it asks for. In a check with the headset that is recorded, the key Delete switches it (xr.cpp).
#include <atomic>
namespace ac6::fitview {
inline std::atomic<bool> on{false};
// The other one. Returns what it is now.
inline bool next() {
    const bool now=!on.load(std::memory_order_relaxed);
    on.store(now,std::memory_order_relaxed);
    return now;
}
}
