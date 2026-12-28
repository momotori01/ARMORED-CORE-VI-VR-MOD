#pragma once
// The VR bug report of the pause menu (AC6仕様.txt; docs/pause_button.md), after the Enshrouded VR MOD's: what the player reads about
// it, and what is recorded. The row that starts it is in pause_menu.hpp. No drawing, no files, no input here.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace ac6::report {
struct Words {
    std::wstring_view press;                   // the row
    std::array<std::wstring_view, 2> ready;    // in its place once it is pressed
    std::wstring_view busy;                    // and while the report before is not finished
    std::array<std::wstring_view, 10> about;
};
[[nodiscard]] constexpr Words words(bool ja) {
    if (ja) return {L"記録する", {L"記録の準備ができた。", L"メニューを閉じると、30 秒間の記録が始まる。"}, L"前の記録が終わると、もう一度使用できる。",
                    {L"ゲームを再開した後の 30 秒間、両目のスクリーンショットと", L"詳細なログを記録する。", L"",
                     L"ゲームのフォルダに「AC6VR_不具合の記録_（日時）.zip」ができる。", L"（Steam の「管理」→「ローカルファイルを閲覧」で開く場所）",
                     L"不具合の内容の説明と一緒に送ること。自動では送信しない。", L"", L"※ このログに個人情報は含まれない。",
                     L"　 ユーザー名は <user> <player-1> に置き換える。", L"　 スクリーンショットに個人情報を写さないこと。"}};
    return {L"Record", {L"Ready to record.", L"The 30 seconds start when you close this menu."}, L"Can be used again when the last report is finished.",
            {L"Screenshots of both eyes and a detailed log, for 30 seconds from the", L"moment you return to the game.", L"",
             L"AC6VR_bug_report_(date).zip appears in the game's folder", L"(Steam: Manage, Browse local files). Please send it with a short",
             L"description of the problem. Nothing is sent by itself.", L"", L"This log contains no personal information. User names are replaced",
             L"with <user> and <player-1>. Please make sure that the screenshots", L"do not show any."}};
}

// The line at the top edge during play.
struct Face {
    enum class Line : uint8_t { none, recording, making, saved, failed };
    Line line{};
    bool japanese{};
    int left{};              // seconds, while recording
    std::wstring_view name;  // of the zip
    bool operator==(const Face&) const = default;
};
[[nodiscard]] inline std::wstring text(const Face& f) {
    const bool ja = f.japanese;
    switch (f.line) {
    case Face::Line::recording: return ja ? L"● 不具合を記録中　あと " + std::to_wstring(f.left) + L" 秒" : L"● Bug report: recording, " + std::to_wstring(f.left) + L" s left";
    case Face::Line::making: return ja ? L"不具合の記録：zip を作成中" : L"Bug report: making the zip";
    case Face::Line::saved: return (ja ? L"不具合の記録を保存した：" : L"Bug report saved: ") + std::wstring(f.name);
    case Face::Line::failed: return ja ? L"不具合の記録：zip は、ゲームの終了後に AC6VR.exe が作成する" : L"Bug report: AC6VR.exe makes the zip after the game";
    default: return {};
    }
}

// What is recorded after the press: the pause as it stands, then 30 seconds of play. A pause in between stops the clock.
class Take {
    static constexpr uint64_t kNowMs = 3000, kAfterMs = 30000, kPatienceMs = 600000, kStepMs = 1000;
    enum class Phase : uint8_t { idle, now, waiting, after } phase{};
    uint64_t since{}, last{}, played{}, still{};
public:
    void start(uint64_t now) noexcept { phase = Phase::now; since = last = now; played = still = 0; }
    [[nodiscard]] bool busy() const noexcept { return phase != Phase::idle; }
    [[nodiscard]] bool resumed() const noexcept { return phase == Phase::after; }
    [[nodiscard]] int left() const noexcept { return int((kAfterMs - std::min(played, kAfterMs) + 999) / 1000); }
    // True while pictures are wanted. busy() turns false once, at the end.
    [[nodiscard]] bool step(uint64_t now, bool paused) noexcept {
        if (phase == Phase::idle) return false;
        const uint64_t gone = now > last ? now - last : 0;
        last = now;
        if (phase == Phase::now && now - since >= kNowMs) phase = Phase::waiting;
        if (phase != Phase::after && !paused) phase = Phase::after;
        else if (phase == Phase::after && !paused) played += std::min(gone, kStepMs);  // a loading that stands still is no play
        still = paused ? still + gone : 0;
        if (still >= kPatienceMs || played >= kAfterMs) phase = Phase::idle;
        return phase == Phase::now || (phase == Phase::after && !paused);
    }
};
}  // namespace ac6::report
