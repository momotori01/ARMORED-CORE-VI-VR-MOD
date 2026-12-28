// The line under the reticle in the game's own view: that it is in the middle, whole, and goes when nobody gives it.
// view_notice_test [folder]: also the pictures, over a grey, as .ppm
#include "view_notice.hpp"
#include <cstdio>
#include <string>
using namespace ac6;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main(int argc, char** argv) {
    constexpr int w = int(viewnotice::kBox.w), h = int(viewnotice::kBox.h);
    static_assert(int(viewnotice::kBox.x * 2) + w == 1920 && int(viewnotice::kBox.y * 2) + h == 1340);   // its middle: (960, 670)
    const std::wstring lines[]{viewnotice::friendLock(std::wstring(32, L'\u6b66'), true), viewnotice::friendLock(std::wstring(32, L'W'), false), viewnotice::friendLock({}, true),
                               L"SYSTEM DOWN   WAITING FOR ALLY", L"REBOOT STANDBY 100%   ALLY OUT OF RANGE", L"REBOOT READY   A：再起動", L"REBOOT READY   A: REBOOT", L"READY",
                               L"REBOOT READY   右の板の下：再起動", L"REBOOT READY   RIGHT PAD DOWN: REBOOT"};
    int n = 0;
    for (const auto& text : lines) {
        const auto art = viewnotice::compose(text);
        CHECK(art.size() == size_t(w) * h);
        if (art.empty()) continue;
        int first = w, last = -1, bright = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const auto c = art[size_t(y) * w + x];
                if (c.a) first = std::min(first, x), last = std::max(last, x);
                bright += c.a == 255;
            }
        CHECK(first > 0 && last < w - 1);                          // nothing cut off
        CHECK(std::abs(first + last - (w - 1)) <= 1);              // in the middle
        CHECK(bright > 40);
        if (argc > 1) {
            FILE* f = nullptr;
            const auto name = std::string(argv[1]) + "/notice-" + std::to_string(n) + ".ppm";
            if (!fopen_s(&f, name.c_str(), "wb") && f) {
                std::fprintf(f, "P6 %d %d 255\n", w, h);
                for (const auto& c : art)
                    for (const uint8_t v : {c.r, c.g, c.b}) std::fputc((v * c.a + 96 * (255 - c.a)) / 255, f);
                std::fclose(f);
            }
        }
        ++n;
    }
    CHECK(viewnotice::compose(L"").empty());
    std::printf(failures ? "%d failed\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
