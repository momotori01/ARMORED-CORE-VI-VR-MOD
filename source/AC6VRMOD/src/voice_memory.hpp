#pragma once
// What of the lobby's volumes stays on the disk: the own row alone, how loud the own voice goes out and whether the
// microphone is muted. Nothing about friends, neither their numbers nor their volumes (docs/voice_lobby.md).
#include "coop_lobby_voice.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

namespace ac6 {
struct OwnVoice {
    int percent{100};              // 0..200 in steps of 10
    bool muted{};
    bool operator==(const OwnVoice&) const = default;
    static OwnVoice of(const LobbyVoice& v) { return {std::clamp(int(std::lround(v.send * 10)) * 10, 0, 200), v.sendMuted}; }
};
class OwnVoiceFile {
public:
    using Clock = std::chrono::steady_clock;
    OwnVoiceFile() = default;
    explicit OwnVoiceFile(std::filesystem::path file) : path(std::move(file)) { kept = read(); }
    // What the own row begins with.
    [[nodiscard]] OwnVoice start() const { return kept.value_or(OwnVoice{}); }
    // As it is by now, written or not.
    [[nodiscard]] OwnVoice now() const { return seen.value_or(start()); }
    // Once per frame. Without a lobby only COM can have been moved: `com` is the switch of the cabin, empty where there is
    // none, and what the list says then is nobody's wish. Written two seconds after the last change, or with it when `last`.
    bool step(const LobbyVoice& v, std::optional<bool> com, Clock::time_point now = Clock::now(), bool last = false) {
        auto is = this->now();
        if (v.room) is = OwnVoice::of(v);
        else if (com) is.muted = !*com;
        if (v.room || com) if (is != seen) { seen = is; due = now + std::chrono::seconds(2); }
        if (!seen || *seen == start() || (now < due && !last) || path.empty()) return false;
        kept = seen;                                           // not tried again when the disk says no
        return write(*seen);
    }
private:
    std::filesystem::path path;
    std::optional<OwnVoice> kept, seen;
    Clock::time_point due{};
    [[nodiscard]] std::optional<OwnVoice> read() const {
        std::ifstream in(path);
        OwnVoice v;
        bool any = false;
        for (std::string line; in && std::getline(in, line);) {
            const auto at = line.find('=');
            int n = 0;
            if (at == std::string::npos || std::from_chars(line.data() + at + 1, line.data() + line.size(), n).ec != std::errc{}) continue;
            const auto name = std::string_view(line).substr(0, at);
            if (name == "send_percent") { v.percent = std::clamp((n + 5) / 10 * 10, 0, 200); any = true; }
            if (name == "microphone") { v.muted = n == 0; any = true; }
        }
        return any ? std::optional(v) : std::nullopt;
    }
    [[nodiscard]] bool write(const OwnVoice& v) const {
        auto next = path;
        next += L".new";
        {
            std::ofstream out(next, std::ios::trunc);
            out << "; The own row of the co-op lobby. Nothing about anybody else is kept.\nsend_percent=" << v.percent
                << "\nmicrophone=" << (v.muted ? 0 : 1) << "\n";
            if (!out.flush()) return false;
        }
        std::error_code failed;
        std::filesystem::rename(next, path, failed);           // replaces the old one at once
        return !failed;
    }
};
// Opened once by the add-on, before the lobby asks for start().
inline OwnVoiceFile& ownVoice() { static OwnVoiceFile file; return file; }
}  // namespace ac6
