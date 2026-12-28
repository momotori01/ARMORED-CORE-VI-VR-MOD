#pragma once
// The lobby on a page of this MOD (docs/coop_first.md): at the title and in the pause menu of the first mission, where the garage's
// COOP list is not at hand. The same lobby, the same rows and the same words as there (coop_lobby_screen.hpp); only the two
// rows that open the garage's lists of missions are missing. How it is worked is the same as in VR MENU (pause_menu.hpp): up
// and down choose, left and right change a value, A presses, B goes back. pause_menu_layer.hpp draws it. Pure.
#include "coop_lobby_screen.hpp"
#include "menu_input.hpp"
#include <memory>

namespace ac6::cooppage {
using coopnative::Row;
using coopnative::View;

// Everything the picture depends on. `asks`: the question before LEAVE LOBBY stands instead of the rows (225), `yes`: on YES.
struct Face {
    View view;
    Row at{Row::First};
    bool japanese{};
    bool asks{}, yes{};
    bool operator==(const Face&) const = default;
};
// The rows of the page that stands, from above. A row that would only say that it is free is left out.
[[nodiscard]] inline std::vector<Row> rowsOf(const View& v) {
    using P = coopnative::Page;
    std::vector<Row> rows;
    if (v.page == P::Main) {
        rows = {Row::First, Row::Second};
        if (v.in()) rows.insert(rows.end(), {Row::Ready, Row::Scale});
        if (v.role != lobby::Role::None) rows.push_back(Row::Leave);
        return rows;
    }
    for (const auto r : coopnative::kRows)
        if (v.page == P::Voices ? coopnative::lineAt(r, v).has_value() : coopnative::choiceAt(r, v).has_value()) rows.push_back(r);
    if (rows.empty()) rows.push_back(Row::First);              // NO LOBBY, NO FRIENDS
    if (v.page == P::Voices) { if (v.hushed) rows.push_back(Row::Scale); }
    else if (coopnative::sheetsOf(v.choices.size()) > 1) rows.push_back(Row::Ready);
    rows.push_back(Row::Leave);
    return rows;
}

// The words of that question, as the garage has them (coop_squad_rows.hpp).
struct Question { std::wstring_view first, second, yes, no; };
[[nodiscard]] inline Question question(const View& v, bool ja) noexcept {
    const bool host = v.role == lobby::Role::Host;
    return ja ? Question{host ? L"ロビーを解散します" : L"ロビーから退出します", L"よろしいですか？", L"はい", L"いいえ"}
              : Question{host ? L"Disband the lobby?" : L"Leave the lobby?", {}, L"YES", L"NO"};
}

class Page {
public:
    struct In {
        uint64_t now{};
        bool stands{};                                         // what the page stands over is there: the title's list, the first page of the pause menu
        unsigned held{};                                       // menuinput::held()
        bool japanese{};
    };
    void open(const View& v) noexcept {
        up = true;
        asks = yes = false;
        stuck = ~0u;                                           // what is held since before means something else
        was = 0;
        last = 0;
        at = v.in() ? v.canReady || v.ready ? Row::Ready : Row::First : v.invitedBy.empty() ? Row::First : Row::Second;
        page = v.page;
    }
    [[nodiscard]] bool open() const noexcept { return up; }
    // Whether the game must get nothing: also until the key that closed the page is let go.
    [[nodiscard]] bool takes() const noexcept { return up || waiting; }
    // Once per frame. True: the player closed it.
    bool step(coopnative::Desk& desk, const In& in) {
        using namespace menuinput;
        if (waiting && (!in.held || !in.stands)) waiting = false;
        if (!up) return false;
        if (!in.stands) { shut(desk); return false; }
        if (!last || in.now < last || in.now - last > kGap) stuck |= in.held;   // the picture stood still for a while
        last = in.now;
        const auto key = fresh(in.held, in.now);
        turned(desk.view());
        asks &= mayAsk(desk.view());                           // the lobby is gone meanwhile
        if (asks) {                                            // begins on NO: LEAVE LOBBY may have been a slip
            if (key & (Up | Down | Left | Right)) yes = !yes;
            if (key & Back) asks = false;
            else if (key & Accept) { asks = false; if (yes) desk.press(Row::Leave); }
            draw(desk.view(), in.japanese);
            return false;
        }
        const auto rows = rowsOf(desk.view());
        const auto here = std::find(rows.begin(), rows.end(), at);
        size_t i = here == rows.end() ? 0 : size_t(here - rows.begin());
        if (key & (Up | Down)) i = (i + (key & Down ? 1 : rows.size() - 1)) % rows.size();
        at = rows[i];
        if (key & Back) {
            if (desk.view().page == coopnative::Page::Main) { shut(desk); waiting = in.held != 0; return true; }
            desk.press(Row::Leave);                            // BACK of that page
        }
        else if ((key & Accept) && at == Row::Leave && mayAsk(desk.view())) asks = true, yes = false;
        else if (key & Accept) desk.press(at);
        else if (key & (Left | Right)) desk.side(key & Right ? 1 : -1, at);
        draw(desk.view(), in.japanese);
        return false;
    }
    // Another one whenever anything in it has changed. Empty: closed.
    [[nodiscard]] const std::shared_ptr<const Face>& face() const noexcept { return shown; }
private:
    static constexpr uint64_t kFirst = 400, kNext = 120, kGap = 250;   // as in pause_menu.hpp
    bool up{}, waiting{};
    bool asks{}, yes{};
    Row at{Row::First};
    coopnative::Page page{};
    unsigned stuck{}, was{};
    uint64_t due{}, last{};
    Face now;
    std::shared_ptr<const Face> shown;

    // Not on the way into a lobby: that is given up without a question, as in the garage.
    [[nodiscard]] static bool mayAsk(const View& v) noexcept { return v.page == coopnative::Page::Main && v.in(); }
    void draw(const View& v, bool ja) {
        turned(v);
        asks &= mayAsk(v);
        now = {v, at, ja, asks, asks && yes};
        if (!shown || *shown != now) shown = std::make_shared<const Face>(now);
    }
    void shut(coopnative::Desk& desk) { up = asks = false; shown.reset(); desk.away(); }
    // Into a page: its first row. Back on the main one: the row it was opened with. The lobby turns pages by itself, too.
    void turned(const View& v) {
        using P = coopnative::Page;
        const auto rows = rowsOf(v);
        if (v.page != page) at = v.page == P::Main && page != P::Voices ? Row::Second : Row::First;
        page = v.page;
        if (std::find(rows.begin(), rows.end(), at) == rows.end()) at = rows.front();
    }
    // The keys that count now: new ones, and a held direction again and again.
    [[nodiscard]] unsigned fresh(unsigned held, uint64_t ms) noexcept {
        constexpr unsigned ways = menuinput::Up | menuinput::Down | menuinput::Left | menuinput::Right;
        stuck &= held;
        held &= ~stuck;
        unsigned out = held & ~was;
        if (out) due = ms + kFirst;
        else if ((held & ways) && ms >= due) out = held & ways, due = ms + kNext;
        was = held;
        return out;
    }
};
}  // namespace ac6::cooppage
