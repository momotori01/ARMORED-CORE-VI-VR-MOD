#pragma once
// Two rows of this MOD at the end of the game's own pause menus: VR MENU and the guide to the controls (docs/pause_menu.md).
//
// The pause menus are XML texts of the menu repository, as the garage's menu is (coop_squad_rows.hpp), and the game builds the list
// from them. Two <Cmd> without a url go behind the last row of the game, in exactly the same number of bytes: comments and
// indentation make the room, and where that is not enough the <?xml ...?> line goes too. Cursor, sound, scrolling and the help line
// stay the game's own.
//
//  - The rows of the game are never touched and never move: ours are the last ones. A text that is not one of the four of 1.09.0.0,
//    row for row, is left alone. An open list that stays another one than expected takes the rows away again for the rest of the session.
//  - The game does nothing for a row without a url. That it was pressed is counted in the row's own function object.
//  - Only heap data of the running game changes. restore() puts all of it back.
#include "coop_squad_rows.hpp"

namespace ac6::pauserows {
enum class Row : int32_t { Menu = 120008, Guide = 120009 };  // ids that are empty in the game's text tables, beside the pause menu's own
inline constexpr std::array<Row, 2> kRows{Row::Menu, Row::Guide};
inline constexpr std::string_view kXml = "<Cmd captionID=\"120008\" autoHide=\"false\"/><Cmd captionID=\"120009\" autoHide=\"false\"/>";
// The rows of the co-op in the garage write into the same tables.
static_assert(std::none_of(coopnative::kRows.begin(), coopnative::kRows.end(), [](auto r) {
    return std::any_of(kRows.begin(), kRows.end(), [r](Row own) { return uint32_t(own) == uint32_t(r); });
}));
struct Stock {
    std::wstring_view name;
    std::array<int32_t, 5> rows;  // captions from the top, 0 = no more
    int32_t hides{};              // the one row without autoHide="false": the list may be without it
    [[nodiscard]] constexpr int32_t count() const noexcept {
        int32_t n = 0;
        while (n < int32_t(rows.size()) && rows[size_t(n)]) ++n;
        return n;
    }
};
inline constexpr std::array<Stock, 4> kMenus{{{L"MainMenu", {120004, 120002, 120003, 120001}},
                                             {L"MainMenu_ForAcTest", {102001, 120010, 120011, 120001, 120050}, 120010},
                                             {L"MainMenu_ForNpcArena", {120020, 120001, 120021}},
                                             {L"MainMenu_ForTraining", {120030, 120001, 120031}}}};
struct Text { const wchar_t* name; const wchar_t* help; };
// The font of the rows has no Japanese letters. The Japanese name of the guide is drawn over its empty row (pause_menu_layer.hpp).
[[nodiscard]] constexpr Text text(Row r, bool ja) noexcept {
    if (r == Row::Menu) return {L"VR MENU", ja ? L"VR の設定と、不具合の記録を行います" : L"Change VR settings or record a problem"};
    return {ja ? L" " : L"VR CONTROLS", ja ? L"コクピットの各部の名前と働きを表示します" : L"View the parts of the cockpit and what they do"};
}

[[nodiscard]] inline bool hasRows(std::string_view xml) noexcept { return xml.find(kXml) != std::string_view::npos; }
// The stock text with the rows in it, in the same number of bytes. nullopt: not this menu of the stock game.
[[nodiscard]] inline std::optional<std::string> withRows(std::string_view xml, const Stock& stock) {
    constexpr auto npos = std::string_view::npos;
    constexpr std::string_view close = "</MenuLauncher>";
    const auto used = xml.find_last_not_of('\0');
    if (used == npos) return {};
    const auto body = xml.substr(0, used + 1);
    if (body.find('\0') != npos || !body.starts_with("<?xml") || hasRows(body)) return {};
    std::string all, head;
    for (size_t i = 0; i < body.size();) {
        if (body.substr(i).starts_with("<!--")) {
            const auto end = body.find("-->", i);
            if (end == npos) return {};
            i = end + 3;
        } else if (body[i] == '\r' || body[i] == '\n') {
            while (!all.empty() && (all.back() == ' ' || all.back() == '\t')) all.pop_back();
            i = std::min(body.find_first_not_of(" \t\r\n", i), body.size());
        } else all += body[i++];
    }
    const auto open = all.find("?>");
    if (open == npos) return {};
    head = all.substr(0, open + 2) + '\n';
    all.erase(0, open + 2);
    const auto end = all.find(close);
    if (!all.starts_with("<MenuLauncher ") || end == npos || end + close.size() != all.size()) return {};
    // Row for row the menu that is known. A row for the makers of the game (display="debugonly") has no caption number.
    int32_t n = 0;
    for (size_t at = all.find('>') + 1; at < end;) {
        const auto stop = all.find("/>", at);
        if (stop == npos || !std::string_view(all).substr(at).starts_with("<Cmd ")) return {};
        const auto row = std::string_view(all).substr(at, stop - at);
        at = stop + 2;
        if (row.find("display=\"debugonly\"") != npos) continue;
        if (n >= stock.count() || row.find("captionID=\"" + std::to_string(stock.rows[size_t(n)]) + '"') == npos) return {};
        ++n;
    }
    if (n != stock.count()) return {};
    all.insert(end, kXml);
    if (head.size() + all.size() <= body.size()) all.insert(0, head);
    if (all.size() > body.size()) return {};
    all.insert(all.size() - close.size(), body.size() - all.size(), ' ');
    all.resize(xml.size(), '\0');
    return all;
}

// SYSTEM, which the garage opens with a button of its own and a pause with its row SYSTEM (214): one row of ours, VR MENU, in the
// place the game leaves empty above "to the title". Its rows hide by themselves (a setting of the PC), so what is looked at is the order.
inline constexpr std::wstring_view kSystem = L"SystemMenu";
inline constexpr std::string_view kSystemXml = "<Cmd captionID=\"120008\" autoHide=\"false\"/>";
inline constexpr std::array<int32_t, 7> kSystemAbove{400001, 400002, 400021, 400006, 400010, 400004, 400020};
inline constexpr std::array<int32_t, 3> kSystemBelow{400080, 400080, 400090};
[[nodiscard]] inline std::optional<std::string> withSystem(std::string_view xml) {
    constexpr auto npos = std::string_view::npos;
    constexpr std::string_view close = "</MenuLauncher>", empty = "<NullCmd/>", mark = "\xEF\xBB\xBF";
    const auto used = xml.find_last_not_of('\0');
    if (used == npos) return {};
    auto body = xml.substr(0, used + 1);
    if (body.find('\0') != npos || body.find(kSystemXml) != npos) return {};
    std::string all;
    if (body.starts_with(mark)) all = mark, body.remove_prefix(mark.size());
    if (!body.starts_with("<?xml")) return {};
    for (size_t i = 0; i < body.size();) {
        if (body.substr(i).starts_with("<!--")) {
            const auto end = body.find("-->", i);
            if (end == npos) return {};
            i = end + 3;
        } else if (body[i] == '\r' || body[i] == '\n') {
            while (!all.empty() && (all.back() == ' ' || all.back() == '\t')) all.pop_back();
            i = std::min(body.find_first_not_of(" \t\r\n", i), body.size());
            all += '\n';
        } else all += body[i++];
    }
    while (!all.empty() && all.back() == '\n') all.pop_back();
    const auto root = all.find("<MenuLauncher "), end = all.rfind(close);
    if (root == npos || end == npos || end + close.size() != all.size() || all.substr(root, all.find('>', root) - root).find("titleID=\"120001\"") == npos) return {};
    // Row for row the text that is known, and the one empty row between the two parts.
    size_t n = 0, place = npos;
    for (size_t at = all.find('>', root) + 1; at < end;) {
        const auto from = all.find('<', at), stop = all.find("/>", at);
        if (from == end) break;
        if (from == npos || stop == npos || stop > end) return {};
        const auto row = std::string_view(all).substr(from, stop + 2 - from);
        at = stop + 2;
        if (row == empty) {
            if (place != npos || n != kSystemAbove.size()) return {};
            place = from;
        }
        if (row.starts_with("<NullCmd") || row.find("display=\"debugonly\"") != npos) continue;
        const int32_t want = n < kSystemAbove.size() ? kSystemAbove[n] : n < kSystemAbove.size() + kSystemBelow.size() ? kSystemBelow[n - kSystemAbove.size()] : 0;
        if (!want || !row.starts_with("<Cmd ") || row.find("captionID=\"" + std::to_string(want) + '"') == npos) return {};
        ++n;
    }
    if (place == npos || n != kSystemAbove.size() + kSystemBelow.size()) return {};
    all.replace(place, empty.size(), kSystemXml);
    if (all.size() > body.size() + (xml.starts_with(mark) ? mark.size() : 0)) return {};
    all.insert(all.size() - close.size(), used + 1 - all.size(), ' ');
    all.resize(xml.size(), '\0');
    return all;
}
// The innermost window of the game while it is SYSTEM, of whatever class it is: told by its rows alone.
struct System {
    coopnative::List list;
    int32_t row{-1};     // ours, from 0
    bool right{};        // ours stands once, behind the settings and above "to the title"
    uint64_t type{}, decide{};  // for the log: the window's table and that of our row's function
};
[[nodiscard]] inline std::optional<System> system(const mem::Memory& m) {
    const auto menu = mem::ptr(m, m.base() + coopnative::rva::MenuMan);
    const auto begin = menu ? mem::ptr(m, menu + coopnative::off::Menu_WindowsBegin) : 0, end = menu ? mem::ptr(m, menu + coopnative::off::Menu_WindowsEnd) : 0;
    if (!begin || end <= begin || end - begin > 16 * 8) return {};
    System s;
    auto& l = s.list;
    l.window = mem::ptr(m, end - 8);
    if (!l.window || !mem::get(m, l.window, s.type) || !mem::get(m, l.window + coopnative::off::Win_Rows, l.rows) || l.rows < 2 || l.rows > 16 ||
        !mem::get(m, l.window + coopnative::off::Win_Selected, l.selected)) return {};
    const auto rows = mem::ptr(m, l.window + coopnative::off::Win_RowArray);
    if (!rows) return {};
    const auto in = [](const auto& all, int32_t c) { return std::find(all.begin(), all.end(), c) != all.end(); };
    bool order = true, below = false;
    int own = 0;
    for (int32_t i = 0; i < l.rows; ++i) {
        int32_t c{};
        if (!mem::get(m, rows + i * coopnative::off::Row_Stride + coopnative::off::Row_Caption, c)) return {};
        if (!i && c != kSystemAbove[0]) return {};
        if (c == int32_t(Row::Menu)) ++own, s.row = i, order &= !below;
        else if (in(kSystemBelow, c)) below = true;
        else if (c > 0) order &= !own && in(kSystemAbove, c);
    }
    s.right = own == 1 && below && order;
    if (s.row >= 0) if (const auto d = coopnative::decide(m, l, s.row)) s.decide = d->type;
    return s;
}

// The open pause list: which menu it is and whether it stands as it must.
struct Seen {
    bool pause{};          // a pause menu of the game, with or without our rows
    bool ours{}, right{};  // our rows are in it; and they are the two behind all rows of the game, which stand in their order
    int32_t selected{-1}, rows{};
    bool operator==(const Seen&) const = default;
};
[[nodiscard]] inline Seen look(const mem::Memory& m, const coopnative::List& l) {
    Seen s{false, false, false, l.selected, l.rows};
    std::array<int32_t, 8> caption{};
    const auto at = l.rows > 0 && l.rows <= int32_t(caption.size()) ? mem::ptr(m, l.window + coopnative::off::Win_RowArray) : 0;
    if (!at) return s;
    for (int32_t i = 0; i < l.rows; ++i)
        if (!mem::get(m, at + i * coopnative::off::Row_Stride + coopnative::off::Row_Caption, caption[size_t(i)])) return s;
    for (const auto c : caption) s.ours |= c == int32_t(Row::Menu) || c == int32_t(Row::Guide);
    for (const auto& menu : kMenus) {
        int32_t n = 0;  // rows of the game that stand
        bool all = true;
        for (int32_t i = 0; i < menu.count(); ++i) {
            if (n < l.rows && caption[size_t(n)] == menu.rows[size_t(i)]) ++n;
            else all &= menu.rows[size_t(i)] == menu.hides;
        }
        if (!all) continue;
        s.pause = l.rows == n || s.ours;
        s.right = l.rows == n + 2 && caption[size_t(n)] == int32_t(Row::Menu) && caption[size_t(n) + 1] == int32_t(Row::Guide);
        break;
    }
    return s;
}

// The presses of the two rows, as of the COOP rows (coopnative::press): the function object of a row is copied and called by the
// game; a table of our own counts the call and then lets the game do its nothing. In-process only.
namespace press {
using Slots = coopnative::press::Slots;
inline std::array<std::atomic<uint32_t>, kRows.size()> count{};
inline std::array<Slots, kRows.size()> table{};
inline Slots stock{};
template <size_t N, size_t Slot> void* clone(void* self, void* where) {
    void* made = reinterpret_cast<coopnative::press::Clone>(stock[Slot])(self, where);
    if (made) *static_cast<void**>(made) = table[N].data();
    return made;
}
template <size_t N> void* call(void* self, void* a, void* b, void* c) {
    count[N].fetch_add(1, std::memory_order_release);
    uintptr_t plain[2]{reinterpret_cast<uintptr_t>(table[N].data()), static_cast<uintptr_t*>(self)[1]};
    return reinterpret_cast<coopnative::press::Call>(stock[2])(plain, a, b, c);
}
template <size_t N> void build() {
    table[N] = stock;
    table[N][0] = reinterpret_cast<void*>(&clone<N, 0>);
    table[N][1] = reinterpret_cast<void*>(&clone<N, 1>);
    table[N][2] = reinterpret_cast<void*>(&call<N>);
}
}  // namespace press

class Rows {
public:
    enum class State : uint8_t { waiting, placed, refused };
    struct Status {
        State state{};
        int menus{}, texts{};  // of 4 menus; of 4 texts
        bool system{};         // the row stands in the text of SYSTEM. Without it the four pause menus are as they were
        bool operator==(const Status&) const = default;
    };
    // Present thread. `still`: no pause menu stands, so the game is not reading one of the texts now.
    Status tick(const mem::Memory& m, uint64_t now, bool ja, bool still) {
        if (now < next || status.state == State::refused) return status;
        if (!mem::supported(m)) { next = now + 1000; return status; }
        if (still) xml(m), systemXml(m);
        status.system = own.has_value();
        if (!refused && int(changed.size()) == int(kMenus.size())) status.state = State::placed;
        if (known.empty() || std::any_of(known.begin(), known.end(), [&](const Place& p) { return mem::ptr(m, p.home) != p.fmg; })) find(m);
        status.menus = int(changed.size());
        status.texts = 0;
        for (const auto& p : known)
            for (size_t i = 0; i < kRows.size(); ++i) status.texts += put(m, p, i, ja);
        if (refused) restore(m), status = {State::refused, 0, 0};
        next = now + (status.state == State::placed && status.texts == 2 * int(kRows.size()) ? 1000 : 250);
        return status;
    }
    // While a pause menu stands, once per Present. True: the rows are there as they must be, and a press of them is counted.
    // The list is read while the game may still be building it: only what stays wrong counts.
    static constexpr uint64_t kWrongMs = 250;
    bool watch(const mem::Memory& m, const coopnative::List& list, const Seen& seen, uint64_t now) {
        if (!seen.ours || seen.right) wrongAt = 0;
        if (!seen.ours) return false;
        if (!seen.right) {
            if (!wrongAt) wrongAt = std::max<uint64_t>(now, 1);
            if (now - wrongAt < kWrongMs) return false;
            restore(m);
            refused = true;
            status = {State::refused, 0, 0};
            return false;
        }
        if (!tables(m)) return false;
        bool all = true;
        for (size_t i = 0; i < kRows.size(); ++i) {
            const auto d = coopnative::decide(m, list, seen.rows - int32_t(kRows.size()) + int32_t(i));
            const auto ours = reinterpret_cast<uint64_t>(press::table[i].data());
            all &= d && d->caption == int32_t(kRows[i]) &&
                   (d->type == ours || (d->type == m.base() + coopnative::rva::RowDecide && coopnative::press::exchange(d->object, d->type, ours)));
        }
        return all;
    }
    // The same for SYSTEM. A window that stays wrong costs its own row only.
    bool watch(const mem::Memory& m, const std::optional<System>& s, uint64_t now) {
        if (!s || s->row < 0 || s->right) systemWrongAt = 0;
        if (!s || s->row < 0) return false;
        if (!s->right) {
            if (!systemWrongAt) systemWrongAt = std::max<uint64_t>(now, 1);
            if (now - systemWrongAt >= kWrongMs) systemBack(m), systemRefused = true, status.system = false;
            return false;
        }
        if (!tables(m)) return false;
        const auto d = coopnative::decide(m, s->list, s->row);
        const auto ours = reinterpret_cast<uint64_t>(press::table[0].data());
        return d && d->caption == int32_t(Row::Menu) &&
               (d->type == ours || (d->type == m.base() + coopnative::rva::RowDecide && coopnative::press::exchange(d->object, d->type, ours)));
    }
    [[nodiscard]] std::optional<Row> take() noexcept {
        std::optional<Row> pressed;
        for (size_t i = 0; i < kRows.size(); ++i)
            if (const auto n = press::count[i].load(std::memory_order_acquire); n != seen[i]) seen[i] = n, pressed = kRows[i];
        return pressed;
    }
    // Every value that is still ours goes back. An open list keeps its rows until it is closed.
    void restore(const mem::Memory& m) {
        systemBack(m);
        for (const auto& w : written) {
            uint64_t now{};
            if (mem::get(m, w.first, now) && now == w.second) (void)mem::put(m, w.first, uint64_t{0});
        }
        for (const auto& c : changed) {
            std::string now(c.stock.size(), '\0');
            if (m.read(c.data, now.data(), now.size()) && now == c.placed) (void)m.write(c.data, c.stock.data(), c.stock.size());
        }
        written.clear();
        changed.clear();
        known.clear();
    }
private:
    struct Place { uintptr_t fmg{}, home{}; bool names{}; std::array<uintptr_t, kRows.size()> slot{}; };
    struct Changed { size_t menu{}; uintptr_t data{}; std::string stock, placed; };
    std::vector<Place> known;
    std::vector<std::pair<uintptr_t, uint64_t>> written;
    std::vector<Changed> changed;
    std::array<uint32_t, kRows.size()> seen{};
    Status status{};
    uint64_t next{}, wrongAt{};
    bool refused{};
    std::optional<Changed> own;   // SYSTEM
    bool systemRefused{};
    uint64_t systemWrongAt{};

