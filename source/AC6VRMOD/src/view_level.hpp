#pragma once
// PITCH LOCK (BACKLOG 177, docs/body_camera.md "視点だけを水平に保つ"): the seat leans with the AC as it does without it, in every way: with the aim, in a
// boost, a jump, a hit and on the ground, and STB and DMP mean the same. The pilot's eyes do not lean. They stay where the seat has them and look to where it
// looks, but upright: what the picture turns by up and down or to the side is the pilot's own head and nothing else. So the cabin is seen to lean about them.
//
// All of it is one turn, about the resting eyes: from the axes of somebody who sits upright, those the headset and the hands are measured in (Pair::panel), to
// those of the cabin as it is drawn. Seat::locate has it from Limits::tilt and hands it on as Pair::tilt. Without PITCH LOCK it is {0,0,0,1}, and not a bit of
// anything else changes.
#include "stereo.hpp"

namespace ac6::viewlevel {

constexpr float kEase = .5f;            // seconds from the one to the other, when the lever is thrown
constexpr float kLost = 1.f;            // seconds without the cabin, a film for one: the next picture of it is as the lever stands
constexpr float kOver = .0015f;         // 1 + the upright part of the seat's up: under this the AC lies on its head, within 3 degrees, and there is no way that is the shortest

// The shortest turn from the upright of the world to that of the seat, in the seat's own axes as a headset counts them (x right, y up, z back). Its other half,
// the way the seat looks, is what is left of the seat: a seat that only nods keeps its heading to the last bit, and there is no angle below upside down where
// the heading flips, as it would with the direction ahead laid flat.
[[nodiscard]] inline std::optional<Rot> lean(const Camera& seat, Vec up = {0, 1, 0}) noexcept {
    if (!seat.usable() || !finite(up)) return {};
    const Vec to{dot(up, seat.right), dot(up, seat.up), -dot(up, seat.forward)};
    const float w = 1 + to.y;
    if (!(w > kOver)) return {};
    const float n = 1/std::sqrt(to.z*to.z + to.x*to.x + w*w);
    return Rot{to.z*n, 0, -to.x*n, w*n};
}
[[nodiscard]] inline float angleOf(Rot q) noexcept { return 2*std::atan2(std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z), std::abs(q.w)); }
// That part of a turn, about the same axis.
[[nodiscard]] inline Rot part(Rot q, float share) noexcept {
    const float s = std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z);
    if (!(share > 0) || !(s > 1e-7f)) return {0, 0, 0, 1};
    if (share >= 1) return q;
    const float a = std::atan2(s, q.w)*share, k = std::sin(a)/s;
    return {q.x*k, q.y*k, q.z*k, std::cos(a)};
}

class Level {
    XrTime last{};
    float way{};                        // 0 to 1, evenly
    Rot kept{0, 0, 0, 1};
public:
    // Once for a picture of the cabin, with the seat as it is drawn. `on`: PITCH LOCK.
    [[nodiscard]] Rot apply(XrTime now, bool on, const Camera& seat) noexcept {
        const float dt = last && now >= last ? float(double(now - last)*1e-9) : kLost;
        last = now;
        way = dt >= kLost ? float(on) : std::clamp(way + (on ? dt : -dt)/kEase, 0.f, 1.f);
        if (!(way > 0)) { kept = {0, 0, 0, 1}; return kept; }
        if (const auto q = lean(seat)) kept = *q;
        return part(kept, share());
    }
    [[nodiscard]] float share() const noexcept { return way*way*(3 - 2*way); }
    void reset() noexcept { *this = {}; }
};

// For the log: what the seat leaned by, and what of it was left in the view.
struct Watch {
    float seat{}, view{};
    unsigned frames{};
    void add(const Camera& at, const Pair& pair) noexcept {
        ++frames;
        seat = std::max(seat, std::acos(std::clamp(at.up.y, -1.f, 1.f))*57.29578f);
        // The up of the pilot's own axes, in the world.
        const Vec up = at.fromXR(rotate(pair.tilt, {0, 1, 0}));
        view = std::max(view, std::atan2(std::hypot(up.x, up.z), up.y)*57.29578f);
    }
};

} // namespace ac6::viewlevel
