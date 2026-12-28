#pragma once
// Where the AC aims, seen from the seat, and where on the display its circle stands for that (BACKLOG 127).
//
// The game's camera is the aim: a shot goes where it looks. The seat does not always look there. With PITCH LOCK it is level,
// without it it leans by 45 degrees at most, and to the sides it goes after the torso. Until 42m the circle kept to the middle of
// the display, and the pilot could not tell whether the AC aimed up or down (the user, 2026-12-24).
//   seen     the game's camera of this very pair against the cabin: the world in the same picture is drawn with both of them.
//   Follow   takes the trembling out of it, more the slower it moves, and leaves the circle in the middle for a small difference.
//   place    the circle is always there, also behind the instruments and under them, between the pilot's feet. Until 42n it ended over
//            the instruments' edge: the aim went on, and on the way back the circle did not move until the aim was there again. The user
//            felt it catch, and come late (2026-12-25, BACKLOG 151). While it is behind the instruments, marks on their edge tell of it.
#include "stereo.hpp"

namespace ac6::hudaim {
inline constexpr float kDegree = .017453293f;
struct Look { float side{}, up{}; };    // radians from straight ahead in the cabin: to the right, up
[[nodiscard]] inline float turn(float a) noexcept { return std::remainder(a, 6.2831853f); }
[[nodiscard]] inline float smooth(float x) noexcept { x = std::clamp(x, 0.f, 1.f); return x * x * (3 - 2 * x); }
// Between two looks, radians: exact for small ones, and near enough for the rest.
[[nodiscard]] inline Look between(Look from, Look to) noexcept { return {turn(to.side - from.side) * std::cos(.5f * (from.up + to.up)), to.up - from.up}; }
[[nodiscard]] inline float size(Look l) noexcept { return std::hypot(l.side, l.up); }
// The rotation of what hangs straight ahead to where one looks, upright; XR axes of the cabin (right, up, back).
[[nodiscard]] inline Vec turned(Look l, Vec p) noexcept {
    const float cu = std::cos(l.up), su = std::sin(l.up), cs = std::cos(l.side), ss = std::sin(l.side);
    const Vec q{p.x, p.y * cu - p.z * su, p.y * su + p.z * cu};
    return {q.x * cs - q.z * ss, q.y, q.x * ss + q.z * cs};
}
[[nodiscard]] inline Look seen(const Pair& p) noexcept {
    const auto& e = p.eye[0];
    if (!p.gameBase.usable()) return {};
    // From the world into the cabin, by the eye that is known in both.
    const auto in = [&](Vec v) {
        return plus(plus(scale(e.cabin.right, dot(v, e.optical.right)), scale(e.cabin.up, dot(v, e.optical.up))), scale(e.cabin.forward, dot(v, e.optical.forward)));
    };
    const Vec f = in(p.gameBase.forward), r = in(p.gameBase.right);
    if (!finite(f) || !finite(r)) return {};
    const float level = std::hypot(f.x, f.z);
    // Straight up or down the way ahead says nothing about the side, but the game's camera never rolls: its right hand does.
    const float side = level > .35f ? std::atan2(f.x, f.z) : std::atan2(-r.z, r.x);
    return {side, std::atan2(f.y, level)};
}

class Follow {
    Look raw{}, is{}, speed{};
    float share{};                      // of the way out of the middle: 0 where nobody aims
    XrTime last{};
    static void axis(float& at, float& before, float& pace, float to, float dt) noexcept {
        pace += (turn(to - before) / dt - pace) * (1 - std::exp(-6.2831853f * kPace * dt));
        before = to;
        at += turn(to - at) * (1 - std::exp(-6.2831853f * (kStill + kQuick * std::abs(pace)) * dt));
    }
public:
    static constexpr float kGap = .25f;         // seconds without a picture: a page of the game, nothing to come from
    static constexpr float kTakes = .35f;       // seconds from the middle to the aim, when the AC is taken over and given up
    static constexpr float kStill = 2.f, kPace = 2.5f, kQuick = 5.f;    // Hz; and more of them for every radian a second
    static constexpr float kRest = .75f * kDegree, kFull = 2.25f * kDegree;    // the circle stays in the middle; it is where the AC aims
    // Once for a pair; for the same one again the answer is the same. `counts`: the pilot has the AC.
    Look step(XrTime now, Look aim, bool counts) noexcept {
        const float dt = last ? float(double(now - last) * 1e-9) : kGap * 2;
        if (std::abs(dt) > kGap) {
            is = raw = aim;
            speed = {};
            share = counts;
        } else if (dt > 0) {
            share = std::clamp(share + (counts ? dt : -dt) / kTakes, 0.f, 1.f);
            axis(is.side, raw.side, speed.side, aim.side, dt);
            axis(is.up, raw.up, speed.up, aim.up, dt);
            if (std::abs(is.side) > 3.6f) is.side = turn(is.side);     // once it is 26 degrees round, so that it does not go to and fro there
        } else return shown();
        last = now;
        return shown();
    }
    [[nodiscard]] Look shown() const noexcept {
        const float k = smooth(share) * smooth((size(between({}, is)) - kRest) / (kFull - kRest));
        return {is.side * k, is.up * k};
    }
};

// The instruments' edge, seen from the pilot's place. `home`: the seat's shift, right, up, forward (Pair::home): their far edge,
// the highest from there, lies .249 m below the stock place of the eyes and .92 m ahead of it.
[[nodiscard]] inline float horizon(Vec home) noexcept { return -std::atan((.249f + home.y) / std::max(.3f, .92f - home.z)); }
// And to the side, where it falls away.
[[nodiscard]] inline float horizon(Vec home, float side) noexcept {
    return std::max(horizon(home) - .35f * std::max(0.f, std::abs(side) - 8 * kDegree), std::min(horizon(home), -28 * kDegree));
}
struct Spot {
    Look at{};              // where the circle stands
    Look beyond{};          // from there to the aim: nothing while the circle is on it
    Look ahead{};           // from straight ahead to the circle, as far down as the instruments leave it to be seen
    float below{-1};        // from the circle's middle up to the instruments' edge, radians: less than nothing while it is over that
};
inline constexpr float kUnder = 6.f * kDegree;      // from the aim down to the lower end of the circle and what hangs on it, and a little
inline constexpr float kTop = 60 * kDegree, kSide = 100 * kDegree;      // the display is open that far
inline constexpr float kKnee = 3 * kDegree;         // it slows down before the edge instead of stopping dead
[[nodiscard]] inline float most(float a, float limit) noexcept {
    const float from = limit - kKnee;
    return a > from ? limit - kKnee * std::exp((from - a) / kKnee) : a;
}
[[nodiscard]] inline Spot place(Look aim, Vec home) noexcept {
    Spot s;
    const float side = turn(aim.side);
    s.at.side = side < 0 ? -most(-side, kSide) : most(side, kSide);
    s.at.up = most(aim.up, kTop);
    s.beyond = between(s.at, aim);
    const float edge = horizon(home, s.at.side);
    s.ahead = between({}, {s.at.side, -most(-s.at.up, -(edge + kUnder))});
    s.below = edge - s.at.up;
    return s;
}

// For the log, once in some seconds.
struct Watch {
    float left{}, right{}, down{}, up{};
    unsigned frames{}, held{};              // held: its middle is behind the instruments
    void add(Look aim, const Spot& s) noexcept {
        left = std::min(left, aim.side); right = std::max(right, aim.side);
        down = std::min(down, aim.up); up = std::max(up, aim.up);
        held += s.below > 0;
        ++frames;
    }
};
}  // namespace ac6::hudaim
