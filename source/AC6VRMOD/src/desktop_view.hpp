#pragma once
// The cockpit on the monitor, without a headset (BACKLOG 50, docs/desktop_cockpit.md): where the one eye is and what the
// window shows of it. viewmode::desktop() says that the game was started for it.
//
// The eye stays at the pilot's place in the seat. It always looks the way the AC aims: the aim is at one and the same
// place of the window, a little above its middle, so that the instruments are in the picture too. "Up" is that of the
// seat: when the AC leans, the ground outside leans, not the cabin.
//
//   AC6VR_DESKTOP_VIEW=<height>,<aim>,<HUD>[,<widest>]   for tries: degrees from top to bottom, and in per cent of the window's
//                                             height the aim from the top and the height of the game's HUD (0: as large
//                                             as the world behind it, see hudGrid); degrees from
//                                             left to right that a wide window has at most. Up to four of them
//                                             with '/' between take turns, 3 s each by the PC's clock (GetTickCount64)
#include "controls.hpp"
#include "desktop_hud.hpp"
#include "hud_stage.hpp"
#include "window_mirror.hpp"
#include <Xinput.h>
#include <array>
#include <cwchar>

namespace ac6::desktop {
struct Framing {
    float height = 60.f;    // degrees, top to bottom
    float aim = .37f;       // of the window, from the top
    float hud = 0;          // the HUD's height; 0: what the game's own camera makes of it
    float widest = 130.f;   // degrees, left to right: a wider window than 32:9 (128) shows less above and below, down to instruments that are cut
    [[nodiscard]] static Framing parse(const wchar_t* text) {
        Framing f;
        int h{}, a{}, u{}, w{};
        const int n = text ? swscanf_s(text, L"%d,%d,%d,%d", &h, &a, &u, &w) : 0;
        if (n >= 3 && h >= 30 && h <= 100 && a >= 20 && a <= 60 && (!u || u >= 30) && u <= 100)
            f = {float(h), a * .01f, u * .01f, n == 4 && w >= 60 && w <= 150 ? float(w) : f.widest};
        return f;
    }
    // Half the picture on a plane at 1: up, and to the side.
    [[nodiscard]] XrVector2f half(float aspect) const {
        constexpr float rad = 3.14159265f / 180;
        const float up = std::min(std::tan(.5f * height * rad), std::tan(.5f * widest * rad) / aspect);
        return {up * aspect, up};
    }
    // How far the eye looks below the aim, so that the aim comes to its place. Radians.
    [[nodiscard]] float below(float aspect) const { return std::atan((1 - 2 * aim) * half(aspect).y); }
};
struct Framings { std::array<Framing, 4> all; unsigned count = 1; };
[[nodiscard]] inline Framings framings(const wchar_t* text) {
    Framings f;
    unsigned n = 0;
    for (; text && *text && n < f.all.size(); ++n) {
        const auto* cut = wcschr(text, L'/');
        f.all[n] = Framing::parse(text);
        text = cut ? cut + 1 : nullptr;
    }
    f.count = std::max(1u, n);
    return f;
}
[[nodiscard]] inline const Framing& framing() {
    static const Framings f = [] {
        wchar_t text[64]{};
        const auto n = GetEnvironmentVariableW(L"AC6VR_DESKTOP_VIEW", text, 64);
        return framings(n && n < 64 ? text : nullptr);
    }();
    return f.all[f.count > 1 ? GetTickCount64() / 3000 % f.count : 0];
}

// Where the AC aims, by the game's own camera: one degree above that camera's middle (docs/markers.md: measured, and the game's
// circle rests 22.76 of 1080 lines above the middle, which is one degree in a view of 45). The game sometimes lets the degree
// go; circle and aim then sink together, here as well, because the HUD is as large as the world.
inline constexpr float sightUp = .0174532925f;
[[nodiscard]] inline Vec sight(const Camera& game) { return plus(scale(game.forward, std::cos(sightUp)), scale(game.up, std::sin(sightUp))); }

// Seat::locate wants two eyes. The first is the one that is drawn, exactly at the pilot's place; the second only stands
// beside it.
inline constexpr float beside = .064f;
inline void place(XrView (&eyes)[2], Rot turn, float aspect, const Framing& f = framing()) {
    const auto half = f.half(aspect);
    const float side = std::atan(half.x), up = std::atan(half.y);
    for (int i = 0; i < 2; ++i) {
        eyes[i] = {XR_TYPE_VIEW};
        eyes[i].pose = {turn, i ? rotate(turn, {beside, 0, 0}) : Vec{}};
        eyes[i].fov = {-side, side, up, -up};
    }
}

// The turn of the eye against the seat, XR axes. `aim`: the way the AC aims, in the world. Nothing for an aim along the
// seat's own upright, where left and right have no meaning: the caller keeps the turn before.
[[nodiscard]] inline std::optional<Rot> look(const Camera& seat, Vec aim, float below) {
    if (!seat.usable() || !finite(aim)) return {};
    const auto unit = [](Vec v) -> std::optional<Vec> {
        const float n = std::sqrt(dot(v, v));
        return n > .05f ? std::optional(scale(v, 1 / n)) : std::nullopt;
    };
    const auto a = unit(aim);
    const auto right = a ? unit(cross(seat.up, *a)) : std::nullopt;
    if (!right) return {};
    const Vec over = cross(*a, *right);     // the aim's own upright
    const float c = std::cos(below), s = std::sin(below);
    const Vec ahead = minus(scale(*a, c), scale(over, s)), up = plus(scale(over, c), scale(*a, s));
    // The three axes of the eye in the seat's: x right, y up, z back.
    const auto local = [&](Vec v) { return Vec{dot(v, seat.right), dot(v, seat.up), -dot(v, seat.forward)}; };
    const Vec x = local(*right), y = local(up), z = local(scale(ahead, -1));
    const float t = x.x + y.y + z.z;
    Rot q;
    if (t > 0) {
        const float w = std::sqrt(1 + t) * 2;
        q = {(y.z - z.y) / w, (z.x - x.z) / w, (x.y - y.x) / w, w / 4};
    } else if (x.x > y.y && x.x > z.z) {
        const float w = std::sqrt(1 + x.x - y.y - z.z) * 2;
        q = {w / 4, (y.x + x.y) / w, (z.x + x.z) / w, (y.z - z.y) / w};
    } else if (y.y > z.z) {
        const float w = std::sqrt(1 + y.y - x.x - z.z) * 2;
        q = {(y.x + x.y) / w, w / 4, (z.y + y.z) / w, (z.x - x.z) / w};
    } else {
        const float w = std::sqrt(1 + z.z - x.x - y.y) * 2;
        q = {(z.x + x.z) / w, (z.y + y.z) / w, w / 4, (x.y - y.x) / w};
    }
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!(n > .5f)) return {};
    return Rot{q.x / n, q.y / n, q.z / n, q.w / n};
}

