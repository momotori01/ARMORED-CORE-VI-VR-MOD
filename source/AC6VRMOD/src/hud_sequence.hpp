#pragma once
#include "hud_probe.hpp"

namespace ac6::hud {
// Epoch increments across view, session and controlled-machine changes.
// Time is the actual stereo pair's predicted display time, not arrival time.
struct Stamp {
    std::uint64_t epoch{};
    std::int64_t time{};
    bool operator==(const Stamp&) const = default;
};
enum class Screen { unknown,battle,menu,cinematic };
struct Capture { Stamp stamp; Frame pixels; };
struct Observation {
    std::optional<float> fraction;
    std::optional<Reticle> reticle;
};

// Single producer. Call once per stereo pair even when the capture is missing.
// Never hold the original frame, extrapolate, or mix independent timestamps.
class Sequence {
    Stamp newest{};
    Observation value{};
public:
    void update(Stamp pair,Screen screen,std::span<const Capture> inputs){
        value={};
        if(!pair.epoch || !pair.time || pair.epoch<newest.epoch ||
           (pair.epoch==newest.epoch && pair.time<=newest.time)) return;
        newest=pair;
        if(screen!=Screen::battle || inputs.size()!=1 || inputs[0].stamp!=pair) return;
        auto pixels=inputs[0].pixels;
        if(!pixels.valid()) return;
        value.fraction=playerBar(pixels);
        value.reticle=findReticle(pixels);
    }
    // The same sample may be queried by both eyes only within that exact pair.
    Observation current(Stamp pair,Screen screen) const {
        return screen==Screen::battle && pair==newest?value:Observation{};
    }
};
} // namespace ac6::hud
