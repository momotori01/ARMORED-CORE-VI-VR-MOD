#pragma once
// "SKIP: HOST ONLY" in the HUD panel, for a friend who holds a button in a cutscene (coop_skip.hpp).
#include "pause_overlay.hpp"
#include <utility>

namespace ac6::coopskip {
// The upper right corner: the subtitles of a cutscene are at the bottom.
inline constexpr report::Box kBox{1560, 60, 300, 44};
class Layer {
    report::Overlay overlay;
    std::vector<report::Rgba> art;
    bool words{};                                              // the language that is drawn: Japanese
public:
    // Leaves `bp` alone when there is nothing to show or no 16:9 panel.
    void bind(ervr::BlitParams& bp, ID3D12Device* dev, unsigned w, unsigned h, bool shown, bool japanese) {
        if (!shown || !overlay.ready(bp, dev, w, h, kBox)) return;
        if (std::exchange(words, japanese) != japanese) art.clear();
        if (art.empty()) {
            report::Ink ink;
            if (!ink.render(int(kBox.w), int(kBox.h), japanese, {{japanese ? L"スキップはホストだけが可能" : L"SKIP: HOST ONLY", 28, 22, 22, FW_SEMIBOLD}})) { overlay.fail(); return; }
            art.resize(ink.data.size());
            for (int y = 0; y < ink.height; ++y)
                for (int x = 0; x < ink.width; ++x) {
                    const size_t at = size_t(y) * ink.width + x;
                    art[at] = x < 4 ? report::Rgba{214, 66, 52, 245} : report::over({36, 51, 59, 165}, ink.data[at]);
                }
        }
        overlay.bind(bp, art);
    }
    void release() { *this = Layer{}; }
};
}  // namespace ac6::coopskip
