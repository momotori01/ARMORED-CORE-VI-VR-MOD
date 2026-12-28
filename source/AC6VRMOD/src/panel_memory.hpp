#pragma once
// What the hands have set at the left panel is there again at the next start of the game: the lever of the volume of everything, MUTE
// and VOL, in the file of the settings (AC6VR.cockpit.ini). From one sortie to the next they never change, they are one state of the
// cabin. COM is kept by the voice of the lobby, in a file of its own (voice_memory.hpp).
// Never kept, off at every sortie: ARM TRACE, AUTO SCAN, IFF OVERRIDE, the start-up switches, the purge.
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include "pause_settings.hpp"

namespace ac6::panelmemory {
struct Panel {
    int lever{};            // MasterLever::place
    bool mute{};
    int volume{};           // VOL in 99 steps, two digits of the file
    bool operator==(const Panel&) const = default;
};
[[nodiscard]] inline int steps(float volume) { return int(std::lround((volume < 0 ? 0 : volume > 1 ? 1 : volume) * 99)); }
[[nodiscard]] inline float volume(int steps) { return float(steps) / 99; }

// One value of the file, -1 where it has none. The rules of the file: options::edited.
[[nodiscard]] inline int find(std::string_view text, std::string_view name, int most) {
    for (std::string_view s = text; !s.empty();) {
        const auto end = s.find('\n');
        auto line = s.substr(0, end);
        s = end == s.npos ? std::string_view{} : s.substr(end + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.size() == name.size() + 2 && line.starts_with(name) && line[name.size()] == '=' && line.back() >= '0' && line.back() <= '0' + most) return line.back() - '0';
    }
    return -1;
}
// What the file says of the panel; `now` where it says nothing, or half.
[[nodiscard]] inline Panel read(const std::filesystem::path& file, Panel now) {
    std::error_code e;
    if (file.empty() || std::filesystem::file_size(file, e) > 1024 || e) return now;
    std::ifstream in(file, std::ios::binary);
    const std::string text(std::istreambuf_iterator<char>(in), {});
    if (!in) return now;
    const auto of = [&](int row) { const auto n = options::name(row); return find(text, n, options::most(n)); };
    if (const int v = of(options::PanelLever); v >= 0) now.lever = v - 1;
    if (const int v = of(options::PanelMute); v >= 0) now.mute = v != 0;
    const int tens = of(options::PanelTens), ones = of(options::PanelOnes);
    if (tens >= 0 && ones >= 0) now.volume = 10 * tens + ones;
    return now;
}
// Every picture: gives what has changed to `keep(row, value)`. Not while a finger still turns VOL.
class Memory {
    Panel kept{};
public:
    void begin(const Panel& p) { kept = p; }
    template <class Keep> void step(const Panel& now, bool turning, Keep&& keep) {
        if (now.lever != kept.lever) keep(options::PanelLever, now.lever + 1);
        if (now.mute != kept.mute) keep(options::PanelMute, int(now.mute));
        const int before = kept.volume;
        kept = now;
        if (turning) { kept.volume = before; return; }
        if (now.volume != before) {
            keep(options::PanelTens, now.volume / 10);
            keep(options::PanelOnes, now.volume % 10);
        }
    }
};
}  // namespace ac6::panelmemory
