#pragma once
// Is the graphics memory enough for the larger pictures of the own AC (tools/HdTextures.cs)? One look per second:
//   Graphics memory: 4181 of 15300 MB          one log line for every new 256 MB
//   offline/hdtex/short.txt                    written once when it stayed full for ten seconds and the larger pictures
//                                              are in use. From revision 2 of HdTextures.cs on the launcher
//                                              then starts the next session with the game's own.
// Windows moves textures out to the PC's memory when a game holds more than its share, so the game goes on, in jerks.
// Its use then settles just below the share: "full" is 95 % of it, not more than all of it. Changes nothing in the game.
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace ac6::vram {

struct Reading { uint64_t used{}, share{}; };

class Judge {
    uint64_t next{}, since{}, told{};
    bool full{}, done{};
public:
    enum class Say : uint8_t { nothing, peak, ranShort };
    // Every frame, in ms. True once per second: time for a reading.
    [[nodiscard]] bool due(uint64_t now) noexcept {
        if (now < next) return false;
        next = now + 1000;
        return true;
    }
    [[nodiscard]] Say look(uint64_t now, Reading r) noexcept {
        if (!r.share) return Say::nothing;
        const bool was = full;
        full = r.used >= r.share / 20 * 19;
        if (full && !was) since = now;
        if (full && !done && now - since >= 10000) { done = true; return Say::ranShort; }
        if (r.used < told + (256ull << 20)) return Say::nothing;
        told = r.used;
        return Say::peak;
    }
};

// The card with this number, or none.
inline Microsoft::WRL::ComPtr<IDXGIAdapter3> card(LUID id) noexcept {
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter3> found;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) (void)factory->EnumAdapterByLuid(id, IID_PPV_ARGS(&found));
    return found;
}
inline Reading read(IDXGIAdapter3* card) noexcept {
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if (!card || FAILED(card->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) return {};
    return {info.CurrentUsage, info.Budget};
}

// Leaves the mark, if this session uses the pictures made on this PC (not a test's own ones). True: left now.
inline bool mark(const std::filesystem::path& offline, Reading r) noexcept try {
    std::ifstream profile(offline / L"offline-hd.me3");
    const std::string text{std::istreambuf_iterator<char>(profile), {}};
    if (text.find("path = 'hdtex/mod'") == text.npos) return false;
    std::ofstream out(offline / L"hdtex" / L"short.txt", std::ios::trunc);
    out << "The graphics memory was full for ten seconds: " << (r.used >> 20) << " of " << (r.share >> 20) << " MB\n";
    return out.flush().good();
} catch (...) { return false; }

class Watch {
    Judge judge;
    Microsoft::WRL::ComPtr<IDXGIAdapter3> on;
    bool asked{};
public:
    // From the thread that draws, once per frame. id(): the card's number, asked once. `addons`: offline/addons/, any text
    // a path can be made from; made into one only when it is needed. line(text) writes to the log.
    template<class Id, class Folder, class Line> void frame(uint64_t now, Id id, const Folder& addons, Line line) {
        if (!judge.due(now)) return;
        if (!asked) { asked = true; on = card(id()); }
        const auto r = read(on.Get());
        char text[128];
        switch (judge.look(now, r)) {
        case Judge::Say::nothing: return;
        case Judge::Say::peak:
            std::snprintf(text, sizeof text, "Graphics memory: %llu of %llu MB", static_cast<unsigned long long>(r.used >> 20), static_cast<unsigned long long>(r.share >> 20));
            return line(text);
        case Judge::Say::ranShort:
            const bool left = mark(std::filesystem::path(addons) / L"..", r);
            std::snprintf(text, sizeof text, "Graphics memory: full for ten seconds, %llu of %llu MB%s", static_cast<unsigned long long>(r.used >> 20), static_cast<unsigned long long>(r.share >> 20),
                left ? "; noted in hdtex/short.txt" : "");
            return line(text);
        }
    }
};

}  // namespace ac6::vram
