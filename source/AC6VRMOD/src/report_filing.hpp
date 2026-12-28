#pragma once
// Between the recording of a VR bug report and its zip (docs/pause_button.md). The zip is made by AC6VR.exe, whose
// background process waits for the end of the game anyway (tools/Support.cs, Reports): so there is one also when the game
// ends or crashes in the middle of the 30 seconds. They talk through two small files in the folder of the recording:
//   status.txt   from here: "recording ja" or "recording en", then "complete ja" or "complete en"
//   zip.txt      from there: the name of the zip, or "!" when it could not be made
//   names.txt    from here: names of other players that must not stay in the zip. Never goes into it; AC6VR.exe deletes it
#include "pause_button.hpp"
#include <Windows.h>
#include <string>
#include <vector>

namespace ac6::report {
inline bool put(const std::wstring& path, const std::string& text) noexcept {
    try {
        const std::wstring fresh = path + L".new";
        const HANDLE h = CreateFileW(fresh.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD n = 0;
        const bool ok = WriteFile(h, text.data(), DWORD(text.size()), &n, nullptr) && n == text.size();
        CloseHandle(h);
        return ok && MoveFileExW(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    } catch (...) { return false; }
}
// One name a line, UTF-8.
inline bool names(const std::wstring& folder, const std::vector<std::wstring>& all) noexcept {
    try {
        std::wstring text;
        for (const auto& n : all) if (!n.empty() && n.find_first_of(L"\r\n") == n.npos) text += n + L"\n";
        std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()), nullptr, nullptr);
        return out.empty() || put(folder + L"names.txt", out);
    } catch (...) { return false; }
}

class Filing {
    static constexpr uint64_t kLookMs = 500, kPatienceMs = 90000, kShownMs = 12000;
    std::wstring folder, zip;
    bool japanese{};
    Face::Line line{};
    uint64_t since{}, looked{};
    static std::string first(const std::wstring& path) {
        const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return {};
        char text[512]{};
        DWORD n = 0;
        if (!ReadFile(h, text, sizeof text, &n, nullptr)) n = 0;
        CloseHandle(h);
        const std::string all(text, n);
        const auto end = all.find('\n');
        return end == all.npos ? std::string{} : all.substr(0, all[end ? end - 1 : 0] == '\r' ? end - 1 : end);  // no line end yet: still being written
    }
public:
    // `at` ends with a backslash.
    bool begin(const std::wstring& at, bool ja) {
        folder = at;
        japanese = ja;
        line = Face::Line::none;
        zip.clear();
        return put(folder + L"status.txt", ja ? "recording ja\n" : "recording en\n");
    }
    void complete(uint64_t now) {
        line = put(folder + L"status.txt", japanese ? "complete ja\n" : "complete en\n") ? Face::Line::making : Face::Line::failed;
        since = looked = now;
    }
    void step(uint64_t now) {
        if (line == Face::Line::making && now - looked >= kLookMs) {
            looked = now;
            const auto name = first(folder + L"zip.txt");
            if (!name.empty() || now - since > kPatienceMs) {
                zip.assign(size_t(MultiByteToWideChar(CP_UTF8, 0, name.data(), int(name.size()), nullptr, 0)), L'\0');
                MultiByteToWideChar(CP_UTF8, 0, name.data(), int(name.size()), zip.data(), int(zip.size()));
                line = name.empty() || name == "!" || zip.size() > 80 ? Face::Line::failed : Face::Line::saved;
                since = now;
            }
        } else if ((line == Face::Line::saved || line == Face::Line::failed) && now - since > kShownMs) line = Face::Line::none;
    }
    [[nodiscard]] bool busy() const noexcept { return line == Face::Line::making; }
    [[nodiscard]] Face::Line state() const noexcept { return line; }
    [[nodiscard]] const std::wstring& name() const noexcept { return zip; }
    [[nodiscard]] bool ja() const noexcept { return japanese; }
};
}  // namespace ac6::report
