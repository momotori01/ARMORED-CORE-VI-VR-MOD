#pragma once
// When the HUD goes back into the game's own picture. It is taken out of it while both eyes are served, and left in it for a flat
// stretch: the title, a load, the map, where that picture is shown whole. The HUD's part (hud.cpp) takes half a second without a
// pair for such a stretch. One picture of the game that takes longer than that is none: the pair after it had the HUD twice over,
// as large as the game draws it and behind the cabin, and the displays of the cabin were dark (seen in the game, 12-24, mission
// 2100: one picture after each hitch over 0.5 s). So the pictures count here, not the time alone.
#include <cstdint>

namespace ac6::hudstretch {
enum class Do { nothing, keep, leave };     // keep: it stays out, as after a pair. leave: into the picture, from the next one on
class Stretch {
public:
    static constexpr uint64_t kHalfSecond = 500;    // ms, as in hud.cpp
    static constexpr int kMissed = 8;               // so many pictures without a pair in a row are no hitch
    // Once per picture of the game. pair: both eyes got it. flat: it is shown whole. off: the monitor has the game's own view.
    Do step(uint64_t now, bool pair, bool flat, bool off) noexcept {
        if (pair) {
            last = now;
            missed = 0;
            kept = false;
            return Do::keep;
        }
        if (off) {
            *this = {};
            return Do::leave;
        }
        if (flat) {     // what was kept for a hitch does not make the half second longer
            if (!kept || now - last <= kHalfSecond) return Do::nothing;
            *this = {};
            return Do::leave;
        }
        if (!last || missed >= kMissed) return Do::nothing;
        ++missed;
        kept = true;
        return Do::keep;
    }
private:
    uint64_t last{};    // the last pair
    int missed{};
    bool kept{};
};
}  // namespace ac6::hudstretch