    static bool tables(const mem::Memory& m) {
        if (press::stock[0]) return true;
        if (!m.read(m.base() + coopnative::rva::RowDecide, press::stock.data(), sizeof(press::stock)) || !press::stock[0] || !press::stock[2]) {
            press::stock = {};
            return false;
        }
        press::build<0>();
        press::build<1>();
        return true;
    }
    void systemXml(const mem::Memory& m) {
        const auto r = systemRefused || refused ? std::nullopt : coopnative::resource(m, kSystem);
        if (!r) return;
        std::string now(size_t(r->size), '\0');
        if (!m.read(r->data, now.data(), now.size()) || (own && own->data == r->data && now == own->placed)) return;
        own.reset();  // loaded again by the game
        const auto wanted = withSystem(now);
        std::string back(now.size(), '\0');
        if (!wanted || !m.write(r->data, wanted->data(), wanted->size())) { systemRefused = true; return; }
        own = Changed{kMenus.size(), r->data, std::move(now), *wanted};
        if (!m.read(r->data, back.data(), back.size()) || back != *wanted) systemBack(m), systemRefused = true;
    }
    void systemBack(const mem::Memory& m) {
        if (!own) return;
        std::string now(own->stock.size(), '\0');
        if (m.read(own->data, now.data(), now.size()) && now == own->placed) (void)m.write(own->data, own->stock.data(), own->stock.size());
        own.reset();
    }
    void xml(const mem::Memory& m) {
        for (size_t k = 0; k < kMenus.size() && !refused; ++k) {
            const auto r = coopnative::resource(m, kMenus[k].name);
            if (!r) continue;
            std::string now(size_t(r->size), '\0');
            if (!m.read(r->data, now.data(), now.size())) continue;
            const auto had = std::find_if(changed.begin(), changed.end(), [&](const Changed& c) { return c.menu == k; });
            if (hasRows(now) && had != changed.end() && had->data == r->data) continue;
            if (had != changed.end()) changed.erase(had);  // loaded again by the game
            auto wanted = withRows(now, kMenus[k]);
            std::string back(now.size(), '\0');
            if (!wanted || !m.write(r->data, wanted->data(), wanted->size())) { refused = true; return; }
            changed.push_back({k, r->data, std::move(now), *wanted});
            refused = !m.read(r->data, back.data(), back.size()) || back != *wanted;
        }
    }
    void find(const mem::Memory& m) {
        known.clear();
        for (const auto& t : coopnative::tables(m)) {
            uint32_t count{};
            Place p{t.fmg, t.home, t.captions, {}};
            const auto offsets = mem::ptr(m, t.fmg + coopnative::off::Fmg_Offsets);
            if (!offsets || !mem::get(m, t.fmg + coopnative::off::Fmg_Groups, count) || !count || count > 4096) continue;
            std::vector<std::array<uint32_t, 4>> groups(count);
            if (!m.read(t.fmg + coopnative::off::Fmg_Group, groups.data(), count * sizeof(groups[0]))) continue;
            bool all = true;
            for (size_t i = 0; i < kRows.size(); ++i) all &= (p.slot[i] = coopnative::slotOf(groups, offsets, uint32_t(kRows[i]))) != 0;
            if (all) known.push_back(p);
        }
    }
    // 1 when the text is there. A text of the game itself is never replaced.
    int put(const mem::Memory& m, const Place& p, size_t i, bool ja) {
        const auto t = text(kRows[i], ja);
        const uint64_t want = reinterpret_cast<uintptr_t>(p.names ? t.name : t.help) - p.fmg;
        uint64_t now{};
        if (!mem::get(m, p.slot[i], now)) return 0;
        if (now == want) return 1;
        const auto had = std::find(written.begin(), written.end(), std::pair{p.slot[i], now});
        if ((now && had == written.end()) || !mem::put(m, p.slot[i], want)) return 0;
        if (had != written.end()) written.erase(had);
        written.emplace_back(p.slot[i], want);
        return 1;
    }
};
}  // namespace ac6::pauserows
