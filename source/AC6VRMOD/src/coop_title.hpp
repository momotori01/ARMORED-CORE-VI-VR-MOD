#pragma once
// The way into the lobby at the title (docs/coop_first.md): which windows of the game stand there, and the button that opens the
// lobby's page (coop_page.hpp) while the title's own list has the player, and nothing else does. Read only.
#include "coop_squad_rows.hpp"

namespace ac6::cooptitle {
// A menu window with one list of rows. The garage's are of a kind of their own; the title's is of the plain one that kind is made from,
// and both keep their rows at the same places (seen on 2026-12-27: 3905CF8 stood at the title).
inline constexpr uint32_t kPlainList = 0x3905CF8;
[[nodiscard]] constexpr bool list(uint32_t type) noexcept { return type == kPlainList || type == coopnative::rva::ListWindow; }
struct Window {
    uint32_t type{};                                           // of its vtable, from the start of the game's program
    int32_t rows{-1}, selected{-1};                            // of a list, else -1
    std::array<int32_t, 8> captions{};                         // the ids of its first rows
    bool operator==(const Window&) const = default;
};
// What the game has open, outermost first. At most eight.
[[nodiscard]] inline std::vector<Window> windows(const mem::Memory& m) {
    namespace off = coopnative::off;
    std::vector<Window> all;
    const auto menu = mem::ptr(m, m.base() + coopnative::rva::MenuMan);
    const auto begin = menu ? mem::ptr(m, menu + off::Menu_WindowsBegin) : 0, end = menu ? mem::ptr(m, menu + off::Menu_WindowsEnd) : 0;
    if (!begin || end < begin || end - begin > 16 * 8) return all;
    for (auto at = begin; at < end && all.size() < 8; at += 8) {
        Window w;
        const auto window = mem::ptr(m, at);
        uint64_t type{};
        if (!window || !mem::get(m, window, type)) continue;
        w.type = type > m.base() && type - m.base() < 0x10000000 ? uint32_t(type - m.base()) : 0;
        if (list(w.type)) {
            int32_t rows{}, selected{};
            const auto row = mem::ptr(m, window + off::Win_RowArray);
            if (mem::get(m, window + off::Win_Rows, rows) && mem::get(m, window + off::Win_Selected, selected) && rows >= 0 && rows <= 64) {
                w.rows = rows;
                w.selected = selected;
                for (int32_t i = 0; row && i < std::min(rows, 8); ++i) w.captions[size_t(i)] = mem::getOr(m, row + i * off::Row_Stride + off::Row_Caption, 0);
            }
        }
        all.push_back(w);
    }
    return all;
}
// The title's own list, whatever stands over it: nothing else has these captions (600010, 600012, 600013, 600014, 600020 on 2026-12-27; the
// first one is CONTINUE). It says that this is the title where the number of the mission does not: after the way back from the garage.
[[nodiscard]] inline bool titles(const std::vector<Window>& open) noexcept {
    if (open.empty() || open[0].type != kPlainList || open[0].rows < 2) return false;
    for (int i = 0; i < std::min<int>(open[0].rows, 8); ++i) if (open[0].captions[size_t(i)] < 600000 || open[0].captions[size_t(i)] >= 600100) return false;
    return true;
}
// The title's own list, and nothing over it: not a question, not the settings, not the list of the saves.
[[nodiscard]] inline bool own(const std::vector<Window>& open) noexcept {
    return open.size() == 1 && list(open[0].type) && open[0].rows >= 2 && open[0].selected >= 0;
}

// The button: Y of the pad, C of the keyboard. It counts when it goes down while the list has stood for a moment.
class Entry {
public:
    static constexpr uint64_t kSteady = 400;                   // ms
    // `list`: own(). `down`: the button. True once for each press that opens the page.
    bool step(bool list, bool down, uint64_t ms) noexcept {
        if (!list) since = 0; else if (!since) since = ms;
        const bool pressed = down && !was;
        was = down;
        return stands(ms) && pressed;
    }
    [[nodiscard]] bool stands(uint64_t ms) const noexcept { return since && ms - since >= kSteady; }
private:
    uint64_t since{};
    bool was{true};
};
}  // namespace ac6::cooptitle
