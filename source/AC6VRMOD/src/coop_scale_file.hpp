#pragma once
// The host's choice of DIFFICULTY SCALING (coop_lobby_room.hpp) from one run to the next: AC6VR.coop.ini beside the add-on.
// What else stands in it stays there. `lead=0`, by hand: the enemies of a squad are not flown by this PC when it is the host
// (coop_foes_lead.hpp); the others do as the host does.
#include "coop_lobby_room.hpp"
#include <filesystem>
#include <fstream>
#include <string>

namespace ac6::coopnative {
class ScaleFile {
public:
    explicit ScaleFile(std::filesystem::path file) : path(std::move(file)) {
        std::ifstream in(path);
        for (std::string line; in && std::getline(in, line);) {
            if (!line.starts_with(kKey)) { if (!line.empty() && line != kSays) others += line + "\n"; continue; }
            if (line.size() > kKey.size() && line[kKey.size()] >= '0' && line[kKey.size()] <= '2') kept = lobby::Scale(line[kKey.size()] - '0');
        }
    }
    // Whether the line `lead=0` stands in it.
    [[nodiscard]] static bool leads(const std::filesystem::path& file) {
        std::ifstream in(file);
        for (std::string line; in && std::getline(in, line);) if (line.starts_with("lead=0")) return false;
        return true;
    }
    [[nodiscard]] lobby::Scale start() const noexcept { return kept; }  // more and stronger ones, until the pilot has chosen
    // Every frame. True: written just now.
    bool step(lobby::Scale chosen) {
        if (chosen == kept) return false;
        kept = chosen;                                          // not tried again when the disk says no
        auto next = path;
        next += L".new";
        {
            std::ofstream out(next, std::ios::trunc);
            out << kSays << "\n" << kKey << int(chosen) << "\n" << others;
            if (!out.flush()) return false;
        }
        std::error_code failed;
        std::filesystem::rename(next, path, failed);            // replaces the old one at once
        return !failed;
    }
private:
    static constexpr std::string_view kKey = "scale_difficulty=";
    static constexpr std::string_view kSays = "; Co-op, the choice of the host: 0 = as alone, 1 = more and stronger enemies for more pilots, 2 = only stronger ones.";
    std::filesystem::path path;
    std::string others;
    lobby::Scale kept{lobby::Scale::Add};
};
}  // namespace ac6::coopnative
