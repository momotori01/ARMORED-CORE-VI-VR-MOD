#pragma once
// A frame whose display time is not later than the one before it.
//
// Display::start gives every frame the time the headset will show it, and the markers, the body and the seat refuse a
// time that went back. The first frame of a new connection had its answer already (the clock of the new runtime is
// moved on by a second). Inside a connection nothing looked: a layer between us and the headset that makes pictures of
// its own (frame_layer.hpp) may hand out one time twice, and a runtime may set its clock anew.
//
//   stale     once or twice in a row: the frame is ended without a picture of its own, so the headset keeps the last
//             one (xr_layers.hpp shows it up to three frames), and nothing inside sees the old time
//   moved     the third in a row, or more than a quarter of a second back: no repeat, the clock itself is another one.
//             Our own time goes on one refresh after the last frame and `shift` takes the difference, as at a new
//             connection. What the runtime is told (time - shift) stays its own time.
//
// Nothing here knows OpenXR: times and periods are nanoseconds.
#include <algorithm>
#include <cstdint>

namespace ac6::frameclock {

enum class Step : uint8_t { forward, stale, moved };

struct Clock {
    static constexpr unsigned patience = 3;             // frames in a row
    static constexpr int64_t distant = 250'000'000;         // ns
    unsigned run{};                                     // not forward, in a row
    unsigned stale{}, moved{};                          // since told()
    int64_t back{};                                     // the farthest, ns; 0 = the same time again

    // `begun`: the runtime's time plus `shift`. `last`: the frame before, 0 = none in this connection.
    [[nodiscard]] constexpr Step step(int64_t& begun, int64_t last, int64_t period, int64_t& shift) noexcept {
        if (!last || begun > last) { run = 0; return Step::forward; }
        back = std::max(back, last - begun);
        if (++run < patience && last - begun < distant) { ++stale; return Step::stale; }
        const int64_t on = last + std::max<int64_t>(period, 1'000'000);
        shift += on - begun;
        begun = on;
        run = 0;
        ++moved;
        return Step::moved;
    }
    struct Told { unsigned stale{}, moved{}; int64_t back{}; };
    // For the log, and the counts start again.
    [[nodiscard]] constexpr Told told() noexcept {
        const Told t{stale, moved, back};
        stale = moved = 0;
        back = 0;
        return t;
    }
};
// The one display's, on the thread that draws.
inline Clock state;

}  // namespace ac6::frameclock
