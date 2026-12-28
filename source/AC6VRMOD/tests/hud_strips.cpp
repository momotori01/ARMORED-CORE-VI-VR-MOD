// The compass and the red warning of hud_glass.hpp, for every place of the seat: the compass over all that the game writes over the
// circle, and under the bosses' gauges; the warning over the instruments, which hide what is lower. The picture itself is checked by hud_glass.cpp.
#include "hud_glass.hpp"
#include "seat_home.hpp"
#include "hud_waypoints.hpp"
#include "marker_compass.hpp"
#include <cstdio>

int main() {
    using namespace ac6;
    constexpr float d = hudaim::kDegree;
    int bad = 0, lifted = 0, places = 0;
    const auto check = [&](bool ok, const char* what, Vec home) {
        if (!ok) { std::printf("FAIL %s, seat up %.2f forward %.2f\n", what, home.y, home.z); ++bad; }
    };
    const float half = .7f * 9 / 16, high = (hudglass::compass.of[3] - hudglass::compass.of[1]) * 2 * half;    // tangents
    const float rest = std::atan((1 - 2 * hudglass::circleRest) * half), low = std::atan(hudglass::compass.sill), top = std::atan(hudglass::compass.sill + high);
    // Shares of the game's picture, from the movie of its HUD and the headset's recordings. To be read, and at its place whatever the circle
    // does: the COM's two lines, the digits of the time limit.
    for (const auto& [from, to] : {std::array{.0981f, .2037f}, std::array{.191f, .2133f}}) {
        check(std::atan((1 - 2 * from) * half) < low, "the compass over what is to be read", {});
        check(to < hudglass::circle[1] && from >= hudglass::bosses.of[3], "what is to be read stays", {});
    }
    // Left, top, right, bottom of what goes with the circle, each in one piece: "LOWER AREA LIMIT", the arcs of an attack from ahead, from
    // the left and the right, small and large, the enemy's arcs at their highest, the circle at its lowest.
    struct Part { float l, t, r, b; };
    const auto in = [](const Part& p, const std::array<float, 4>& o) { return p.l > o[0] && p.t >= o[1] - .0002f && p.r < o[2] && p.b < o[3]; };
    for (const Part& p : {Part{.405f, .2133f, .595f, .2486f}, Part{.396f, .225f, .604f, .284f}, Part{.418f, .251f, .582f, .273f}, Part{.310f, .33f, .363f, .63f},
                          Part{.637f, .33f, .690f, .63f}, Part{.42f, .2233f, .58f, .30f}, Part{.36f, .50f, .64f, .712f}}) {
        check(in(p, hudglass::circle), "what hangs on the circle is in its box", {});
        check(std::atan((1 - 2 * p.t) * half) < low, "the compass over the circle at rest", {});
    }
    // To the sides the box goes only for what is there. The steps of a lesson, on the left from .538 down, stay: the ground under them ends at .30.
    for (float x = -125; x <= 125; x += 5) {
        const auto s = hudglass::sides((x - 10) / 1920, (x + 10) / 1920, false);
        check(s[0] == hudglass::circle[0] && s[1] == hudglass::circle[2] && s[0] > .30f, "the steps of a lesson stay", {});
    }
    for (float x = -250; x <= 250; x += 5) for (const bool framed : {false, true}) {
        const auto s = hudglass::sides(x / 1920, x / 1920, framed);
        check(s[0] < (960 + x - 170) / 1920 && s[1] > (960 + x + 170) / 1920, "the whole circle in its box", {});
        check(!framed || std::abs(x) > 115 || (s[0] <= .2398f + x / 1920 && s[1] >= .7617f + x / 1920), "and the frame's arcs with all between", {});
    }
    // And below it: the arc of an attack from behind, the ACCESS prompt with its line, how far an access is.
    for (const Part& p : {Part{.396f, .7165f, .604f, .767f}, Part{.395f, .757f, .604f, .7819f}, Part{.363f, .734f, .609f, .758f}}) check(in(p, hudglass::under.of), "in the strip under the circle", {});
    check(hudglass::circle[3] <= hudglass::under.of[1] && hudglass::under.of[3] <= hudglass::alarm.of[1], "one strip under the other in the picture", {});
    check(std::abs(std::atan(hudglass::under.sill) - std::atan((1 - 2 * hudglass::under.of[3]) * half)) < .02f * d, "that strip at the game's own place", {});
    check(hudglass::lift(SeatTravel::rest, {}, hudglass::under) == 0, "and there in the usual seat", SeatTravel::rest);
    check(low - rest > 9.8f * d && std::atan(hudglass::bosses.sill) > top + .1f * d, "the compass between the circle and the bosses", {});
    check(std::atan(hudglass::bosses.sill + 2 * half * hudglass::bosses.of[3]) < 25 * d, "the bosses' gauges in sight", {});
    check(hudglass::lift(SeatTravel::rest) == 0 && hudglass::lift({}) == 0, "the usual places", SeatTravel::rest);
    for (int i = 0; i <= 30; ++i) for (int k = 0; k <= 20; ++k) {
        const Vec home{0, SeatTravel::down + .01f * i, SeatTravel::rear + .02f * k};
        const float up = hudglass::lift(home), end = up + std::atan(hudglass::alarm.sill);
        // The game's arrow to a waypoint below or behind (BACKLOG 180): in the circle's part, over the instruments as long as that is there.
        static_assert(waypoints::kArrowEnd <= hudglass::circle[3] * 1080 && waypoints::kMiddleX - waypoints::kPartSide >= hudglass::circle[0] * 1920 - .2f &&
                      waypoints::kMiddleX + waypoints::kPartSide <= hudglass::circle[2] * 1920 + .2f);
        for (float aim = -20; aim <= 20; aim += 2.5f) {
            const auto s = hudaim::place({0, aim * d}, home);
            const float to = waypoints::arrowEnd(s, home), stands = s.at.up + std::atan((1 - 2 * to / 1080) * .39375f);
            check(to <= waypoints::kArrowEnd && (to < 540 || stands > hudaim::horizon(home) + .49f * d), "the arrow over the instruments", home);
            check(aim < 0 || home.y < SeatTravel::rest.y - .06f || to == waypoints::kArrowEnd, "and at the end of the circle's part from the usual places", home);
        }
        check(up >= 0 && up < 6 * d, "the warning near its place", home);
        check(end >= hudaim::horizon(home) + .49f * d, "the warning over the instruments", home);
        check(end + 2.8f * d < low - 5 * d, "the warning under the compass", home);
        // With the circle anywhere the strip under it is seen, too; not over the middle of the circle while that is seen, and else over the ladder.
        for (const float aim : {0.f, -6.f, -40.f, -75.f}) for (const float side : {0.f, 25.f}) {
            const auto s = hudaim::place({side * d, aim * d}, home);
            const auto [under, alarm, front] = hudglass::lifts(home, s);
            const hudglass::Ladder ladder(s);
            const float to = under + std::atan(hudglass::under.sill), edge = hudaim::horizon(home, s.at.side);
            check(to >= edge + .49f * d && alarm + std::atan(hudglass::alarm.sill) >= edge + .49f * d, "the strips under the circle over the instruments", home);
            // What warns of an attack from ahead: over the circle, and over all of these where they are lifted that far. Never at the lines of the COM.
            const float foot = std::atan((1 - 2 * hudglass::front[3]) * half);
            check(front == s.at.up || (front > s.at.up && front < 0), "the attack from ahead goes with the circle", home);
            check(front + foot >= edge + .49f * d && front + foot > alarm + std::atan(hudglass::alarm.sill) + 2.7f * d, "and is over the instruments and the warning", home);
            if (aim == 0) check(front == s.at.up, "and at its place in the circle's part while that is high", home);
            if (s.below < -7 * d) check(to + 3.2f * d < s.at.up + rest - .5f * d, "the strip under the middle of the circle", home);
            if (s.below > 4 * d) {
                check(ladder.show == 1 && to > edge + .5f * d + ladder.tall, "the strip over the ladder", home);
                check(alarm + std::atan(hudglass::alarm.sill) > to + 3.2f * d, "and the warning over that", home);
                check(alarm + std::atan(hudglass::alarm.sill) + 2.8f * d < low - 5 * d, "and still far under the compass", home);
            }
        }
        ++places;
        lifted += up > 0;
    }
    // The ladder on the edge: none while the circle is well over it, all of it when the circle is behind; higher the further down the circle is.
    // It goes with the aim, up with up and by the same part of it everywhere, from the first tenth of a degree (BACKLOG 151).
    float tall = 0;
    for (int i = -60; i <= 700; ++i) {
        const auto at = [&](float up) { return hudaim::place({0, up}, SeatTravel::rest); };
        const float edge = hudaim::horizon(SeatTravel::rest);
        const hudglass::Ladder l(at(edge - .1f * d * i)), next(at(edge - .1f * d * i + .1f * d));
        check(i > -11 || l.show < 1e-4f, "no ladder with the circle over the edge", {});
        check(i < 30 || l.show == 1, "the ladder with the circle behind the instruments", {});
        check(l.tall >= tall && l.tall < 3.3f * hudglass::Ladder::rung, "the further the higher", {});
        tall = l.tall;
        const float went = std::remainder(next.first - l.first, hudglass::Ladder::rung);
        check(std::abs(went - .025f * d) < .002f * d, "it goes with the aim", {});
        int seen = 0;
        for (int k = 0; k < 9; ++k) seen += l.seen(l.first + k * hudglass::Ladder::rung) > .3f;
        check(l.seen(l.first + 5 * hudglass::Ladder::rung) == 0, "five rungs at most", {});
        if (i >= 30) check(seen >= 1 && seen <= 4, "one to four are seen", {});
        if (i == 30) check(seen <= 2, "few near the edge", {});
        if (i == 450) check(seen >= 3, "more of them far down", {});
    }
    check(lifted > 20 && lifted < places / 2, "only a low seat lifts it", {});
    {   // The friends' marks (marker_compass.hpp) are where Glass::aim draws the compass: each eye, a turned head, a leaning cabin.
        namespace mc = ac6::markercompass;
        static_assert(mc::strip == hudglass::compass.of && mc::sill == hudglass::compass.sill && mc::away == hudglass::kFar);
        static_assert(mc::circleUp == (1 - 2 * hudglass::circleRest) * mc::tall);
        const auto turned = [](Vec axis, float a) { const float s = std::sin(.5f * a); return Rot{axis.x * s, axis.y * s, axis.z * s, std::cos(.5f * a)}; };
        for (const float lean : {0.f, .4f}) for (const Rot look : {turned({0, 1, 0}, 0), turned({0, 0, 1}, .5f), after(turned({0, 1, 0}, -.4f), turned({1, 0, 0}, .2f))}) {
            Pair pair{};
            pair.panel = {turned({0, 1, 0}, .7f), {.3f, 1.2f, -1.8f}};
            pair.tilt = turned({1, 0, 0}, lean);
            const Vec head = plus(pair.panel.position, rotate(pair.panel.orientation, {0, 0, 2}));
            for (int i = 0; i < 2; ++i) {
                auto& e = pair.eye[i];
                const Rot q = after(pair.panel.orientation, look);
                const Vec aside = rotate(q, {i ? .032f : -.032f, .01f, .05f});
                e.view.pose = {q, plus(head, aside)};
                e.l = i ? -1.f : -1.2f; e.r = i ? 1.2f : 1.f; e.u = 1.1f; e.d = -1.1f;
                // The eye in the world of the picture: that is turned against the room, and somewhere else.
                const Rot w = after(turned({0, 1, 0}, 2.f), q);
                const auto out = [&](Vec v) { const Vec p = rotate(turned({0, 1, 0}, 2.f), v); return Vec{p.x, p.y, -p.z}; };
                e.optical = {};
                const Vec r = rotate(w, {1, 0, 0}), u = rotate(w, {0, 1, 0}), f = rotate(w, {0, 0, -1});
                e.optical.right = {r.x, r.y, -r.z}; e.optical.up = {u.x, u.y, -u.z}; e.optical.forward = {f.x, f.y, -f.z};
                e.optical.position = plus({1000, 50, -700}, out(aside));
            }
            const auto plane = mc::onBoard(pair);
            check(plane && plane->glass, "a plane for the compass", {});
            if (!plane) continue;
            const XrPosef board = pair.board();
            const Vec from = plus(board.position, rotate(board.orientation, {0, 0, 2}));
            for (const float x : {-440.f, 0.f, 300.f}) for (const float y : {-20.f, 0.f, 30.f}) for (const auto& e : pair.eye) {
                const float tx = (2 * ((960 + x) / 1920) - 1) * .7f, ty = (1 - 2 * ((1006 - y) / 1080)) * half, drop = hudglass::compass.sill - (1 - 2 * hudglass::compass.of[3]) * half;
                const auto drawn = hudglass::inRoom(e).see(plus(from, rotate(board.orientation, {tx * 50, (ty + drop) * 50, -50})), 0, 0);
                const auto uv = e.project(plane->point(x, y));
                const float u = .5f + .5f * drawn.clip[0] / drawn.clip[3], v = .5f - .5f * drawn.clip[1] / drawn.clip[3];
                check(uv && std::abs(uv->x - u) < 2e-4f && std::abs(uv->y - v) < 2e-4f, "a mark where the compass is drawn", {x, y, lean});
            }
        }
    }
    std::printf(bad ? "%d failures\n" : "hud_strips PASS\n", bad);
    return bad != 0;
}
