#pragma once
// The friends on the game's compass (BACKLOG 188, docs/marker_world.md): where a mark stands, whose name is written, and where the
// compass itself is seen. The pictures are marker_sign.hpp's, the way into the eyes is marker_native.hpp's.
//
// The compass in the game's picture of 1920x1080, from recordings (hitch-1 and aim42n, three headings, 0.2 degrees): the middle is
// where the game's own camera looks, the long ticks are 22.5 degrees and 132.25 pixels apart, and the line of the ticks falls away by
// 8.5 pixels to both ends. An enemy's red square stands on that line, and so does the friend's blue one, with the name over it.
#include "hud_aim.hpp"
#include "stereo.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

namespace ac6::markercompass {
inline constexpr float middle = 960.f, line = 1006.f, sag = 8.5f, half = 455.f;     // pixels of 1920x1080
inline constexpr float degree = 132.25f / 22.5f;                                     // pixels for a degree
inline constexpr float edge = 440.f, back = 432.f;      // further round than that a friend is a chevron at the end, until it is back inside of the other
// hud_glass.hpp's compass, which tests/hud_glass.cpp compares: left, top, right and bottom in shares of the picture, and the tangent of its lower end.
inline constexpr std::array<float, 4> strip{.228f, .893f, .772f, .972f};
inline constexpr float sill = .318f, wide = .7f, tall = .39375f;    // half of the board, tangents
inline constexpr float away = 50.f;                                  // metres
inline constexpr float circleUp = (1 - 2 * 517.24f / 1080) * tall;   // the middle of the circle at rest

// How far under the line of the ticks at `at` pixels from the middle, pixels.
[[nodiscard]] constexpr float falls(float at) noexcept { return sag * (at / half) * (at / half); }

// The compass in the world of the picture: the middle of the line of the ticks, and one of its pixels to the right and up.
struct Plane {
    Vec at{}, across{}, up{};
    bool glass{};   // the headset's: it gives way to the circle (hud_glass.hpp)
    [[nodiscard]] Vec point(float right, float high) const noexcept { return plus(at, plus(scale(across, right), scale(up, high))); }
};
namespace detail {
// From the room of the headset into the world, by an eye that is known in both.
[[nodiscard]] inline Vec world(const Eye& e, Vec v) noexcept {
    const auto& q = e.view.pose.orientation;
    return plus(plus(scale(e.optical.right, dot(v, rotate(q, {1, 0, 0}))), scale(e.optical.up, dot(v, rotate(q, {0, 1, 0})))), scale(e.optical.forward, dot(v, rotate(q, {0, 0, -1}))));
}
}
// On the display of the cabin, 50 m away, where hud_glass.hpp draws it: about the recentred head, and leaning with the cabin (PITCH LOCK).
[[nodiscard]] inline std::optional<Plane> onBoard(const Pair& pair) noexcept {
    const XrPosef board = pair.board();
    const Rot cabin = board.orientation;
    const Vec head = plus(board.position, rotate(cabin, {0, 0, 2}));
    const Vec to = plus(head, rotate(cabin, {0, (sill + (strip[3] - line / 1080) * 2 * tall) * away, -away}));
    Plane p;
    p.glass = true;
    for (const auto& e : pair.eye) p.at = plus(p.at, scale(plus(e.optical.position, detail::world(e, minus(to, e.view.pose.position))), .5f));
    p.across = detail::world(pair.eye[0], rotate(cabin, {wide / 960 * away, 0, 0}));
    p.up = detail::world(pair.eye[0], rotate(cabin, {0, 2 * tall / 1080 * away, 0}));
    return finite(p.at) && finite(p.across) && finite(p.up) ? std::optional(p) : std::nullopt;
}
// On the monitor: `part` of the window's picture (shares, from the top left), `lift` higher (desktop::pins(), its last part).
[[nodiscard]] inline std::optional<Plane> onWindow(const Pair& pair, const std::array<float, 4>& part, float lift) noexcept {
    const auto& e = pair.eye[0];
    const float w = e.r - e.l, h = e.u - e.d;
    const float du = (part[2] - part[0]) / ((strip[2] - strip[0]) * 1920), dv = (part[3] - part[1]) / ((strip[3] - strip[1]) * 1080);
    const float u = part[0] + (middle - strip[0] * 1920) * du, v = part[1] + (line - strip[1] * 1080) * dv - lift;
    const float x = e.l + u * w, y = e.u - v * h;
    Plane p;
    p.at = plus(e.optical.position, scale(plus(e.optical.forward, plus(scale(e.optical.right, x), scale(e.optical.up, y))), away));
    p.across = scale(e.optical.right, du * w * away);
    p.up = scale(e.optical.up, dv * h * away);
    return w > 0 && h > 0 && finite(p.at) && finite(p.across) && finite(p.up) ? std::optional(p) : std::nullopt;
}
// How much of what stands `at` pixels from the middle is left by the circle, whose arcs come as high as this when the AC aims up.
[[nodiscard]] inline float clear(const hudaim::Spot& ring, float at) noexcept {
    const float x = at * wide / 960, y = sill + (strip[3] - (line + falls(at)) / 1080) * 2 * tall;
    const hudaim::Look here{std::atan(x), std::atan(y / std::sqrt(1 + x * x))};
    return hudaim::smooth((hudaim::size(hudaim::between({ring.at.side, std::atan(circleUp) + ring.at.up}, here)) - 7.9f * hudaim::kDegree) / (1.9f * hudaim::kDegree));
}

// As the game's compass counts: degrees to the right of where its camera looks, which never rolls, of what stands `at`, seen from `here`: the
// own AC. Not from that camera, which flies 27 m behind it: a friend at 60 m would be up to 27 degrees beside where the game has its marks.
[[nodiscard]] inline float bearing(const Camera& game, Vec here, Vec at) noexcept {
    const Vec to = minus(at, here), r = game.right;
    return std::atan2(dot(to, r), to.z * r.x - to.x * r.z) / hudaim::kDegree;
}
// A friend, in the place that it has on the co-op's board.
struct Mark {
    bool there{}, down{};
    float bearing{}, metres{};
    float name{};       // how wide what is written over it is, pixels
    // out
    bool shown{};       // false: nobody, or somebody else at the same end says it already
    bool named{};       // false: the name would lie on that of somebody who matters more
    int end{};          // -1 at the left end, 1 at the right one: further round than the compass shows
    float at{};         // pixels from the middle
    int rank{};         // 0 matters most
};
// Who has been shot down comes first, then who is nearest. Present thread; `all` is one place of the board each, frame by frame.
class Order {
    std::array<int, 8> ends{}, ranks{};
public:
    static constexpr float gap = 10.f;     // between two names, pixels
    void operator()(std::span<Mark> all) noexcept {
        std::array<size_t, 8> turn{};
        const size_t n = std::min(all.size(), turn.size());
        for (size_t i = 0; i < n; ++i) {
            auto& m = all[i];
            m.shown = m.there && std::isfinite(m.bearing) && std::isfinite(m.metres);
            m.named = false;
            m.at = m.shown ? m.bearing * degree : 0;
            const float limit = m.shown && ends[i] && (m.at > 0) == (ends[i] > 0) ? back : edge;
            m.end = !m.shown || std::abs(m.at) <= limit ? 0 : m.at > 0 ? 1 : -1;
            ends[i] = m.end;
            if (m.end) m.at = edge * float(m.end);
            turn[i] = i;
        }
        // Two at the same distance do not take turns: who has been before the other stays there until it is a tenth further away.
        const auto weight = [&](size_t i) { return all[i].metres * (1 + .05f * float(ranks[i])); };
        std::stable_sort(turn.begin(), turn.begin() + n, [&](size_t a, size_t b) {
            if (all[a].shown != all[b].shown) return all[a].shown;
            if (all[a].down != all[b].down) return all[a].down;
            return weight(a) < weight(b);
        });
        for (size_t k = 0; k < n; ++k) {
            auto& m = all[turn[k]];
            m.rank = ranks[turn[k]] = int(k);
            if (!m.shown) continue;
            const auto from = [](const Mark& a) { return a.end > 0 ? a.at - a.name : a.end < 0 ? a.at : a.at - a.name * .5f; };
            bool free = m.name > 0;
            for (size_t j = 0; j < k; ++j) {
                const auto& o = all[turn[j]];
                if (o.shown && o.end && o.end == m.end) m.shown = free = false;
                if (o.named && from(m) < from(o) + o.name + gap && from(o) < from(m) + m.name + gap) free = false;
            }
            m.named = free;
        }
    }
};
}  // namespace ac6::markercompass
