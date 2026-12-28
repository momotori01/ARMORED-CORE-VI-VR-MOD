#pragma once
// The parts of an eye's picture that the lens never shows (XR_KHR_visibility_mask), and how fine each part has to be.
//
// The headset takes a square picture for each eye, but its corners lie outside of the lens. The runtime tells which
// parts, as triangles: Needs::within, for those who show an eye's picture elsewhere and leave them out there.
//
// For the headset they are drawn as finely as the rest. The runtime turns a late picture after the head, and what lay in
// a corner comes into the lens: from the lens to the first coarse pixel it was only 0.35 to 1.3 degrees (Index, Quest 3,
// Vive), which a head turned at leisure passes within one frame (docs/performance.md).
// AC6VR_COARSE_CORNERS=1, for measurements: one pixel shader call for 4x4 pixels there, like the parts of the game's
// picture outside of the view (unseen_rate.hpp).
//
// AC6VR_COARSE_EDGES=1..3: also the rim of the view in blocks of 2x2, where lens and eye are blurred anyway. This one
// can be seen by looking at the rim without turning the head, so it is off unless asked for.
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include "light_level.hpp"

namespace ac6::lens {

// Triangles the lens hides: x to the right, y up, at distance one along the eye's view (as OpenXR gives them).
struct Mesh {
    std::vector<std::array<float, 2>> at;
    std::vector<uint32_t> index;
    [[nodiscard]] bool usable() const {
        return at.size() >= 3 && index.size() >= 3 && index.size() % 3 == 0 && index.size() < 60'000 &&
               std::all_of(index.begin(), index.end(), [&](uint32_t i) { return i < at.size(); }) &&
               std::all_of(at.begin(), at.end(), [](const auto& p) { return std::isfinite(p[0]) && std::isfinite(p[1]) && std::abs(p[0]) < 100 && std::abs(p[1]) < 100; });
    }
};
// The eye's picture in tangents, as in Eye of stereo.hpp.
struct Fov {
    float l{}, r{}, u{}, d{};
    bool operator==(const Fov&) const = default;
};

enum class Need : uint8_t { full, half, none };   // every pixel, blocks of 2x2, blocks of 4x4

// Degrees from the middle of the lens beyond which 2x2 is enough. 0: never.
// AC6VR_COARSE_EDGES=0..3 for measurements, else by the level of light_level.hpp.
inline constexpr std::array<float, 4> kEdges{0.f, 42.f, 36.f, 30.f};
inline int edgeStep() {
    static const int own = light::own(L"AC6VR_COARSE_EDGES", int(kEdges.size()) - 1).value;
    return own >= 0 ? own : light::level() >= light::Light ? 1 : 0;
}

inline bool coarseCorners() {
    static const bool on = light::own(L"AC6VR_COARSE_CORNERS", 1).value == 1;
    return on;
}

// A grid over one eye's picture. Asked for boxes only, so it keeps running sums.
class Needs {
public:
    static constexpr int side = 128, fine = 4;
    static constexpr int dots = side * fine;

    Needs() = default;
    // corners: what the lens hides may be coarse, too.
    Needs(const Mesh* hidden, const Fov& f, float edge, bool corners = coarseCorners()) {
        if (!(f.r - f.l > .1f) || !(f.u - f.d > .1f)) return;
        std::vector<uint8_t> dark(size_t(dots) * dots);
        if (hidden && hidden->usable()) for (size_t t = 0; t + 2 < hidden->index.size(); t += 3) {
            std::array<std::array<float, 2>, 3> p;
            for (size_t k = 0; k < 3; ++k) {
                const auto& a = hidden->at[hidden->index[t + k]];
                p[k] = {(a[0] - f.l) / (f.r - f.l) * dots - .5f, (f.u - a[1]) / (f.u - f.d) * dots - .5f};
            }
            triangle(dark, p);
        }
        // A cell counts as hidden with every dot in it and in the cells around it.
        std::vector<uint8_t> all(size_t(side) * side, 1);
        for (int y = 0; y < dots; ++y) for (int x = 0; x < dots; ++x)
            if (!dark[size_t(y) * dots + size_t(x)]) all[size_t(y / fine) * side + size_t(x / fine)] = 0;
        const float limit = edge > 0 ? std::tan(edge * .01745329252f) : 1e9f;
        std::vector<Need> need(size_t(side) * side, Need::full), draw = need;
        for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
            bool none = true;
            for (int j = std::max(0, y - 1); j <= std::min(side - 1, y + 1); ++j)
                for (int i = std::max(0, x - 1); i <= std::min(side - 1, x + 1); ++i) none = none && all[size_t(j) * side + size_t(i)];
            // The corner nearest to the middle of the lens decides.
            const float x0 = f.l + (f.r - f.l) * float(x) / side, x1 = f.l + (f.r - f.l) * float(x + 1) / side;
            const float y0 = f.u - (f.u - f.d) * float(y) / side, y1 = f.u - (f.u - f.d) * float(y + 1) / side;
            const float nx = x0 > 0 ? x0 : x1 < 0 ? -x1 : 0, ny = y1 > 0 ? y1 : y0 < 0 ? -y0 : 0;
            const Need open = nx * nx + ny * ny > limit * limit ? Need::half : Need::full;
            need[size_t(y) * side + size_t(x)] = none ? Need::none : open;
            draw[size_t(y) * side + size_t(x)] = none && corners ? Need::none : open;
        }
        for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
            const auto n = need[size_t(y) * side + size_t(x)], m = draw[size_t(y) * side + size_t(x)];
            const size_t at = size_t(y + 1) * (side + 1) + size_t(x + 1);
            const auto sum = [&](auto& s, bool one) { s[at] = s[at - 1] + s[at - side - 1] - s[at - side - 2] + one; };
            sum(fulls, n == Need::full);
            sum(halves, n == Need::half);
            sum(drawnFulls, m == Need::full);
            sum(drawnHalves, m == Need::half);
        }
        hiddenShare = 1.f - float(fulls.back() + halves.back()) / float(side * side);
        fullShare = float(fulls.back()) / float(side * side);
        known = hiddenShare > 0 || fullShare < 1;
        saves = drawnFulls.back() < side * side;
    }
    // The finest need within a box of the eye's picture, 0..1. Outside of the picture nothing is needed.
    // within: what the lens shows. drawn: how fine to draw it, where the lens may still come to when the picture is turned.
    [[nodiscard]] Need within(float u0, float v0, float u1, float v1) const { return known ? finest(fulls, halves, u0, v0, u1, v1) : Need::full; }
    [[nodiscard]] Need drawn(float u0, float v0, float u1, float v1) const { return saves ? finest(drawnFulls, drawnHalves, u0, v0, u1, v1) : Need::full; }
    [[nodiscard]] bool any() const { return known; }
    [[nodiscard]] bool coarser() const { return saves; }   // drawn() is not full everywhere
    [[nodiscard]] float hidden() const { return hiddenShare; }
    [[nodiscard]] float full() const { return known ? fullShare : 1.f; }