// The right stick of the cabin as the player chose it (BACKLOG 63: Levers::pushUp, twist, and the game's own option for up
// and down). A tree without these: it goes with the thumb's stick. What the game gets stays the player's own pad.
template <class L> [[nodiscard]] bool thumbUpPulls(const L& levers) {
    if constexpr (requires { levers.pushUp == levers.lookReversed; }) return levers.pushUp == levers.lookReversed;
    else return false;
}
// The thumb's stick, up and down, that turns the aim upwards by `up`.
template <class L> [[nodiscard]] float thumbFor(const L& levers, float up) {
    if constexpr (requires { levers.lookReversed; }) return levers.lookReversed ? -up : up;
    else return up;
}
// One hand of the pilot, on its stick: the stick goes with the player's own, and trigger, buttons and hat are under the
// same fingers as with VR controllers (typeA in pad.hpp, the other way round). `levers`: as the frame before left them. A
// stick that was let go of wants one frame with an open hand.
template <class L> [[nodiscard]] HandInput holding(int side, const XINPUT_GAMEPAD& pad, const L& levers, const XrPosef& anchor) {
    const auto& stick = levers.side[side];
    const auto axis = [](SHORT v) { return std::max(-1.f, float(v) / 32767.f); };
    const auto down = [&](WORD bit) { return (pad.wButtons & bit) != 0; };
    HandInput h;
    h.tracked = h.oriented = true;
    h.rotation = anchor.orientation;
    h.pressure = stick.latched || !stick.blocked ? 1.f : 0.f;
    const Vec at = grips[side];
    const float x = axis(side ? pad.sThumbRX : pad.sThumbLX), up = axis(side ? pad.sThumbRY : pad.sThumbLY);
    const float y = side && thumbUpPulls(levers) ? -up : up, n = std::sqrt(x * x + y * y);
    if (stick.latched && n > .1f) {
        const float part = std::min(1.f, (n - .1f) / .85f);
        h.rotation = Handle::times(anchor.orientation, Handle::turnFor({x / n * part, y / n * part}, stick.twist));     // it leans, nothing else counts
    }
    const Vec seen = minus(at, eyePoint);
    h.position = plus(anchor.position, rotate(anchor.orientation, {seen.x, seen.y, 2 - seen.z}));
    h.trigger = float(side ? pad.bRightTrigger : pad.bLeftTrigger) / 255.f;
    h.primary = down(side ? XINPUT_GAMEPAD_A : XINPUT_GAMEPAD_X);     // the buttons of the stick, as typeA has them (pad.hpp)
    h.secondary = down(side ? XINPUT_GAMEPAD_RIGHT_SHOULDER : XINPUT_GAMEPAD_LEFT_SHOULDER);
    h.click = down(side ? XINPUT_GAMEPAD_RIGHT_THUMB : XINPUT_GAMEPAD_LEFT_THUMB);
    if (side) h.stick.y = down(XINPUT_GAMEPAD_B) ? 1.f : 0.f;
    else h.stick = {float(down(XINPUT_GAMEPAD_DPAD_RIGHT)) - float(down(XINPUT_GAMEPAD_DPAD_LEFT)),
                    float(down(XINPUT_GAMEPAD_DPAD_DOWN)) - float(down(XINPUT_GAMEPAD_DPAD_UP))};    // the scan is up on the stick (BACKLOG 182)
    return h;
}

