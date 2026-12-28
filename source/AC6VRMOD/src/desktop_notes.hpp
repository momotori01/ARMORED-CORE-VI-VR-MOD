#pragma once
// The single lines of the MOD over the game's own picture in its window (normal view on the monitor, and cutscenes there): what
// the headset has in the HUD panel, at the same places and in the same look - the line under the reticle (view_notice.hpp) and
// "SKIP: HOST ONLY" (coop_skip_layer.hpp). And the lamp of the microphone on the flat screens of the garage (voice_mark.hpp), which
// until 42t only the headset had: words, colour and level, without the little drawing.
#include "pause_canvas.hpp"
#include "voice_mark.hpp"

namespace ac6::desktop {
class WindowNotes {
public:
    // Present, once per frame and before the pages of the pause menu. `line` empty, no `skip` and no `mic`: nothing is touched.
    void draw(ID3D12Device* dev, ID3D12CommandQueue* queue, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, std::wstring_view line, bool skip,
              const voicemark::Face& mic = {}) {
        const auto said = mic.text();
        if (line.empty()) under.clear();
        if (line.empty() && !skip && said.empty()) return;
        const auto size = picture->GetDesc();
        if (!board.ready(dev, size.Format)) {   // also after HDR was switched: the strips of the line before are gone with their canvas
            under.clear();
            all.clear();
            return;
        }
        high = float(size.Height);
        if (!line.empty()) notice(line);
        all = under;
        if (skip) host();
        if (!said.empty()) lamp(mic, said);
        (void)board.paint(queue, picture, state, all);
    }
    [[nodiscard]] size_t count() const noexcept { return all.size(); }  // of the last draw()
private:
    using Quad = canvas::Quad;
    static constexpr canvas::Rgba kText{226, 243, 247}, kBar{10, 16, 20, 140}, kSkip{36, 51, 59, 165}, kRed{214, 66, 52, 245};
    canvas::Canvas board;
    std::vector<Quad> under, all;       // the line as it was whole last: a text takes a moment to be made
    float high{1080};

    static Quad fill(float x, float y, float w, float h, canvas::Rgba c) { return {{x, y, w, h}, c, c, canvas::Kind::fill}; }
    // The text from x on, `mid` its middle. The figures are letters of their own: a percentage that runs makes no new texts.
    bool say(std::vector<Quad>& to, float& x, float mid, std::wstring_view text, int size) {
        const bool japanese = std::any_of(text.begin(), text.end(), [](wchar_t c) { return c > 0x7F; });
        const auto figure = [](wchar_t c) { return c >= L'0' && c <= L'9'; };
        bool whole = true;
        for (size_t i = 0; i < text.size();) {
            size_t n = 1;
            if (!figure(text[i])) while (i + n < text.size() && !figure(text[i + n])) ++n;
            const auto* s = board.text(text.substr(i, n), {size, FW_SEMIBOLD, japanese}, high);
            i += n;
            if (!s) { whole = false; continue; }
            if (!s->wide) continue;
            const float w = s->wide / s->scale, h = s->high / s->scale;
            to.push_back({{x - 1 / s->scale, mid - h / 2, w, h}, kText, kText, canvas::Kind::text, s->at, s->wide, s->high});
            x += (s->wide - 3) / s->scale;  // a strip has an empty edge
        }
        return whole;
    }
    void notice(std::wstring_view line) {
        std::vector<Quad> next(1);
        float wide = 0;
        if (!say(next, wide, 670, line, 26)) return;
        for (auto& q : next) q.box.x += 960 - wide / 2;
        next[0] = fill(960 - wide / 2 - 18, 648, wide + 36, 44, kBar);
        under = std::move(next);
    }
    void host() {
        std::vector<Quad> next{fill(1564, 60, 296, 44, kSkip), fill(1560, 60, 4, 44, kRed)};
        float x = 1588;
        if (say(next, x, 82, L"SKIP: HOST ONLY", 22)) all.insert(all.end(), next.begin(), next.end());
    }
    void lamp(const voicemark::Face& mic, std::wstring_view said) {
        using Mic = voicemark::Mic;
        constexpr auto& b = voicemark::kBox;
        const canvas::Rgba colour = mic.mic == Mic::Open ? canvas::Rgba{121, 226, 194, 255} : mic.mic == Mic::Soon ? canvas::Rgba{240, 190, 92, 255} : canvas::Rgba{150, 162, 168, 255};
        std::vector<Quad> next{fill(b.x, b.y, b.w, b.h, {14, 21, 26, 205}), fill(b.x, b.y, b.w, 2, colour)};
        float x = b.x + 24;
        if (!say(next, x, b.y + 24, said, 21)) return;
        const bool open = mic.mic == Mic::Open;
        for (int i = 0; open && i < 4; ++i) {
            const float h = 7.f + 5.f * float(i);
            next.push_back(fill(b.x + b.w - 46.6f + 9 * float(i), b.y + 35 - h, 5.2f, h, i < mic.level ? colour : canvas::Rgba{58, 78, 84, 255}));
        }
        all.insert(all.end(), next.begin(), next.end());
    }
};
}  // namespace ac6::desktop
