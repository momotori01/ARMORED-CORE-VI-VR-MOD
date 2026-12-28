// Where the FCS circle stands for the aim of the AC (hud_aim.hpp, BACKLOG 127): the aim as the seat sees it, without its trembling, and on the display.
#include "hud_aim.hpp"
#include "seat_home.hpp"
#include <cstdio>
#include <initializer_list>

using namespace ac6;
using namespace ac6::hudaim;
namespace {
int failures = 0;
void check(bool ok, const char* what, float a = 0, float b = 0) {
    if (!ok) { std::printf("FAIL %s (%.4f, %.4f)\n", what, a, b); ++failures; }
}
bool close(float a, float b, float by) { return std::abs(a - b) < by; }
constexpr float d = kDegree;
// The axes that look to the side and up, from axes, without a roll of their own.
Camera facing(const Camera& c, float side, float up) {
    const float cs = std::cos(side), ss = std::sin(side), cu = std::cos(up), su = std::sin(up);
    const auto out = [&](Vec v) { return plus(plus(scale(c.right, v.x), scale(c.up, v.y)), scale(c.forward, v.z)); };
    return {out({cs, 0, -ss}), out({-ss * su, cu, -cs * su}), out({ss * cu, su, cs * cu}), c.position};
}
XrView eye(float x, Rot q) {
    XrView v{XR_TYPE_VIEW};
    v.pose.position = {x, 1.2f, 0};
    v.pose.orientation = q;
    v.fov = {-.8f, .8f, .7f, -.8f};
    return v;
}
void aimSeen() {
    const Camera world = facing({}, 2.1f, 0);
    for (const Look lean : {Look{}, Look{0, -.6f}}) {
        const Camera seat = facing(world, lean.side, lean.up);
        for (const Look head : {Look{}, Look{.7f, -.4f}, Look{-1.2f, .3f}}) {
            Seat s;
            s.settle();
            // The pilot turns the head: that is nothing to the aim.
            const float a = -.5f * head.side, b = .5f * head.up;
            const Rot q{std::cos(a) * std::sin(b), std::sin(a) * std::cos(b), -std::sin(a) * std::sin(b), std::cos(a) * std::cos(b)};
            const Vec apart_ = rotate(q, {.032f, 0, 0});
            XrView v[2]{eye(0, q), eye(0, q)};
            for (int i : {0, 1}) v[i].pose.position = {i ? apart_.x : -apart_.x, i ? apart_.y : -apart_.y, i ? apart_.z : -apart_.z};
            auto pair = s.locate(1000, seat, v, 1.f);
            check(pair.has_value(), "a pair");
            if (!pair) return;
            for (const Look aim : {Look{}, Look{.3f, 0}, Look{0, -.5f}, Look{-.4f, .6f}, Look{2.6f, .1f}}) {
                pair->gameBase = facing(seat, aim.side, aim.up);
                const Look is = seen(*pair);
                check(close(is.side, aim.side, 1e-3f) && close(is.up, aim.up, 1e-3f), "the aim, from the seat", is.side - aim.side, is.up - aim.up);
            }
            if (lean.up == 0) for (const float up : {-1.5f, 1.45f}) {      // nearly straight down and up, from a level seat
                pair->gameBase = facing(seat, .5f, up);
                const Look is = seen(*pair);
                check(close(is.side, .5f, 2e-3f) && close(is.up, up, 2e-3f), "a steep aim keeps its side", is.side, is.up);
            }
        }
    }
}
struct Run {
    Follow f;
    XrTime t = 1'000'000'000;
    Look at(Look aim, bool counts = true, int ms = 13) { return f.step(t += ms * 1'000'000ll, aim, counts); }
};
void following() {
    Run r;
    for (int i = 0; i < 100; ++i) {
        const Look l = r.at({.5f * d * std::sin(i * .9f), .4f * d * std::cos(i * .7f)});
        check(l.side == 0 && l.up == 0, "a torso that breathes leaves the circle in the middle", l.side, l.up);
    }
    // It goes to the aim and stays there.
    Look l;
    for (int i = 0; i < 60; ++i) l = r.at({0, -10 * d});
    check(close(l.up, -10 * d, .01f * d), "ten degrees down", l.up / d);
    // Trembling of .3 degrees at 9 Hz about it: less than a quarter is left.
    float low = 1, high = -1;
    for (int i = 0; i < 150; ++i) {
        l = r.at({0, (-10 + .3f * std::sin(i * .0133f * 9 * 6.2832f)) * d});
        if (i > 50) { low = std::min(low, l.up); high = std::max(high, l.up); }
    }
    check(high - low < .25f * .6f * d, "without the trembling", (high - low) / d);
    // A steady turn: never far behind.
    float behind = 0;
    for (int i = 0; i < 80; ++i) {
        const Look aim{60 * d * .0133f * i, -10 * d};
        l = r.at(aim);
        behind = std::max(behind, size(between(l, aim)));
    }
    check(behind < 3 * d, "60 degrees a second", behind / d);
    // Round the back it does not swing through the front.
    for (int i = 0; i < 60; ++i) l = r.at({170 * d, 0});
    for (int i = 0; i < 60; ++i) {
        const Look aim{turn((170 + i) * d), 0};
        l = r.at(aim);
        check(size(between(l, aim)) < 4 * d, "round the back", l.side / d, aim.side / d);
    }
    // The same pair again: the same answer, and nothing goes on.
    const Look a = r.f.step(r.t, {0, 0}, true), b = r.f.step(r.t, {0, 0}, true);
    check(a.side == b.side && a.up == b.up && a.side == l.side, "the second eye");
    // Nobody aims: into the middle, not at a jump; and back.
    for (int i = 0; i < 60; ++i) l = r.at({0, 20 * d});
    float step = 0, before = l.up;
    for (int i = 0; i < 40; ++i) { l = r.at({0, 20 * d}, false); step = std::max(step, std::abs(l.up - before)); before = l.up; }
    check(l.up == 0 && step < 2 * d, "given up", l.up / d, step / d);
    for (int i = 0; i < 40; ++i) l = r.at({0, 20 * d});
    check(close(l.up, 20 * d, .01f * d), "taken over", l.up / d);
    l = r.at({0, -20 * d}, true, 900);
    check(close(l.up, -20 * d, .01f * d), "after a page of the game it is there at once", l.up / d);
}
void onDisplay() {
    const float rest = .95f * d;
    for (const Vec home : {SeatTravel::rest, Vec{0, -.078f, .11f}}) {      // the usual place, and the user's own of 2026-12-24
        for (const Look l : {Look{}, Look{5 * d, 2 * d}, Look{-40 * d, 30 * d}}) {
            const Spot s = place(l, home);
            check(s.at.side == l.side && s.at.up == l.up && size(s.beyond) == 0, "on the display it is where the AC aims", s.at.side / d, s.at.up / d);
        }
    }
    // Behind the instruments and under them too, down to the pilot's feet: on the way back it moves with the aim at once (BACKLOG 151).
    for (const Vec home : {SeatTravel::rest, Vec{0, -.078f, .11f}}) for (int side = -90; side <= 90; side += 15) for (int up = -88; up <= 56; up += 4) {
        const Spot s = place({side * d, up * d}, home);
        check(s.at.up == up * d && s.at.side == side * d && size(s.beyond) == 0, "wherever the AC aims", s.at.side / d, s.at.up / d);
        check(close(s.below, horizon(home, s.at.side) - up * d, 1e-5f), "how far it is under the edge", s.below / d);
    }
    check(place({}, SeatTravel::rest).below < -10 * d && place({}, Vec{0, -.078f, .11f}).below < -10 * d, "at rest it is well over the edge");
    for (int i = 0; i <= 30; ++i) for (int k = 0; k <= 20; ++k) for (int side = -90; side <= 90; side += 15) {
        const Vec home{0, SeatTravel::down + .01f * i, SeatTravel::rear + .02f * k};
        float before = -9;
        for (int up = -88; up <= 88; up += 4) {
            const Spot s = place({side * d, up * d}, home);
            check(s.at.up >= before, "further up is never lower", s.at.up / d, before / d);
            check(s.at.up <= kTop, "and is not behind the pilot", s.at.up / d);
            check(s.ahead.up + rest - 6.4f * d >= horizon(home, s.at.side) - .001f, "ahead there are no marks for what is behind the instruments", s.ahead.up / d);
            before = s.at.up;
        }
        check(place({side * d, 20 * d}, home).at.up > place({side * d, 0}, home).at.up + 10 * d, "and up is up");
    }
    const Spot back = place({170 * d, 0}, SeatTravel::rest);
    check(back.at.side <= kSide && back.beyond.side > 60 * d, "behind the pilot: at the side", back.at.side / d, back.beyond.side / d);
    const Spot up = place({0, 40 * d}, SeatTravel::rest);
    check(up.ahead.up > 39 * d && size(up.beyond) == 0, "far up it is there, and the marks ahead tell of it");
}
}  // namespace

int main() {
    aimSeen();
    following();
    onDisplay();
    std::printf(failures ? "%d failures\n" : "hud_aim PASS\n", failures);
    return failures != 0;
}
