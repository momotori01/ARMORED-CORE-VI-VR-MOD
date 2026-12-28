#pragma once
#include <cstdint>

namespace ac6 {
// The radio of an AC that is shot down (BACKLOG 94): the one place for its times. The voice goes by them (voice_radio.hpp) and so do
// the lamps of COM and MUTE (cabin_emergency.hpp). Nanoseconds of the display clock since the stop. COM itself never moves.
struct RadioDown {
    static constexpr std::int64_t second=1'000'000'000;
    static constexpr std::int64_t camera=10*second; // the emergency camera shows: EmergencyCamera::delay is this
    static constexpr std::int64_t off=4*second;     // the voice is gone, the lamps go out with it
    static constexpr std::int64_t on=camera-2*second; // both are back, ahead of the camera, and move with it
    static constexpr bool cut(std::int64_t since) {return since>=off && since<on;}
};
}
