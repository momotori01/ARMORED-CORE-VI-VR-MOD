#pragma once
// The pages of this MOD over the pause menu (docs/pause_menu.md): VR MENU with the settings and the bug report, and the guide to the
// controls. How they are worked: up and down choose, left and right change a value or turn the page, A goes in, B goes back. The game
// gets none of it meanwhile (menu_input.hpp). No drawing here, no game memory.
#include "menu_input.hpp"
#include "garage_update.hpp"
#include "pause_guide.hpp"
#include "pause_settings.hpp"
#include "pad_names.hpp"
#include <memory>
#include <utility>

namespace ac6::cooppage { struct Face; }
namespace ac6::pausemenu {
enum class Screen : uint8_t { closed, menu, guide, coop };      // coop: the lobby, a page with rules of its own (coop_page.hpp)
enum Item : int { Report = options::Groups, Coop, Items }; // before them the groups of settings (options::Group)
[[nodiscard]] constexpr bool settings(int item) { return item < Report; }
// Only what can be set in this picture is in the list.
[[nodiscard]] constexpr bool listed(const options::Set& set, int item) {
    if (!settings(item)) return true;
    for (const auto row : options::kOrder) if (options::group(row) == item && set.there[size_t(row)]) return true;
    return false;
}
// What the player used last. The bottom line names its buttons.
enum class By : uint8_t { pad, wand, keys };
[[nodiscard]] constexpr By by(unsigned pad, unsigned keys, bool wand, By last) noexcept { return keys ? By::keys : pad ? wand ? By::wand : By::pad : last; }
struct Buttons { std::wstring_view accept, back; };
[[nodiscard]] constexpr Buttons buttons(By b, bool ja) noexcept {
    return b == By::keys ? Buttons{L"Enter", L"Esc"} : b == By::pad ? Buttons{L"A", L"B"} : ja ? Buttons{L"右の板の下", L"右の板の右"} : Buttons{L"Right pad down", L"Right pad right"};
}
struct Texts { std::wstring_view title; std::array<std::wstring_view, Items> item, help; std::wstring_view select, back, change, turn; };
[[nodiscard]] constexpr Texts texts(bool ja) {
    return ja ? Texts{L"VR MENU", {L"視点と操作", L"自機の表示", L"映像", L"通信", L"不具合を記録", L"COOP"},
                      {L"操縦席の揺れの扱いと、操縦の方法を変更する。次回の起動にも引き継ぐ。", L"コクピットから見える自分と自機を変更する。次回の起動にも引き継ぐ。",
                       L"画面の種類と、カットシーンや負荷の設定を変更する。次回の起動にも引き継ぐ。", L"味方との音声通話。次回の起動にも引き継ぐ。", L"再開した後の 30 秒間を記録する。外部へは送信しない。",
                       L"フレンドとロビーに集まり、このミッションを最初から一緒に始める。"}, L"決定", L"戻る", L"変更", L"ページ"}
              : Texts{L"VR MENU", {L"Motion and controls", L"Pilot and own AC", L"Picture", L"Voice chat", L"Record a problem", L"COOP"},
                      {L"How the seat moves, and how you steer. Kept for the next start.", L"What you see of yourself and of your own AC from the seat. Kept for the next start.",
                       L"The view, the cutscenes and the load. Kept for the next start.", L"Talk with your squad. Kept for the next start.", L"Records the 30 seconds after you return to the game. Nothing is sent.",
                       L"Meet friends in a lobby and begin this mission together, from its start."}, L"Confirm", L"Back", L"Change", L"Page"};
}

// Everything the picture depends on.
struct Face {
    Screen screen{};
    bool japanese{}, normal{};    // normal: the game's own view, without the cabin
    bool deep{};                  // inside of an item of the list on the left
    By by{};
    int item{}, row{};
    int page{}, pick{};           // of the guide
    bool kept{}, busy{};          // the report: pressed in this pause; the one before is not finished
    options::Set set;
    int name{-1};                 // the row of the open pause list that the Japanese name of the guide belongs over, -1 = none
    bool coop{};                  // the lobby is in the list
    std::shared_ptr<const cooppage::Face> lobby;   // with Screen::coop: another one whenever something in it has changed
    bool title{};                 // the title's list stands: a line says how the lobby is opened
    padnames::Opens opens{};      // and by what
    int list{};                   // rows of the game's own pause list that needs a ground under it (in the headset, from the seat), 0 = none
    bool soon{};                  // the pause menu stands: the texts of the pages are made now
    garageupdate::Notice update{};
    bool operator==(const Face&) const = default;
};
[[nodiscard]] inline bool listed(const Face& f, int item) { return item == Coop ? f.coop : listed(f.set, item); }

class Menu {
    static constexpr uint64_t kFirstMs = 400, kNextMs = 120, kGapMs = 250;
    Face face;
    unsigned stuck{}, was{};      // held since before the page came up: no use until let go
    uint64_t due{}, last{};
    bool fresher{};               // just opened
    bool waiting{};               // closed, but a key is still down that the game must not see
    // The keys that count now: new ones, and a held direction again and again.
    [[nodiscard]] unsigned fresh(unsigned held, uint64_t now) noexcept {
        constexpr unsigned ways = menuinput::Up | menuinput::Down | menuinput::Left | menuinput::Right;
        stuck &= held;
        held &= ~stuck;
        unsigned out = held & ~was;
        if (out) due = now + kFirstMs;
        else if ((held & ways) && now >= due) out = held & ways, due = now + kNextMs;
        was = held;
        return out;
    }
    // The next row of this group, or its first one.
    [[nodiscard]] int next(int from, int step) const noexcept {
        int at = step > 0 ? -1 : 0;
        for (int k = 0; k < options::Count; ++k) if (options::kOrder[size_t(k)] == from) at = k;
        for (int k = 1; k <= options::Count; ++k)
            if (const int r = options::kOrder[size_t(((at + k * step) % options::Count + options::Count) % options::Count)]; here(r)) return r;
        return from;
    }
    [[nodiscard]] bool here(int row) const noexcept { return row >= 0 && options::group(row) == face.item && face.set.there[size_t(row)]; }
    [[nodiscard]] int item(int from, int step) const noexcept {
        for (int k = 1; k <= Items; ++k) if (const int i = ((from + k * step) % Items + Items) % Items; listed(face, i)) return i;
        return from;
    }
public:
    struct In {
        uint64_t now{};
        bool pause{};             // the first page of the game's pause menu stands
        unsigned held{};          // menuinput::held()
        options::Set set;
        bool japanese{}, normal{}, busy{};
        By by{};
        bool hands{true};         // VR controllers have been seen: otherwise the guide begins with the gamepad
        bool coop{};              // there is a lobby to be opened from here
    };
    // A setting to turn, one step up or down; the report to start; the lobby was chosen, and this menu is closed.
    struct Out { int row{-1}; bool up{}; bool record{}; bool coop{}; };
    void open(Screen s, int item = 0) noexcept {
        const bool kept = face.kept;
        face = {};
        face.kept = kept;
        face.screen = s;
        face.item = item;
        fresher = true;
        stuck = ~0u;
        was = 0;
    }
    void resumed() noexcept { face.kept = false; }  // the game goes on: the next pause can record again
    [[nodiscard]] bool open() const noexcept { return face.screen != Screen::closed; }
    // Whether the game must get nothing.
    [[nodiscard]] bool takes() const noexcept { return open() || waiting; }
    [[nodiscard]] const Face& shown() const noexcept { return face; }
    [[nodiscard]] Out step(const In& in) noexcept {
        using namespace menuinput;
        Out out;
        if (waiting && (!in.held || !in.pause)) waiting = false;
        if (!open()) { last = in.now; return out; }
        if (!in.pause) { close(); waiting = false; return out; }
        // The picture stood still for a while: what is held was not meant for this page.
        if (in.now < last || in.now - last > kGapMs) stuck |= in.held;
        last = in.now;
        face.japanese = in.japanese;
        face.by = in.by;
        if (std::exchange(fresher, false) || face.normal != in.normal) face.page = guide::start(in.normal, in.hands), face.pick = 0;
        face.normal = in.normal;
        face.busy = in.busy;
        face.set = in.set;
        face.coop = in.coop;
        if (!listed(face, face.item)) face.item = item(face.item, 1), face.deep = false;
        if (settings(face.item) && !here(face.row)) face.row = next(-1, 1);
        const auto key = fresh(in.held, in.now);
        const int way = key & Down ? 1 : key & Up ? -1 : 0, side = key & Right ? 1 : key & Left ? -1 : 0;
        if (key & Back) {
            if (face.deep) face.deep = false;
            else { close(); waiting = in.held != 0; }
            return out;
        }
        if (face.screen == Screen::guide) {
            const int pages = guide::pages(face.normal);
            if (side) face.page = (face.page + side + pages) % pages, face.pick = 0;
            const int n = guide::entries(face.normal, face.page);
            if (way && n) face.pick = (face.pick + way + n) % n;
            return out;
        }
        if (!face.deep) {
            if (way) face.item = item(face.item, way);
            if (settings(face.item) && !here(face.row)) face.row = next(-1, 1);
            if (face.item == Coop) { if (key & Accept || side > 0) close(), out.coop = true; }
            else if (key & Accept || side > 0) face.deep = true, face.row = settings(face.item) ? next(-1, 1) : face.row;
            return out;
        }
        if (settings(face.item)) {
            if (way) face.row = next(face.row, way);
            if ((side || (key & Accept && face.row != options::Volume)) && !face.set.grey[size_t(face.row)] && face.set.there[size_t(face.row)]) out.row = face.row, out.up = side >= 0;
        } else if (key & Accept && !face.kept && !face.busy) out.record = face.kept = true;
        return out;
    }
private:
    void close() noexcept { const bool kept = face.kept; face = {}; face.kept = kept; }
};
}  // namespace ac6::pausemenu
