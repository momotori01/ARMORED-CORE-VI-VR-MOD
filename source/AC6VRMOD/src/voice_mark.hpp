#pragma once
// The lamp of the own microphone on every flat screen of the garage, while a lobby is there: at the right end of the
// game's own help line, which no screen of the garage fills that far. It shows what is, not what is set
// (LobbyEar::mic), so nobody talks to the others without knowing it (docs/voice_lobby.md).
#include "coop_lobby_voice.hpp"
#include "pause_overlay.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string_view>

namespace ac6::voicemark {
using report::Box; using report::Ink; using report::Rgba; using Mic = LobbyEar::Mic;
inline constexpr Box kBox{1560, 1021, 324, 46};
inline constexpr float kSpeaker = 69;
struct Face {
    Mic mic{Mic::Closed};
    bool deaf{};               // MUTE, or VOL at 0: the friends are not heard
    int level{};               // 0..4 bars, how loud the own voice goes out
    bool japanese{};
    bool operator==(const Face&) const = default;
    [[nodiscard]] static Face of(const LobbyEar& ear, bool japanese, bool deaf = false) {
        const float db = ear.own > 1e-4f ? 20 * std::log10(ear.own) : -80;
        return {ear.mic, deaf && ear.mic != Mic::Closed, ear.mic == Mic::Open ? std::clamp(int((db + 48) / 10), 0, 4) : 0, japanese};
    }
    [[nodiscard]] std::wstring_view text() const {
        // Why nobody is heard comes before what the microphone does: that one is still told by its colour and its bars.
        if (deaf && mic == Mic::Muted) return japanese ? L"マイク・仲間の声 切" : L"MIC, FRIENDS OFF";
        if (deaf) return japanese ? L"仲間の声 切" : L"FRIENDS MUTED";
        switch (mic) {
        case Mic::Muted: return japanese ? L"マイク 切" : L"MIC OFF";
        case Mic::Missing: return japanese ? L"マイクなし" : L"NO MICROPHONE";
        case Mic::Soon: return japanese ? L"まもなくマイク 入" : L"MIC ON SOON";
        case Mic::Open: return japanese ? L"マイク 入" : L"MIC ON";
        default: return {};
        }
    }
    [[nodiscard]] int left() const { return deaf ? 94 : 52; }     // where the words begin
};
// How much of a pixel lies inside, from its distance to the edge.
[[nodiscard]] inline float inside(float d) { return std::clamp(.5f - d, 0.f, 1.f); }
// Capsule from (x,y0) to (x,y1) with radius r.
[[nodiscard]] inline float pill(float px, float py, float x, float y0, float y1, float r) {
    return std::hypot(px - x, py - std::clamp(py, y0, y1)) - r;
}
inline void compose(const Face& f, const Ink& ink, std::vector<Rgba>& out) {
    out.assign(ink.data.size(), {});
    const Rgba on{121, 226, 194, 255}, soon{240, 190, 92, 255}, off{150, 162, 168, 255}, strike{222, 74, 58, 255};
    const Rgba lamp = f.mic == Mic::Open ? on : f.mic == Mic::Soon ? soon : off;
    const bool dead = f.mic == Mic::Muted || f.mic == Mic::Missing;
    for (int y = 0; y < ink.height; ++y)
        for (int x = 0; x < ink.width; ++x) {
            const float px = float(x) + .5f, py = float(y) + .5f, mid = float(ink.height) / 2;
            auto p = report::over({14, 21, 26, 205}, ink.data[size_t(y) * ink.width + x]);
            const auto lay = [&](float share, Rgba c) {
                const auto mix = [&](uint8_t a, uint8_t b) { return uint8_t(std::lround(a + (b - a) * share)); };
                p = {mix(p.r, c.r), mix(p.g, c.g), mix(p.b, c.b), mix(p.a, 255)};
            };
            // The microphone: a head, the bow around it, a foot.
            const float cx = 27, top = mid - 9, low = mid - 1;
            float shape = pill(px, py, cx, top, low, 4.6f);
            shape = std::min(shape, std::max(std::abs(std::hypot(px - cx, py - low) - 8.6f) - 1.1f, low - py));
            shape = std::min(shape, std::max(std::abs(px - cx) - 1.1f, std::abs(py - (low + 10.5f)) - 2.2f));
            shape = std::min(shape, std::max(std::abs(px - cx) - 5.5f, std::abs(py - (low + 13.4f)) - 1.1f));
            lay(inside(shape), lamp);
            const auto cross = [&](float at) {
                const float along = ((px - at) + (py - mid)) * .70710678f, across = std::abs((px - at) - (py - mid)) * .70710678f;
                lay(inside(std::max(across - 3.2f, std::abs(along) - 17)), {14, 21, 26, 255});
                lay(inside(std::max(across - 1.4f, std::abs(along) - 16)), strike);
            };
            if (dead) cross(cx);
            // The speaker, struck out: a box, the cone that opens from it, one wave.
            if (f.deaf) {
                const float sx = px - kSpeaker, sy = std::abs(py - mid);
                float cone = std::max(std::abs(sx + 6) - 3, sy - 4);
                cone = std::min(cone, std::max(std::abs(sx + 1) - 4, (sy - 7 - (sx + 1)) * .70710678f));
                cone = std::min(cone, std::max(std::abs(std::hypot(sx, sy) - 9) - 1.1f, sy - sx));
                lay(inside(cone), off);
                cross(kSpeaker);
            }
            if (f.mic == Mic::Open)
                for (int i = 0; i < 4; ++i) {
                    const float bx = float(ink.width) - 44 + float(i) * 9, h = 7.f + 5.f * float(i);
                    const float bar = std::max(std::abs(px - bx) - 2.6f, std::max(mid + 12 - h - py, py - (mid + 12)));
                    lay(inside(bar), i < f.level ? on : Rgba{58, 78, 84, 255});
                }
            if (y < 2) p = lamp;                            // the edge carries the colour, readable from the corner of the eye
            out[size_t(y) * ink.width + x] = p;
        }
}
class Layer {
    report::Overlay overlay;
    std::array<Ink, 20> inks;  // language, friends, state
    std::vector<Rgba> art;
    std::optional<Face> drawn;
public:
    // Leaves `bp` alone when there is nothing to show or no 16:9 panel.
    void bind(ervr::BlitParams& bp, ID3D12Device* dev, unsigned w, unsigned h, const Face& face) {
        if (face.text().empty() || !overlay.ready(bp, dev, w, h, kBox)) return;
        auto& ink = inks[size_t(face.japanese) * 10 + size_t(face.deaf) * 5 + size_t(face.mic)];
        if (ink.data.empty() && !ink.render(int(kBox.w), int(kBox.h), face.japanese, {{face.text(), face.left(), 24, 21, FW_SEMIBOLD}})) { overlay.fail(); return; }
        if (drawn != face) { compose(face, ink, art); drawn = face; }
        overlay.bind(bp, art);
    }
    void release() { *this = Layer{}; }
};
}  // namespace ac6::voicemark
