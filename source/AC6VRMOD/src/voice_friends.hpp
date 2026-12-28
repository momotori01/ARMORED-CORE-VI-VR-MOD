#pragma once
// How loud each friend is heard here stays on the disk, and who is muted (BACKLOG 213; the user, 2026-12-27: "keep the volume of each
// person"). With the next lobby the list begins with it. The own row has a file of its own (voice_memory.hpp).
//
// No number of Steam and no name is written: a friend is a hash of his number and of a random word that only this file has. A friend who
// is as loud as everybody begins with is not in it.
#include "coop_lobby_room.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace ac6 {
class FriendVoices {
public:
    using Id = lobby::Id;
    using Sound = lobby::Sound;
    using Clock = std::chrono::steady_clock;
    static constexpr size_t kMost = 100;
    FriendVoices() = default;
    explicit FriendVoices(std::filesystem::path file) : path(std::move(file)) {
        read();
        while (!word) { std::random_device dice; word = uint64_t(dice()) << 32 ^ dice(); }
    }
    // Once per frame, `all` of the others in the lobby. Who is seen for the first time since the start of the game gets what is kept of him.
    // True: something was written, two seconds after the last change.
    template<class Ids> bool step(lobby::Room& hall, const Ids& all, Clock::time_point now = Clock::now()) {
        if (path.empty()) return false;
        for (const Id id : all) {
            if (!id) continue;
            const auto [it, fresh] = met.try_emplace(id);
            if (fresh) if (const auto k = find(key(id)); k != kept.end()) hall.sound(id, k->sound);
            const auto is = hall.sound(id);
            if (fresh) it->second = is;
            if (is == it->second) continue;
            it->second = is;
            put(key(id), is);
            due = now + std::chrono::seconds(2);
        }
        return due != Clock::time_point{} && now >= due && flush();
    }
    // Also when the game ends.
    bool flush() {
        if (due == Clock::time_point{}) return false;
        due = {};                                              // not tried again when the disk says no
        return write();
    }
private:
    struct One { uint64_t who{}; Sound sound; };
    std::filesystem::path path;
    uint64_t word{};
    std::vector<One> kept;                                     // the last one that was changed first
    std::map<Id, Sound> met;
    Clock::time_point due{};
    [[nodiscard]] uint64_t key(Id id) const {
        uint64_t x = id ^ word;
        for (int n = 0; n < 3; ++n) {
            x += 0x9E3779B97F4A7C15ULL;
            x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ULL;
            x = (x ^ x >> 27) * 0x94D049BB133111EBULL;
            x ^= x >> 31 ^ word >> 7;
        }
        return x;
    }
    [[nodiscard]] std::vector<One>::iterator find(uint64_t who) { return std::find_if(kept.begin(), kept.end(), [&](const One& o) { return o.who == who; }); }
    void put(uint64_t who, Sound s) {
        if (const auto it = find(who); it != kept.end()) kept.erase(it);
        if (!(s == Sound{})) kept.insert(kept.begin(), {who, s});
        if (kept.size() > kMost) kept.resize(kMost);
    }
    void read() {
        std::ifstream in(path);
        for (std::string line; in && std::getline(in, line);) {
            const char* const end = line.data() + line.size();
            const auto hex = [&](size_t at, uint64_t& v) { return line.size() >= at + 16 && std::from_chars(line.data() + at, line.data() + at + 16, v, 16).ptr == line.data() + at + 16; };
            if (line.starts_with("word=")) { if (uint64_t v{}; hex(5, v)) word = v; continue; }
            One o;
            int percent{};
            if (!line.starts_with("friend=") || !hex(7, o.who) || line.size() < 25 || line[23] != ' ') continue;
            if (std::from_chars(line.data() + 24, end, percent).ec != std::errc{}) continue;
            o.sound = {std::clamp((percent + 5) / 10, 0, Sound::kTop), line.find(" muted", 24) != line.npos};
            if (word && kept.size() < kMost && find(o.who) == kept.end()) kept.push_back(o);
        }
    }
    [[nodiscard]] bool write() const {
        auto next = path;
        next += L".new";
        {
            std::ofstream out(next, std::ios::trunc);
            const auto hex = [](uint64_t v) { char b[17]{}; std::snprintf(b, sizeof b, "%016llX", static_cast<unsigned long long>(v)); return std::string(b); };
            out << "; How loud each friend of the co-op lobby is heard here. No names and no numbers of Steam.\nword=" << hex(word) << "\n";
            for (const auto& o : kept) out << "friend=" << hex(o.who) << ' ' << o.sound.steps * 10 << (o.sound.muted ? " muted\n" : "\n");
            if (!out.flush()) return false;
        }
        std::error_code failed;
        std::filesystem::rename(next, path, failed);           // replaces the old one at once
        return !failed;
    }
};
// Opened once by the add-on. Without a file it keeps nothing.
inline FriendVoices& friendVoices() { static FriendVoices file; return file; }
}  // namespace ac6