// The window's own picture is the eye's. The HUD: the game's circle, which goes to the enemy that is locked, rests on the aim,
// and it is as large as the world behind it: what lies beside the circle in the game does so here. `view`: the game's own angle
// from top to bottom, radians; it opens in a boost. A menu of the game (`whole`) fills the window, as in the game itself:
// there is a pointer to be aimed at things.
[[nodiscard]] inline mirror::Grid eyeGrid() { return {1, 0, 0, 0, 1, 0, 0, 0, 1}; }
[[nodiscard]] inline mirror::Grid hudGrid(bool whole, float aspect, float view, const Framing& f = framing()) {
    if (whole) return eyeGrid();
    const float half = std::tan(.5f * (view > .35f && view < 1.75f ? view : .7853982f));
    const float s = f.hud > 0 ? 1 / f.hud : f.half(aspect).y / half;
    const float rest = .5f - .5f * std::tan(sightUp) / half;
    return {s, 0, .5f - .5f * s, 0, s, rest - f.aim * s, 0, 0, 1};
}
// What of the HUD is to be read keeps the game's own place and size: over the aim it would be smaller than in the game. The
// compass would lie on the instruments there; it stands on their upper edge. Shares of the stage (1920x1080), from the game's
// own layout (01_000_FE, 01_060_Caption) and the HUD of missions and lessons (400 pictures in play, 2026-12-22 and 23): nothing
// of the circle at rest reaches into them. What is there only at times (`on`) has its place only then: a target high up is
// drawn there otherwise. The red warnings stand where the arcs of a high target pass, and go with the circle.
[[nodiscard]] inline mirror::Pins pins(bool whole, float aspect, const OnHud& on = {}, const Framing& f = framing()) {
    mirror::Pins out;
    if (whole) return out;
    // The cabin's upper edge is 15.9 degrees below the aim when the seat is level with it.
    constexpr float edge = 15.3f * .0174532925f;
    const auto s = HudStage::of(uint32_t(std::lround(aspect * 1080)), 1080);
    const float w = aspect * 1080;
    const auto part = [&](float l, float t, float r, float b) {
        out.part[out.count++] = {(s.left + l * s.width) / w, (s.top + t * s.height) / 1080, (s.left + r * s.width) / w, (s.top + b * s.height) / 1080};
    };
    constexpr float gauges = .0981f, said = .2037f;                     // lower ends, lines 106 and 220
    part(0, .145f, .235f, .193f);                                       // the objective
    part(0, .270f, .054f, .538f);                                       // SPEED
    part(0, .538f, .238f, .738f);                                       // its lower end; a lesson lists its steps over it
    part(.944f, .270f, 1, .680f);                                       // ALT
    if (on.boss) part(.0417f, 0, .9583f, gauges);                       // up to three bosses beside each other
    if (on.speech) part(.239f, gauges, .761f, said);                    // who speaks, and two lines of what
    if (on.time) part(.447f, on.speech ? said : .178f, .553f, .2235f);  // the mission's time; its upper end is in the speech's part
    part(.228f, .893f, .772f, .972f);                                   // the compass, with the marks on it: the last one
    out.lift = std::max(0.f, out.part[out.count - 1][3] - (.5f + .5f * std::tan(edge - f.below(aspect)) / f.half(aspect).y));
    return out;
}
}  // namespace ac6::desktop
