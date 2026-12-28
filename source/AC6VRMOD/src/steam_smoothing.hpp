#pragma once
// Does SteamVR make pictures in between for this game ("motion smoothing")?
//
// It does so for a program that comes late: that one gets every second refresh, and SteamVR draws the other one from the last two
// pictures. The pump (xr_pace.hpp) hands something over at every refresh, the last picture once more where there is no new one. Seen
// from SteamVR it is never late (42r, 2026-12-26: up to 94 of 375 refreshes in 5 s had the old picture, and it was told 13.3 ms all
// the time), so no picture would ever be made in between. With the smoothing on, the game has the frame loop itself.
//
// OpenXR does not tell. SteamVR's own settings do, and they are written when the player changes them: they are only read here, and
// only these two of them. What is not in the player's file is as in SteamVR's default.vrsettings (on, 12-2026). Where they cannot be
// read, or say something else than was known when this was written, nothing is known: the pump stays, and the log has the reason.
//   "steamvr"            { "motionSmoothing": true }            for all games
//   "steam.app.1888160"  { "motionSmoothingOverride": 1 }       for this one: 1 on, 2 off, else as for all. No header names these
//                                                               values; they are what the user's own two changes wrote (12-25, 12-26).
#include <windows.h>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace ac6::smoothing {

// The text of `name` in the object `section` at the top of a JSON file: what is after the colon, a string without its quotes.
// Any other place where the same names stand does not count.
[[nodiscard]] inline std::optional<std::string> value(std::string_view json, std::string_view section, std::string_view name) {
    std::string at[2], last;                              // the names above the place, and the last string
    int depth = 0;
    bool named = false;                                   // after a colon
    std::string plain;
    const auto wanted = [&] { return named && depth == 2 && at[0] == section && at[1] == name; };
    for (size_t i = 0; i < json.size(); ++i) {
        const char c = json[i];
        if (c == '"') {
            std::string text;
            for (++i; i < json.size() && json[i] != '"'; ++i) {
                if (json[i] == '\\' && i + 1 < json.size()) ++i;    // \\ \" \/ : the sign itself. The names and paths here have no others
                text += json[i];
            }
            if (i >= json.size()) return {};              // half a file: it is being written
            if (wanted()) return text;
            last = std::move(text);
        } else if (c == ':') {
            if (depth >= 1 && depth <= 2) at[depth - 1] = last;
            named = true;
            plain.clear();
        } else if (c == ',' || c == '}' || c == ']') {
            if (wanted() && !plain.empty()) return plain;
            named = false;
            plain.clear();
            if (c != ',') --depth;
        } else if (c == '{' || c == '[') {
            ++depth;
            named = false;
        } else if (named && c != ' ' && c != '\t' && c != '\r' && c != '\n') plain += c;
    }
    return {};
}
// Whole: it ends where it began. SteamVR may be writing it.
[[nodiscard]] inline bool whole(std::string_view json) {
    const auto end = json.find_last_not_of(" \t\r\n");
    return end != json.npos && json[end] == '}';
}
struct Answer {
    enum class Is : uint8_t { off, on, unknown } is{Is::unknown};
    const char* why = "";                                 // unknown: what is wrong
    bool operator==(const Answer&) const = default;       // the reasons are the literals below: one place, one address
};
// `own`: the player's settings, `standard`: those SteamVR came with.
[[nodiscard]] inline Answer read(std::string_view own, std::string_view standard) {
    using enum Answer::Is;
    if (!whole(own)) return {unknown, "its settings are not whole"};
    const auto game = value(own, "steam.app.1888160", "motionSmoothingOverride");
    if (game == "1") return {on};
    if (game == "2") return {off};
    if (game && game != "0") return {unknown, "a value for this game that is not known"};
    auto all = value(own, "steamvr", "motionSmoothing");
    if (!all) all = value(standard, "steamvr", "motionSmoothing");
    if (all == "true") return {on};
    if (all == "false") return {off};
    return {unknown, all ? "a value for all games that is not known" : "it is not among its settings"};
}

[[nodiscard]] inline std::optional<std::string> load(const std::wstring& path) {
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    std::string out;
    LARGE_INTEGER size{};
    DWORD got = 0;
    bool fine = GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < 4 << 20;
    if (fine) {
        out.resize(size_t(size.QuadPart));
        fine = ReadFile(f, out.data(), DWORD(out.size()), &got, nullptr) && got == out.size();
    }
    CloseHandle(f);
    if (!fine) return {};
    return out;
}
// The first folder of `name` in openvr\openvrpaths.vrpath (LOCALAPPDATA), by which every program finds SteamVR. Empty: none.
//   "config": [ "C:/Program Files (x86)/Steam/config" ], with \\ for each separator
[[nodiscard]] inline std::wstring folder(std::string_view name) {
    wchar_t local[1024]{};
    const auto n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, DWORD(std::size(local)));
    if (!n || n >= std::size(local)) return {};
    const auto paths = load(std::wstring(local) + L"\\openvr\\openvrpaths.vrpath");
    if (!paths) return {};
    const auto key = paths->find("\"" + std::string(name) + "\"");
    if (key == paths->npos) return {};
    const auto open = paths->find('[', key), first = open == paths->npos ? open : paths->find('"', open);
    if (first == paths->npos || first > paths->find(']', open)) return {};
    std::string text;
    for (auto i = first + 1; i < paths->size() && (*paths)[i] != '"'; ++i) {
        if ((*paths)[i] == '\\' && i + 1 < paths->size()) ++i;
        text += (*paths)[i];
    }
    std::wstring wide(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0)), L'\0');
    if (!wide.empty()) MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), int(wide.size()));
    return wide;
}

// The thread that draws, once a frame. The file is looked at every two seconds, and read when it is another one.
class Watch {
    static constexpr uint64_t every = 2'000;
    std::wstring path_ = folder("config");
    std::string standard_ = load(folder("runtime") + L"\\resources\\settings\\default.vrsettings").value_or("");
    uint64_t next_{};
    FILETIME time_{};
    std::optional<Answer> told_;
public:
    // At the first call, and then whenever the answer is another one.
    [[nodiscard]] std::optional<Answer> look(uint64_t now) {
        if (now < next_) return {};
        next_ = now + every;
        WIN32_FILE_ATTRIBUTE_DATA at{};
        const auto file = path_ + L"\\steamvr.vrsettings";
        auto is = told_.value_or(Answer{Answer::Is::unknown, "its settings cannot be read"});
        if (!path_.empty() && GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &at) && CompareFileTime(&at.ftLastWriteTime, &time_)) {
            const auto text = load(file);
            if (text && (whole(*text) || !told_)) is = read(*text, standard_);
            if (text && whole(*text)) time_ = at.ftLastWriteTime;   // else once more in two seconds: SteamVR may be writing it
        }
        if (told_ == is) return {};
        told_ = is;
        return is;
    }
};

}  // namespace ac6::smoothing
