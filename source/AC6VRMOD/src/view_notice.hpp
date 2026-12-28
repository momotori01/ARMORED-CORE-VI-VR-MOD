#pragma once
// One line of text under the reticle, in the HUD of the game's own view: what a display of the cabin says otherwise
// (REBOOT STANDBY and READY after the AC went down). Given anew for every frame, and gone when nobody gives it.
#include "pause_overlay.hpp"
#include <algorithm>
#include <string>

namespace ac6::viewnotice {
inline constexpr report::Box kBox{580, 648, 760, 44};     // in the 1920x1080 of the HUD: its middle is at (960, 670)
// A friend can lock the squad now. In the cabin an alert says so.
[[nodiscard]] inline std::wstring friendLock(std::wstring name, bool japanese) {
    if (name.size() > 14) name = name.substr(0, 13) + L'\u2026';
    if (name.empty()) return japanese ? L"味方ロックが入りました" : L"FRIENDLY LOCK ENABLED";
    return japanese ? name + L" が味方ロックを入れました" : L"FRIENDLY LOCK ENABLED: " + name;
}
// The picture: the text in the middle, on a bar that is only as wide as it needs. Empty when it cannot be drawn.
[[nodiscard]] inline std::vector<report::Rgba> compose(std::wstring_view text) {
    constexpr int w = int(kBox.w), h = int(kBox.h), margin = 18;
    report::Ink ink;
    const bool japanese = std::any_of(text.begin(), text.end(), [](wchar_t c) { return c > 0x7F; });
    if (text.empty() || !ink.render(w, h, japanese, {{text, 4, h / 2, 26, FW_SEMIBOLD}})) return {};
    int first = w, last = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (ink.data[size_t(y) * w + x]) first = std::min(first, x), last = std::max(last, x);
    if (last < first) return {};
    const int wide = last - first + 1, left = (w - wide) / 2;
    std::vector<report::Rgba> art(size_t(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = std::max(0, left - margin); x < std::min(w, left + wide + margin); ++x) {
            const int from = x - left + first;
            const unsigned t = from >= first && from <= last ? ink.data[size_t(y) * w + from] : 0u;
            art[size_t(y) * w + x] = report::over({10, 16, 20, 140}, t);
        }
    return art;
}
class Layer {
    report::Overlay overlay;
    std::vector<report::Rgba> art;
    std::wstring drawn;
public:
    void bind(ervr::BlitParams& bp, ID3D12Device* dev, unsigned w, unsigned h, std::wstring_view text) {
        if (text.empty()) return;
        if (drawn != text) {
            art = compose(text);
            drawn = text;
        }
        if (!art.empty() && overlay.ready(bp, dev, w, h, kBox)) overlay.bind(bp, art);
    }
};
}  // namespace ac6::viewnotice
