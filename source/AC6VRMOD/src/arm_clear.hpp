#pragma once
// While the seat keeps to the sight in a swing of the own AC (seat_steady.hpp) the torso turns under it, and the shoulder
// comes in front of the pilot: a wall of armour before the very enemy that is being struck, for up to two seconds. So
// whatever of the arms and of the gear on the back is nearer to the eye than some distance is left out, the hand with
// its weapon stays. The distance grows with the turn between seat and torso: nothing at 10 degrees, all of it at 30.
//
// The game does it itself, pixel by pixel, with its near dither (ac6_fades.hpp): these parts are given a row of the table
// that nothing else uses in a mission (120, the garage's), and that row is set to the distance.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ac6::armclear {
inline constexpr float kFrom = 10, kTo = 30;       // degrees between the seat and the torso
inline constexpr float kLeast = .3f, kMost = 3.5f; // metres from the eye. With 3 m a large shoulder still fills the middle
inline constexpr float kBand = .1f;                // the dither's own band, to either side
inline constexpr int32_t kRow = 120;
// Every slot of the part models but the head (it goes with the seat), the core (never drawn) and the legs.
inline constexpr uint32_t kSlots = ~(1u<<0 | 1u<<1 | 1u<<3);

// Nothing nearer than this is drawn; 0: all of it is. Smooth from one frame to the next, as the turn is.
[[nodiscard]] inline float distance(float degrees) noexcept {
    if (!(degrees > kFrom) || !std::isfinite(degrees)) return 0;
    const float x = std::min(1.f, (degrees - kFrom)/(kTo - kFrom));
    return kLeast + (kMost - kLeast)*x*x*(3 - 2*x);
}
// How much is left of the covers over the roots of the arms, which are 1 to 1.8 m from the eye.
[[nodiscard]] inline float sockets(float metres) noexcept { return std::clamp((1.4f - metres)/.8f, 0.f, 1.f); }

// Which motions it is for: a blade and a kick, not a stance, a charged shot or a core expansion (the user, 2026-12-24).
enum class Cause { keep, blow, other };   // keep: none of the AC's own at the moment, the seat is on its way back
inline constexpr float kEase = .12f;      // seconds from none of it to all, when the setting or the motion changes in the middle of a turn

class Clear {
public:
    // Once a frame, ns. degrees: between the seat and the torso, 0 without a turned seat. wanted: the setting. Metres; 0: all of it is drawn.
    float apply(int64_t now, float degrees, Cause cause, bool wanted) noexcept {
        if (cause != Cause::keep) blow_ = cause == Cause::blow;
        const float full = distance(degrees), to = wanted && blow_ ? 1.f : 0.f;
        const float step = last_ && now > last_ ? float(double(now - last_)*1e-9)/kEase : now == last_ ? 0.f : 1.f;
        last_ = now;
        if (!(full > 0)) {   // nothing of it could be seen: free to change at once
            share_ = to;
            return 0;
        }
        share_ = share_ < to ? std::min(to, share_ + step) : std::max(to, share_ - step);
        const float out = full*share_;
        return out < kLeast ? 0 : out;
    }

private:
    int64_t last_{};
    float share_{};
    bool blow_{};
};
} // namespace ac6::armclear
