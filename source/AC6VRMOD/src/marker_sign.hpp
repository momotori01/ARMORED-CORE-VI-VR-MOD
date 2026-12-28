#pragma once
// What is written about a friend in a co-op sortie (docs/marker_world.md, BACKLOG 188). What it says comes from the co-op's
// friend_tags.hpp, drawn into the marker sheet and placed by marker_native.hpp.
//
//   on the compass   a small blue square like an enemy's red one, and the name over it. Further round than the compass shows: a chevron at
//                    that end. Shot down: amber, and how far the reboot standby is in per cent, while that is known. A name that would lie
//                    on another one is left away (marker_compass.hpp).
//   over the AC      nothing, but for the seconds after a scan of the pilot's own: the name, and the AP as a thin bar under it. Shot down:
//                    the bar is amber, and is the reboot standby. Not known: the name alone.
//   nothing was heard from its owner for a while: all of it pale.
//
// A long name gets smaller letters, and then ends in three dots.
// Present thread. GDI draws the letters: once per name, and the digits once.
#include "friend_tags.hpp"
#include "marker_frame.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ac6::nativemarker {
inline constexpr int signWide = 256, signTall = 64;  // texels of one picture
inline constexpr size_t signs = 2 * friendtags::kMost;  // the pictures: each friend's on the compass, and then each one's over the AC
struct Sign {
    std::array<wchar_t, 33> name{};
    bool there{};
    int part{-1};    // over the AC: permille of the bar in steps of 10. On the compass: per cent of the reboot standby. -1: none
    bool down{}, silent{};
    bool compass{};
    int end{};       // on the compass: -1 at its left end, 1 at the right one
    bool bare{};     // on the compass: without the name
    bool operator==(const Sign&) const = default;
};
// The name comes from another PC: nothing that is no letter gets through (line ends, marks that turn the direction of writing).
[[nodiscard]] constexpr bool letter(wchar_t c) noexcept {
    return !(c < 0x20 || (c >= 0x7F && c < 0xA0) || (c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF);
}
[[nodiscard]] inline Sign sign(const friendtags::Tag& t) noexcept {
    Sign s;
    s.there = true;
    size_t n = 0;
    for (const wchar_t c : t.name) if (letter(c) && n + 1 < s.name.size()) s.name[n++] = c;
    s.down = t.down;
    s.silent = t.silent;
    const auto step = [](float v) { return v > 0 ? std::clamp(int(std::lround(v * 100.f)) * 10, 10, 1000) : 0; };
    if (t.down) {
        if (t.reboot >= 0) s.part = std::min(t.reboot, 100) * 10;
    } else if (t.full > 0) s.part = step(float(std::max(t.ap, 0)) / float(t.full));
    return s;
}
[[nodiscard]] inline Sign onCompass(const friendtags::Tag& t) noexcept {
    Sign s = sign(t);
    s.compass = true;
    s.part = t.down && t.reboot >= 0 ? std::min(t.reboot, 100) : -1;    // the AP is not said there
    return s;
}

class SignPainter {
public:
    using Picture = std::array<uint32_t, size_t(signWide) * signTall>;  // premultiplied, R in the low byte
    // On the compass: pixels of the game's picture of 1920x1080 for a texel, the row of the line that the mark stands on, and the texels
    // from there to the outside of the square.
    static constexpr float fine = 1 / 1.5f, markLine = 45.5f, square = 10.5f;
    // What paint() draws, rims included: columns from left to right, and the one that stands at the place of the friend. Over an AC that is the middle.
    struct Extent { int left{}, right{}; float anchor{}; [[nodiscard]] int width() const noexcept { return right - left; } };
    [[nodiscard]] Extent extent(const Sign& s, size_t slot) noexcept {
        if (!s.there) return {};
        if (!s.compass) {
            const int text = std::max(words(s, slot), s.part >= 0 ? barWide : 0), all_ = text > 0 ? std::min(text + 2 * (rim + 1), signWide) : 0;
            return {(signWide - all_) / 2, (signWide - all_) / 2 + all_, signWide * .5f};
        }
        const int text = said(s, slot), half = int(square + .5f) + rim + 1;
        if (s.end) {                                                    // the end of the text is over the outside of the chevron
            const int out = int(square) + rim + 1, all_ = std::min(std::max(text + rim + 1, half + int(square)) + rim + 1, signWide);
            return s.end > 0 ? Extent{signWide - all_, signWide, float(signWide - out)} : Extent{0, all_, float(out)};
        }
        const int side = std::max(half, text / 2 + rim + 2);
        return {signWide / 2 - side, signWide / 2 + side, signWide * .5f};
    }
    // How wide what is said on the compass is, texels: the name, and the per cent.
    [[nodiscard]] int said(const Sign& s, size_t slot) noexcept {
        if (!s.there || s.bare) return 0;
        const int n = name(s, slot).width, p = s.part >= 0 ? number(s.part) : 0;
        return n + p + (n && p ? space : 0);
    }
    // The same over an AC: the name, and the per cent of who is shot down.
    [[nodiscard]] int words(const Sign& s, size_t slot) noexcept {
        const int n = name(s, slot).width, p = s.down && s.part >= 0 ? number(s.part / 10) : 0;
        return n + p + (n && p ? space : 0);
    }
    void paint(Picture& out, const Sign& s, size_t slot) noexcept {
        out.fill(0);
        if (!s.there) return;
        for (auto* p : {&upper, &lower, &rail}) p->fill(0);
        const auto e = extent(s, slot);
        if (s.compass) {
            if (s.end) chevron(e.anchor, float(s.end)); else box(e.anchor);
            if (const int text = said(s, slot)) {
                int x = s.end > 0 ? e.right - rim - 1 - text : s.end < 0 ? e.left + rim + 1 : (signWide - text) / 2;
                const auto& n = name(s, slot);
                put(lower, n, x, saidLine);
                if (s.part >= 0) digits(s.part, x + (n.width ? n.width + space : 0), saidLine);
            }
        } else {
            const auto& n = name(s, slot);
            const int x = (signWide - words(s, slot)) / 2;
            put(s.down ? lower : upper, n, x, nameLine);        // shot down: all of it amber, as on the compass
            if (s.down && s.part >= 0) digits(s.part / 10, x + (n.width ? n.width + space : 0), nameLine);
            if (s.part >= 0) {
                const float lit = float(barWide) * float(s.part) * .001f;
                for (int y = barTop; y < barTop + barTall; ++y) for (int i = 0; i < barWide; ++i) {
                    const size_t at = size_t(y) * signWide + size_t((signWide - barWide) / 2 + i);
                    rail[at] = 255;
                    lower[at] = uint8_t(std::lround(std::clamp(lit - float(i), 0.f, 1.f) * 255.f));
                }
            }
        }
        const Ink line = s.down ? Ink{1.f, .72f, .18f} : Ink{.45f, .82f, 1.f}, white{.90f, .96f, 1.f};
        const float strength = s.silent ? .45f : 1.f, dark = s.compass ? .50f : .60f;
        all.fill(0);
        // The rim: ink no more than two texels away. Three texels wide in the rows two away, five in the others.
        for (int y = 0; y < signTall; ++y) for (int x = e.left; x < e.right; ++x) {
            const size_t at = size_t(y) * signWide + size_t(x);
            all[size_t(y + rim) * padWide + size_t(x + rim)] = std::max({upper[at], lower[at], rail[at]});
        }
        for (size_t i = rim; i + rim < all.size(); ++i) {
            slim[i] = std::max({all[i - 1], all[i], all[i + 1]});
            broad[i] = std::max({slim[i], all[i - 2], all[i + 2]});
        }
        for (int y = 1; y + 1 < signTall; ++y) for (int x = std::max(e.left, 1); x < std::min(e.right, signWide - 1); ++x) {
            const size_t here = size_t(y + rim) * padWide + size_t(x + rim);
            const uint8_t near_ = std::max({broad[here - padWide], broad[here], broad[here + padWide], slim[here - 2 * padWide], slim[here + 2 * padWide]});
            if (!near_) continue;
            const size_t at = size_t(y) * signWide + size_t(x);
            std::array<float, 4> p{0, 0, 0, dark * float(near_) / 255.f};  // the rim: dark, as around the other marks
            over(p, line, .25f * float(rail[at]) / 255.f);
            over(p, line, float(lower[at]) / 255.f);
            over(p, white, float(upper[at]) / 255.f);
            uint32_t texel = 0;
            for (int k = 0; k < 4; ++k) texel |= uint32_t(std::clamp(int(p[size_t(k)] * strength * 255.f + .5f), 0, 255)) << (8 * k);
            out[at] = texel;
        }
    }
private:
    struct Ink { float r, g, b; };
    struct Letters { int width{}, height{}, base{}; std::vector<uint8_t> cover; };  // base: the line they stand on, from the top
    using Plane = std::array<uint8_t, size_t(signWide) * signTall>;
    static constexpr int rim = 2, nameLine = 48, barTop = 57, barTall = 4, barWide = 96, nameSize = 28, nameLeast = 21;
    // On the compass: the line of the text, its size, how wide a name may be, and what is between it and the number.
    static constexpr int saidLine = 27, saidSize = 25, saidLeast = 23, saidWide = 176, space = 8;
    static constexpr int numberWide = 78;       // room for "100%" and what is before it, beside a name over an AC
    struct Name { std::array<wchar_t, 33> text{}; bool compass{}; int widest{}; Letters letters; };
    std::array<Name, signs> names;
    std::array<Letters, 11> digit;  // 0..9 and %
    bool made{};
    Plane upper{}, lower{}, rail{};
    static constexpr size_t padWide = size_t(signWide) + 2 * rim;
    std::array<uint8_t, padWide * (size_t(signTall) + 2 * rim)> all{}, slim{}, broad{};  // with a margin of nothing

    static void over(std::array<float, 4>& p, Ink c, float a) noexcept {
        const float keep = 1 - a;
        p = {c.r * a + p[0] * keep, c.g * a + p[1] * keep, c.b * a + p[2] * keep, a + p[3] * keep};
    }
    static void put(Plane& to, const Letters& l, int left, int line) noexcept {
        for (int y = 0; y < l.height; ++y) for (int x = 0; x < l.width; ++x) {
            const int u = left + x, v = line - l.base + y;
            if (u < 1 || v < 1 || u + 1 >= signWide || v + 1 >= signTall) continue;
            auto& p = to[size_t(v) * signWide + size_t(u)];
            p = std::max(p, l.cover[size_t(y) * size_t(l.width) + size_t(x)]);
        }
    }
    template <class Cover> void ink(float anchor, Cover cover) noexcept {      // cover(x, y): from the place of the friend, texels
        for (int y = int(markLine) - 12; y <= int(markLine) + 12; ++y) for (int x = int(anchor) - 12; x <= int(anchor) + 12; ++x) {
            if (x < 1 || x + 1 >= signWide) continue;
            auto& p = lower[size_t(y) * signWide + size_t(x)];
            p = std::max(p, uint8_t(std::lround(255.f * std::clamp(cover(float(x) + .5f - anchor, float(y) + .5f - markLine), 0.f, 1.f))));
        }
    }
    // A frame with a square in it, as the game draws an enemy.
    void box(float anchor) noexcept {
        ink(anchor, [](float x, float y) {
            const float d = std::max(std::abs(x), std::abs(y));
            return std::max(std::min(square + .5f - d, d - 7.5f), 5.5f - d);
        });
    }
    void chevron(float anchor, float way) noexcept {
        ink(anchor, [way](float x, float y) {                       // from (-5, +-9.5) to the point at (5, 0)
            const float u = x * way + 5.f, v = 9.5f - std::abs(y), k = std::clamp((u * 10.f + v * 9.5f) / (100.f + 90.25f), 0.f, 1.f);
            return 2.1f - std::hypot(u - 10.f * k, v - 9.5f * k);
        });
    }
    static std::array<int, 4> split(int v) noexcept { return {v >= 100 ? v / 100 % 10 : -1, v >= 10 ? v / 10 % 10 : -1, v % 10, 10}; }
    int number(int v) noexcept {
        if (!made) {
            made = true;
            for (size_t i = 0; i < digit.size(); ++i) digit[i] = draw(std::wstring(1, i < 10 ? wchar_t(L'0' + i) : L'%'), saidSize, saidSize, signWide, FW_SEMIBOLD);
        }
        int w = 0;
        for (const int d : split(v)) if (d >= 0) w += digit[size_t(d)].width;
        return w;
    }
    void digits(int v, int x, int line) noexcept { for (const int d : split(v)) if (d >= 0) { put(lower, digit[size_t(d)], x, line); x += digit[size_t(d)].width; } }
    const Letters& name(const Sign& s, size_t slot) noexcept {
        auto& n = names[slot % names.size()];
        const int widest = s.compass ? saidWide : signWide - 2 * (rim + 1) - (s.down && s.part >= 0 ? numberWide : 0);
        if (n.text != s.name || n.compass != s.compass || n.widest != widest) {
            n.letters = {};
            n.text = s.name;
            n.compass = s.compass;
            n.widest = widest;
            if (s.name[0]) n.letters = s.compass ? draw(s.name.data(), saidSize, saidLeast, widest, FW_SEMIBOLD) : draw(s.name.data(), nameSize, nameLeast, widest, FW_BOLD);
        }
        return n.letters;
    }
    // `text` in letters of `size` texels, smaller ones down to `least` when it is wider than `widest`, then cut.
    static Letters draw(std::wstring text, int size, int least, int widest, int weight) noexcept try {
        Letters out;
        const HDC dc = CreateCompatibleDC(nullptr);
        if (!dc) return out;
        constexpr int w = signWide, h = 48;
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
        void* bits{};
        const HBITMAP picture = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        const HGDIOBJ before = picture ? SelectObject(dc, picture) : nullptr;
        if (before && bits) {
            SetTextColor(dc, RGB(255, 255, 255));
            SetBkMode(dc, TRANSPARENT);
            for (bool done = false; !done;) {
                const HFONT font = CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                               ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Yu Gothic UI");
                const HGDIOBJ prior = font ? SelectObject(dc, font) : nullptr;
                SIZE dim{};
                TEXTMETRICW metric{};
                bool ok = prior && GetTextMetricsW(dc, &metric) && GetTextExtentPoint32W(dc, text.data(), int(text.size()), &dim);
                if (ok && dim.cx > widest && size > least) {
                    size = std::clamp(size * widest / int(dim.cx), least, size - 1);
                    ok = false;
                } else {
                    done = true;
                    if (ok && dim.cx > widest) {
                        std::wstring shorter = text;
                        do {
                            shorter.pop_back();
                            if (!shorter.empty() && shorter.back() >= 0xD800 && shorter.back() < 0xDC00) shorter.pop_back();  // half a letter
                            text = shorter + L'\u2026';
                            ok = GetTextExtentPoint32W(dc, text.data(), int(text.size()), &dim);
                        } while (ok && dim.cx > widest && !shorter.empty());
                    }
                }
                // Baselines of all sizes at the same height: the bitmap has room for the largest.
                if (ok && done && dim.cx > 0 && dim.cx <= w && TextOutW(dc, 0, 34 - metric.tmAscent, text.data(), int(text.size())) && GdiFlush()) {
                    out = {int(dim.cx), h, 34, std::vector<uint8_t>(size_t(dim.cx) * h)};
                    const auto* from = static_cast<const uint8_t*>(bits);
                    for (int y = 0; y < h; ++y) for (int x = 0; x < out.width; ++x) out.cover[size_t(y) * size_t(out.width) + size_t(x)] = from[4 * (size_t(y) * w + size_t(x)) + 1];
                }
                if (prior) SelectObject(dc, prior);
                if (font) DeleteObject(font); else done = true;
            }
        }
        if (before) SelectObject(dc, before);
        if (picture) DeleteObject(picture);
        DeleteDC(dc);
        return out;
    } catch (...) { return {}; }
};

// ---------------------------------------------------------------- placement
// Over the AC, in tangents of the headset's view. A name's letters are about 0.9 degrees high up close and 0.7 far away, which is as
// small as Japanese can be read in a headset. The whole picture is at most 8 degrees wide.
inline constexpr float signSpan = .14f, signOverHead = 11.5f;  // metres from the feet to the lower edge, an AC is 10 m high
[[nodiscard]] inline float signScale(float metres) noexcept { return metres > 0 ? std::clamp(.8f + 30.f / metres, .8f, 1.f) : 1.f; }
inline constexpr float signSteady = .8f;     // of a name that is always there (ALLY TAG): the smallest that can be read, near and far
// ALLY TAG: what is left of such a name near the pilot, where it would be in the way, and over or beside other marks: `gap` is what is free
// between the two, `aim` how far it is from the middle of the pilot's own circle, both in radians.
[[nodiscard]] inline float quiet(float metres, float gap, float aim) noexcept {
    const auto from = [](float x, float low, float high, float least) { return least + (1 - least) * hudaim::smooth((x - low) / (high - low)); };
    return from(metres, 15, 40, .6f) * std::min(from(gap, 0, .02f, .4f), from(aim, 7.9f * hudaim::kDegree, 9.8f * hudaim::kDegree, .6f));
}
// What stands at an AC already, the ring of the lock and its arcs: the sign is over it.
struct Round { Vec centre{}; float radius{}; };
struct SignPlace {
    Vec foot{};
    int width{};       // of SignPainter::extent(), 0: nothing to place
    Vec point{};       // out: the middle of the picture
    XrVector2f span{}; // out
    bool placed{};     // out: it is in front of the pilot
};
// Over the AC, over the marks that stand at the same AC, and one over the other when friends are in one line.
// `steady`: their size, 0 for the one of the distance.
inline void placeSigns(std::span<SignPlace> all, std::span<const Round> rounds, const Pair& pair, float steady = 0) noexcept {
    const auto &a = pair.eye[0].optical, &b = pair.eye[1].optical;
    const Vec from = scale(plus(a.position, b.position), .5f), ahead = scale(plus(a.forward, b.forward), .5f), up = scale(plus(a.up, b.up), .5f), right = scale(plus(a.right, b.right), .5f);
    struct Spot { float x, y, depth; };
    const auto spot = [&](Vec p) { const Vec to = minus(p, from); const float z = dot(to, ahead); return Spot{dot(to, right) / z, dot(to, up) / z, z}; };
    std::array<Spot, friendtags::kMost> low{};  // the middle of the lower edge
    for (size_t i = 0; i < all.size() && i < low.size(); ++i) {
        auto& s = all[i];
        s.placed = false;
        if (s.width <= 0) continue;
        const Vec head = plus(s.foot, {0, signOverHead, 0});
        low[i] = spot(head);
        if (!(low[i].depth > 0) || !std::isfinite(low[i].x + low[i].y)) continue;
        const Vec to = minus(s.foot, from);
        const float size = (steady > 0 ? steady : signScale(std::sqrt(dot(to, to)))) * signSpan / float(signWide);
        s.span = {size * float(s.width), size * float(signTall)};
        s.placed = true;
        const float first = low[i].y;
        for (const auto& r : rounds) {
            const Vec apart = minus(r.centre, s.foot);
            const auto c = spot(r.centre);
            if (!(dot(apart, apart) < 15.f * 15.f) || !(c.depth > 0)) continue;  // it stands at another one
            const float aside = std::max(0.f, std::abs(low[i].x - c.x) - s.span.x * .5f);
            if (aside < r.radius) low[i].y = std::max(low[i].y, c.y + std::sqrt(r.radius * r.radius - aside * aside));
        }
        for (size_t turn = 0; turn < i; ++turn) for (size_t j = 0; j < i; ++j)
            if (all[j].placed && std::abs(low[i].x - low[j].x) < (s.span.x + all[j].span.x) * .5f && low[i].y < low[j].y + all[j].span.y && low[j].y < low[i].y + s.span.y)
                low[i].y = low[j].y + all[j].span.y;
        s.point = plus(head, scale(up, (low[i].y - first + s.span.y * .5f) * low[i].depth));
    }
}
}  // namespace ac6::nativemarker