private:
    using Sums = std::vector<int>;
    Sums fulls = Sums(size_t(side + 1) * (side + 1)), halves = fulls, drawnFulls = fulls, drawnHalves = fulls;
    float hiddenShare{}, fullShare{1};
    bool known{}, saves{};

    static Need finest(const Sums& f, const Sums& h, float u0, float v0, float u1, float v1) {
        const auto from = [](float t) { return int(std::floor(std::clamp(t, 0.f, 1.f) * side)); };
        const auto to = [](float t) { return int(std::ceil(std::clamp(t, 0.f, 1.f) * side)); };
        const int x0 = from(u0), y0 = from(v0), x1 = to(u1), y1 = to(v1);
        if (x1 <= x0 || y1 <= y0) return Need::none;
        const auto count = [&](const auto& s) {
            const auto a = [&](int x, int y) { return s[size_t(y) * (side + 1) + size_t(x)]; };
            return a(x1, y1) - a(x0, y1) - a(x1, y0) + a(x0, y0);
        };
        return count(f) ? Need::full : count(h) ? Need::half : Need::none;
    }

    static void triangle(std::vector<uint8_t>& dark, std::array<std::array<float, 2>, 3> p) {
        float area = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]);
        if (!(std::abs(area) > 1e-6f)) return;
        if (area < 0) std::swap(p[1], p[2]);
        const auto low = [&](int k) { return std::clamp(int(std::ceil(std::min({p[0][size_t(k)], p[1][size_t(k)], p[2][size_t(k)]}) - .01f)), 0, dots); };
        const auto high = [&](int k) { return std::clamp(int(std::floor(std::max({p[0][size_t(k)], p[1][size_t(k)], p[2][size_t(k)]}) + .01f)), -1, dots - 1); };
        const int x0 = low(0), x1 = high(0), y0 = low(1), y1 = high(1);
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
            bool in = true;
            for (size_t k = 0; k < 3 && in; ++k) {
                const auto &a = p[k], &b = p[(k + 1) % 3];
                const float ex = b[0] - a[0], ey = b[1] - a[1];
                // On the line counts: the triangles share their edges.
                in = ex * (float(y) - a[1]) - ey * (float(x) - a[0]) >= -.01f * (std::abs(ex) + std::abs(ey));
            }
            if (in) dark[size_t(y) * dots + size_t(x)] = 1;
        }
    }
};

// What the lens of one eye asks for, worked out again only when the mask or the angles change.
struct Eye {
    Mesh hidden;
    Fov fov;
    Needs needs;
    uint32_t masks{};
    int edge{};
    bool ready{};
    const Needs& at(const Fov& f) {
        const int step = edgeStep();
        if (!ready || !(f == fov) || step != edge) { fov = f; edge = step; needs = Needs(&hidden, f, kEdges[size_t(step)]); ready = true; }
        return needs;
    }
    // Another number for another mask or another edge; the same again for the same ones.
    [[nodiscard]] uint32_t turn() const { return masks * uint32_t(kEdges.size()) + uint32_t(edge); }
    void set(Mesh m) {
        // The same lenses again, after a connection that broke: what was made for them stays good (unseen_rate.hpp keeps 16 sets).
        if (masks && m.at == hidden.at && m.index == hidden.index) return;
        hidden = std::move(m);
        ready = false;
        ++masks;
    }
};

// A round lens for tests without a headset: everything beyond this many degrees is hidden.
inline Mesh round(float degrees) {
    Mesh m;
    constexpr uint32_t steps = 64;
    const float r = std::tan(degrees * .01745329252f);
    for (uint32_t i = 0; i < steps; ++i) {
        const float t = 6.283185307f * float(i) / steps;
        m.at.push_back({r * std::cos(t), r * std::sin(t)});
        m.at.push_back({10 * std::cos(t), 10 * std::sin(t)});
        const uint32_t a = 2 * i, b = 2 * ((i + 1) % steps);
        for (const uint32_t k : {a, a + 1, b, b, a + 1, b + 1}) m.index.push_back(k);
    }
    return m;
}

} // namespace ac6::lens
