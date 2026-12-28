#pragma once
// The COOP entry of the garage as a row of the game's own menu.
//
// The garage menu is built from an XML text ("TopMenu") that the game keeps in
// its menu repository and parses every time the garage opens. The stock text
// has one empty row (<NullCmd/>) between NEST and OPERATION. Before the garage
// is parsed that row is exchanged for a COOP group, and the captions go into
// ids that are empty in the game's own text tables. The game then draws, sounds
// and moves the cursor itself, on the monitor and in VR.
//
//    COOP > HOST LOBBY   or  MEMBERS n/4
//           JOIN LOBBY       INVITE FRIEND
//           MISSION, READY, DIFFICULTY SCALING, LEAVE LOBBY
//
// The texts come from coop_lobby_screen.hpp and change while the list is open; a
// row that does nothing right now is grey. MISSION opens the game's own mission
// list; what is pressed there is reported and not started. While this pilot is in
// a lobby the game's own sorties (OPERATION without AC TEST, ARENA, NEST) do nothing.
//
//  - Only heap data of the running game changes: no file, no code, no save.
//    restore() puts the menu text and the captions back. Without the MOD
//    nothing is different.
//  - Anything that does not look exactly like the stock 1.09.0.0 data is left
//    alone (State::Refused).
//  - Addresses and evidence: docs/coop_game_link.md, chapter 2.
#include "ac6_mem.hpp"
#include "coop_ask.hpp"
#include "coop_lobby_screen.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ac6::coopnative {
namespace rva {
    constexpr uint32_t MenuRepository = 0x4E24B30;  // MenuRepositoryImp*: named menu texts
    constexpr uint32_t MsgRepository  = 0x4E256D8;  // MsgRepositoryImp*: text tables by category
    constexpr uint32_t MenuMan        = 0x4E15530;  // CSMenuMan*
    constexpr uint32_t ListWindow     = 0x39206A8;  // vtable: a menu window with one list of rows
    constexpr uint32_t RowDecide      = 0x3920C78;  // vtable of the std::function a row runs when it is pressed
    constexpr uint32_t GreyRowDecide  = 0x3920C48;  // the same for a row with a grayout condition: {vtable, node, message}, asks the condition again
    constexpr uint32_t FlagCondition  = 0x39209D8;  // vtable of a row's grayout condition: {vtable, int32 event flag, bool wanted}
    constexpr uint32_t MissionWindow  = 0x39C4D08;  // vtable: the mission list, the same base layout
    constexpr uint32_t MissionDecide  = 0x39C4EE0;  // vtable of the function of its rows: {vtable, int32 mission, ...}
    constexpr uint32_t Language       = 0x4E2E478;  // uint32, text language: index into 14 codes at 0x144CBE280, 0 = ja-JP
}
namespace off {
    // MenuRepositoryImp: hash table of resources
    constexpr uint32_t Repo_Buckets = 0x78 + 0x1C;  // uint32
    constexpr uint32_t Repo_Table   = 0x78 + 0x20;  // entry*[]
    constexpr uint32_t Res_Name     = 0x18;         // wide string: inline when capacity < 8
    constexpr uint32_t Res_NameSize = 0x28;
    constexpr uint32_t Res_NameCap  = 0x30;
    constexpr uint32_t Res_Next     = 0x50;
    constexpr uint32_t Res_Data     = 0x78;
    constexpr uint32_t Res_Size     = 0x80;
    // CSMenuMan: the open list windows, outermost first
    constexpr uint32_t Menu_WindowsBegin = 0x510;   // window**
    constexpr uint32_t Menu_WindowsEnd   = 0x518;
    constexpr uint32_t Win_Rows          = 0x5C0;   // int32
    constexpr uint32_t Win_Selected      = 0x5C4;   // int32, from 0
    constexpr uint32_t Win_Name          = 0xCE0;   // const wchar_t*, the layout's name
    constexpr uint32_t Win_RowArray      = 0xD98;   // row[], 0x308 bytes each
    constexpr uint32_t Row_Stride        = 0x308;
    constexpr uint32_t Row_Caption       = 0x10;    // int32, captionID
    constexpr uint32_t Row_Decide        = 0x130;   // function object*: {vtable, menu node}
    constexpr uint32_t Row_Grey          = 0x2F8;   // condition object*, looked at in every frame for the colour
    constexpr uint32_t Cond_Flag         = 0x08;    // int32
    constexpr uint32_t Cond_Wanted       = 0x0C;    // bool: grey while the flag has this value
    constexpr uint32_t Row_End           = 0x2B8;   // int32: above 1 the list closes when the row has run
    // menu tree node, and its attributes: {name, value} pairs of wide strings
    constexpr uint32_t Node_Next      = 0x08;
    constexpr uint32_t Node_Child     = 0x10;
    constexpr uint32_t Node_Attrs     = 0x88;       // begin, end
    constexpr uint32_t Attr_Stride    = 0x60;
    constexpr uint32_t Attr_Value     = 0x30;
    constexpr uint32_t Str_Text       = 0x08;       // inline when the capacity is below 8
    constexpr uint32_t Str_Size       = 0x18;
    constexpr uint32_t Str_Cap        = 0x20;
    // MsgRepositoryImp
    constexpr uint32_t Msg_Groups     = 0x08;       // table**: [0] is the array by category
    constexpr uint32_t Msg_Categories = 0x14;       // uint32
    // text table (FMG): groups of consecutive ids, then 64-bit offsets from the table
    constexpr uint32_t Fmg_One     = 0x08;          // uint32, 1
    constexpr uint32_t Fmg_Groups  = 0x0C;          // uint32
    constexpr uint32_t Fmg_Offsets = 0x18;          // uint64*
    constexpr uint32_t Fmg_Group   = 0x28;          // {uint32 index, first id, last id, 0}[]
}

inline constexpr uint32_t kNest = 100005, kDesign = 102002, kMissionNames = 60;  // category of the mission names, by mission

// ------------------------------------------------------------------- the XML
// Same camera events as the stock OPERATION group, so no other event flag is
// ever written. One list beside the rail, and MISSION in it, as in OPERATION: the
// lists come back as they were from its screen (a list inside the list did not).
// Rows without a url: the game does nothing with them. `grayout` is the game's own
// condition for a grey row: flag 9999, which nobody sets, compared with 0 (grey) or
// 1 (not). show() exchanges that character in the parsed tree. LEAVE LOBBY has the game's question behind it, and is
// never run without its YES being ours (coop_ask.hpp).
inline constexpr std::wstring_view kGrey = L"eventFlag/9999?value=";
inline constexpr int32_t kGreyFlag = 9999;
inline constexpr std::string_view kRowXml =
    "<Group captionID=\"100003\" onclick=\"changeCamera/eventFlag=5001,camIdx=3\""
    " onfocus=\"changeCamera/eventFlag=5011,camIdx=0\" onreturn=\"changeCamera/eventFlag=5011,camIdx=0\""
    " resource=\"01_GarageSubMenu\" autoHide=\"false\" expandable=\"true\">"
    "<Cmd captionID=\"104005\" grayout=\"eventFlag/9999?value=0\" autoHide=\"false\"/>"
    "<Cmd captionID=\"104006\" grayout=\"eventFlag/9999?value=0\" autoHide=\"false\"/>"
    "<Cmd captionID=\"104007\" url=\"menu/storyMission\" grayout=\"eventFlag/9999?value=0\""
    " onreturn=\"changeCamera/camIdx=3\" autoHide=\"false\"/>"
    "<Cmd captionID=\"104009\" url=\"menu/freeMission\" grayout=\"eventFlag/9999?value=0\""
    " onreturn=\"changeCamera/camIdx=3\" autoHide=\"false\"/>"
    "<Cmd captionID=\"104004\" grayout=\"eventFlag/9999?value=0\" autoHide=\"false\"/>"
    "<Cmd captionID=\"104008\" grayout=\"eventFlag/9999?value=0\" autoHide=\"false\"/>"
    "<Cmd captionID=\"104002\" url=\"util/returnToGarage?msgID=120015\" grayout=\"eventFlag/9999?value=0\" autoHide=\"false\"/></Group>";

[[nodiscard]] inline bool hasRow(std::string_view xml) noexcept { return xml.find(kRowXml) != std::string_view::npos; }

// The stock text with the empty row exchanged, in exactly the same number of
// bytes. Comments and indentation make the room. nullopt = not the stock menu.
// 103002 is vacant in both the garage caption and help tables in 1.09.
// No game command or event flag is bound to it. The add-on handles Confirm.
inline constexpr int32_t kUpdateId=103002;
inline constexpr std::string_view kUpdateXml="<Cmd captionID=\"103002\" autoHide=\"false\"/>";
[[nodiscard]] inline std::optional<std::string> withRow(std::string_view xml, bool update=false) {
    constexpr auto npos = std::string_view::npos;
    constexpr std::string_view empty = "<NullCmd/>";
    if (xml.size() < 64 || !xml.starts_with("<?xml") || hasRow(xml) || xml.find('\0') != npos) return {};
    const auto root = xml.find("<MenuLauncher ");
    if (root == npos || xml.substr(root, xml.find('>', root) - root).find("titleID=\"100000\"") == npos) return {};
    const auto at = xml.find(empty);
    if (at == npos || xml.find("<NullCmd", at + 1) != npos) return {};
    // The next element has to be the OPERATION group.
    auto next = at + empty.size();
    for (;;) {
        next = xml.find_first_not_of(" \t\r\n", next);
        if (next == npos) return {};
        if (!xml.substr(next).starts_with("<!--")) break;
        const auto end = xml.find("-->", next);
        if (end == npos) return {};
        next = end + 3;
    }
    const auto close = xml.find('>', next);
    if (close == npos || !xml.substr(next).starts_with("<Group") ||
        xml.substr(next, close - next).find("captionID=\"100004\"") == npos) return {};

    std::string out;
    out.reserve(xml.size() + kRowXml.size());
    for (size_t i = 0; i < xml.size();) {
        if (i == at) { out += kRowXml; i += empty.size(); continue; }
        if (xml.substr(i).starts_with("<!--")) {
            const auto end = xml.find("-->", i);
            if (end == npos) return {};
            i = end + 3;
            continue;
        }
        if (xml[i] == '\r' || xml[i] == '\n') {
            i = std::min(xml.find_first_not_of(" \t\r\n", i), xml.size());
            out += '\n';
            continue;
        }
        out += xml[i++];
    }
    if(update) {
        const auto end=out.rfind("</MenuLauncher>");
        if(end==npos || out.rfind("</Group>",end)==npos) return {};
        out.insert(end,kUpdateXml);
        if(out.size()>xml.size()) std::erase(out,'\n');
    }
    if (out.size() > xml.size()) return {};
    const auto tail = out.rfind('<');
    if (tail == std::string::npos) return {};
    out.insert(tail, xml.size() - out.size(), ' ');
    return out;
}

// --------------------------------------------------------------- game memory
struct Resource { uintptr_t entry{}, data{}; uint64_t size{}; };
// The named text of the menu repository, or nullopt while it is not loaded.
[[nodiscard]] inline std::optional<Resource> resource(const mem::Memory& m, std::wstring_view name) {
    const auto repo = mem::ptr(m, m.base() + rva::MenuRepository);
    uint32_t buckets{};
    if (!repo || name.empty() || name.size() > 64 || !mem::get(m, repo + off::Repo_Buckets, buckets) ||
        !buckets || buckets > 4096) return {};
    const auto table = mem::ptr(m, repo + off::Repo_Table);
    if (!table) return {};
    for (uint32_t b = 0; b < buckets; ++b) {
        auto e = mem::ptr(m, table + b * 8ull);
        for (unsigned guard = 0; e && guard < 256; ++guard, e = mem::ptr(m, e + off::Res_Next)) {
            uint64_t size{}, cap{};
            if (!mem::get(m, e + off::Res_NameSize, size) || !mem::get(m, e + off::Res_NameCap, cap)) break;
            if (size != name.size()) continue;
            wchar_t text[65]{};
            const auto from = cap < 8 ? e + off::Res_Name : mem::ptr(m, e + off::Res_Name);
            if (!from || !m.read(from, text, size * sizeof(wchar_t)) || std::wstring_view(text, size) != name) continue;
            Resource r{e, mem::ptr(m, e + off::Res_Data), 0};
            if (!r.data || !mem::get(m, e + off::Res_Size, r.size) || r.size < 64 || r.size > 0x10000) return {};
            return r;
        }
    }
    return {};
}

struct Table {
    uintptr_t fmg{}, home{};                // home: where the game keeps the pointer to it
    uintptr_t update{};
    bool captions{};                        // else the help lines
    std::array<uintptr_t, kRows.size()> slot{};  // address of the 64-bit offset of each row's text
};
// Address of the offset of `id`, 0 when the table has no such id.
[[nodiscard]] inline uintptr_t slotOf(const std::vector<std::array<uint32_t, 4>>& groups, uintptr_t offsets, uint32_t id) noexcept {
    for (const auto& g : groups)
        if (id >= g[1] && id <= g[2]) return offsets + (uint64_t(g[0]) + id - g[1]) * 8;
    return 0;
}
// The caption table (100005 is "NEST") and the help-line table of the garage.
[[nodiscard]] inline std::vector<Table> tables(const mem::Memory& m) {
    std::vector<Table> found;
    const auto repo = mem::ptr(m, m.base() + rva::MsgRepository);
    uint32_t categories{};
    if (!repo || !mem::get(m, repo + off::Msg_Categories, categories) || !categories || categories > 4096) return found;
    const auto groupsArray = mem::ptr(m, repo + off::Msg_Groups);
    const auto array = groupsArray ? mem::ptr(m, groupsArray) : 0;
    if (!array) return found;
    std::vector<std::array<uint32_t, 4>> groups;
    for (uint32_t c = 0; c < categories; ++c) {
        const auto fmg = mem::ptr(m, array + c * 8ull);
        uint32_t one{}, count{};
        if (!fmg || !mem::get(m, fmg + off::Fmg_One, one) || one != 1 || !mem::get(m, fmg + off::Fmg_Groups, count) ||
            !count || count > 4096) continue;
        const auto offsets = mem::ptr(m, fmg + off::Fmg_Offsets);
        groups.resize(count);
        if (!offsets || !m.read(fmg + off::Fmg_Group, groups.data(), count * sizeof(groups[0]))) continue;
        const auto nest = slotOf(groups, offsets, kNest), design = slotOf(groups, offsets, kDesign);
        Table t{fmg, array + c * 8ull};
        t.update=slotOf(groups,offsets,kUpdateId);
        bool all = nest && design;
        for (size_t i = 0; i < kRows.size(); ++i) all &= (t.slot[i] = slotOf(groups, offsets, uint32_t(kRows[i]))) != 0;
        uint64_t text{};
        wchar_t word[5]{};
        if (!all || !mem::get(m, nest, text) || !text || !m.read(fmg + text, word, sizeof(word))) continue;
        t.captions = std::wstring_view(word, 5) == std::wstring_view(L"NEST\0", 5);
        found.push_back(t);
    }
    return found;
}
// The place of the text of our question, in the table of the game's own ones.
struct Question { uintptr_t fmg{}, home{}, slot{}; };
[[nodiscard]] inline Question question(const mem::Memory& m) {
    const auto repo = mem::ptr(m, m.base() + rva::MsgRepository);
    uint32_t categories{}, count{};
    const auto lists = repo && mem::get(m, repo + off::Msg_Categories, categories) && categories > coopask::kTexts && categories <= 4096 ? mem::ptr(m, repo + off::Msg_Groups) : 0;
    const auto array = lists ? mem::ptr(m, lists) : 0;
    const auto fmg = array ? mem::ptr(m, array + coopask::kTexts * 8ull) : 0;
    if (!fmg || !mem::get(m, fmg + off::Fmg_Groups, count) || !count || count > 4096) return {};
    const auto offsets = mem::ptr(m, fmg + off::Fmg_Offsets);
    std::vector<std::array<uint32_t, 4>> groups(count);
    if (!offsets || !m.read(fmg + off::Fmg_Group, groups.data(), count * sizeof(groups[0]))) return {};
    const auto stock = slotOf(groups, offsets, coopask::kStockText), slot = slotOf(groups, offsets, coopask::kText);
    uint64_t text{};
    if (!stock || !slot || !mem::get(m, stock, text) || !text) return {};
    return {fmg, array + coopask::kTexts * 8ull, slot};
}
// The game's own name of a mission in the text language, empty = no such mission.
[[nodiscard]] inline std::wstring missionName(const mem::Memory& m, int32_t mission) {
    const auto repo = mem::ptr(m, m.base() + rva::MsgRepository);
    uint32_t categories{}, count{};
    const auto lists = repo && mission > 0 && mem::get(m, repo + off::Msg_Categories, categories) &&
                       categories > kMissionNames && categories <= 4096 ? mem::ptr(m, repo + off::Msg_Groups) : 0;
    const auto array = lists ? mem::ptr(m, lists) : 0;
    const auto fmg = array ? mem::ptr(m, array + kMissionNames * 8ull) : 0;
    if (!fmg || !mem::get(m, fmg + off::Fmg_Groups, count) || !count || count > 4096) return {};
    const auto offsets = mem::ptr(m, fmg + off::Fmg_Offsets);
    std::vector<std::array<uint32_t, 4>> groups(count);
    if (!offsets || !m.read(fmg + off::Fmg_Group, groups.data(), count * sizeof(groups[0]))) return {};
    const auto slot = slotOf(groups, offsets, uint32_t(mission));
    uint64_t text{};
    std::wstring name;
    if (!slot || !mem::get(m, slot, text) || !text) return {};
    for (wchar_t c{}; name.size() < 64 && mem::get(m, fmg + text + name.size() * 2, c) && c;) name += c;
    return name;
}
[[nodiscard]] inline bool japanese(const mem::Memory& m) noexcept {
    uint32_t v = ~0u;
    return mem::get(m, m.base() + rva::Language, v) && v == 0;
}

// ------------------------------------------------------------- the selection
struct List {
    enum class Kind { Other, Rail, Group, Missions } kind{};  // Rail: AC DESIGN ... OPERATION
    int32_t rows{}, selected{}, caption{};           // caption: id of the selected row
    uintptr_t window{};
    bool operator==(const List&) const = default;
};
[[nodiscard]] inline bool named(const mem::Memory& m, uintptr_t text, std::wstring_view name) {
    std::array<wchar_t, 32> there{};
    return text && name.size() < there.size() && m.read(text, there.data(), (name.size() + 1) * sizeof(wchar_t)) &&
           std::wstring_view(there.data(), name.size()) == name && !there[name.size()];
}
// The open menu lists, outermost first. In the garage [0] is the rail and [1]
// the opened group. Read only.
[[nodiscard]] inline std::vector<List> lists(const mem::Memory& m) {
    std::vector<List> open;
    const auto menu = mem::ptr(m, m.base() + rva::MenuMan);
    const auto begin = menu ? mem::ptr(m, menu + off::Menu_WindowsBegin) : 0;
    const auto end = menu ? mem::ptr(m, menu + off::Menu_WindowsEnd) : 0;
    if (!begin || end < begin || end - begin > 16 * 8) return open;
    for (auto at = begin; at < end; at += 8) {
        List l;
        l.window = mem::ptr(m, at);
        uint64_t type{}, name{};
        if (!l.window || !mem::get(m, l.window, type) ||
            (type != m.base() + rva::ListWindow && type != m.base() + rva::MissionWindow) ||
            !mem::get(m, l.window + off::Win_Rows, l.rows) || !mem::get(m, l.window + off::Win_Selected, l.selected) ||
            !mem::get(m, l.window + off::Win_Name, name) ||
            l.rows < 0 || l.rows > (type == m.base() + rva::MissionWindow ? 128 : 64) || l.selected < -1 || l.selected >= std::max(l.rows, 1)) return {};
        l.kind = type == m.base() + rva::MissionWindow ? List::Kind::Missions :
                 named(m, name, L"01_GarageTopMenu") ? List::Kind::Rail :
                 named(m, name, L"01_GarageSubMenu") ? List::Kind::Group : List::Kind::Other;
        const auto rows = mem::ptr(m, l.window + off::Win_RowArray);
        if (l.selected >= 0 && l.rows && (!rows || !mem::get(m, rows + l.selected * off::Row_Stride + off::Row_Caption, l.caption)))
            return {};
        open.push_back(l);
    }
    return open;
}
// The COOP row that has the cursor, nullopt anywhere else. The ids are empty in
// the stock game, so a row that has one of them is ours. MISSION and REPLAY
// MISSION also stand for the mission list that was opened from them.
[[nodiscard]] inline std::optional<Row> focus(const std::vector<List>& open) noexcept {
    if (open.empty() || open[0].kind != List::Kind::Rail || open[0].caption != int32_t(Row::Coop)) return {};
    auto at = Row::Coop;
    for (size_t i = 1; i < open.size(); ++i) {
        if (open[i].kind == List::Kind::Missions && (at == Row::Mission || at == Row::Replay)) return i + 1 == open.size() ? std::optional(at) : std::nullopt;
        const auto row = static_cast<Row>(open[i].caption);
        if (open[i].kind != List::Kind::Group || row == Row::Coop || indexOf(row) == kRows.size()) return {};
        at = row;
    }
    return at;
}
// The function object of a row and the menu node it belongs to.
struct Decide { uintptr_t object{}, node{}, row{}; uint64_t type{}; int32_t caption{}; };
[[nodiscard]] inline std::optional<Decide> decide(const mem::Memory& m, const List& l, int32_t row) noexcept {
    const auto rows = row >= 0 && row < l.rows ? mem::ptr(m, l.window + off::Win_RowArray) : 0;
    Decide d;
    if (!rows || !mem::get(m, rows + row * off::Row_Stride + off::Row_Caption, d.caption)) return {};
    d.row = rows + row * off::Row_Stride;
    d.object = mem::ptr(m, d.row + off::Row_Decide);
    if (!d.object || !mem::get(m, d.object, d.type) || !mem::get(m, d.object + 8, d.node)) return {};
    return d;
}

// ------------------------------------------------------- which rows are grey
[[nodiscard]] inline std::wstring menuString(const mem::Memory& m, uintptr_t at, uintptr_t* where = nullptr) {
    uint64_t size{}, cap{};
    std::array<wchar_t, 32> text{};
    if (!mem::get(m, at + off::Str_Size, size) || !mem::get(m, at + off::Str_Cap, cap) || size >= text.size() || size > cap) return {};
    const auto from = cap < 8 ? at + off::Str_Text : mem::ptr(m, at + off::Str_Text);
    if (!from || !m.read(from, text.data(), size * sizeof(wchar_t))) return {};
    if (where) *where = from;
    return {text.data(), size};
}
// Makes the rows of the COOP list grey or not: in the menu tree for the next time the list opens, and in the rows of
// the open list. Returns how many rows of the tree are right.
inline unsigned show(const mem::Memory& m, const std::vector<List>& open, const View& view, uintptr_t* plainNode = nullptr, bool change = true) {
    if (open.empty() || open[0].kind != List::Kind::Rail) return 0;
    uintptr_t group{};
    for (int32_t i = 0; i < open[0].rows && !group; ++i)
        if (const auto d = decide(m, open[0], i); d && d->caption == int32_t(Row::Coop)) group = d->node;
    unsigned done = 0, guard = 0;
    for (auto node = mem::plausible(group) ? mem::ptr(m, group + off::Node_Child) : 0; node && guard < 16;
         node = mem::ptr(m, node + off::Node_Next), ++guard) {
        const auto begin = mem::ptr(m, node + off::Node_Attrs), end = mem::ptr(m, node + off::Node_Attrs + 8);
        if (!begin || end < begin || end - begin > 32 * off::Attr_Stride) return done;
        std::wstring id, word;
        uintptr_t letter{};
        for (auto a = begin; a + off::Attr_Stride <= end; a += off::Attr_Stride) {
            const auto name = menuString(m, a);
            if (name == L"captionID") id = menuString(m, a + off::Attr_Value);
            if (name == L"grayout") word = menuString(m, a + off::Attr_Value, &letter);
        }
        if (!word.starts_with(kGrey) || word.size() != kGrey.size() + 1) continue;
        for (const auto r : kRows) {
            if (id != std::to_wstring(uint32_t(r))) continue;
            if (plainNode && r == Row::Ready) *plainNode = node;
            const wchar_t want = grey(r, view) ? L'0' : L'1';
            done += word.back() == want || (change && mem::put(m, letter + kGrey.size() * sizeof(wchar_t), want));
        }
    }
    if (!change || open.size() < 2 || open[1].kind != List::Kind::Group) return done;
    for (int32_t i = 0; i < open[1].rows; ++i) {
        const auto d = decide(m, open[1], i);
        const auto row = d ? static_cast<Row>(d->caption) : Row::Coop;
        if (row == Row::Coop || std::find(kRows.begin(), kRows.end(), row) == kRows.end()) continue;
        const auto condition = mem::ptr(m, d->row + off::Row_Grey);
        uint64_t type{};
        int32_t flag{};
        uint8_t now{};
        const uint8_t want = !grey(row, view);
        if (condition && mem::get(m, condition, type) && type == m.base() + rva::FlagCondition &&
            mem::get(m, condition + off::Cond_Flag, flag) && flag == kGreyFlag &&
            mem::get(m, condition + off::Cond_Wanted, now) && now != want)
            (void)mem::put(m, condition + off::Cond_Wanted, want);
    }
    return done;
}

// ---------------------------------------------------------------- the presses
// Every row owns a function object that the game copies while the row has the
// cursor and calls once when it is pressed, whatever the input device. The
// objects of our rows get a table of our own that counts the call and then lets
// the game's function run. Only these heap objects change, never the game's
// table or its code.
//
// The rows of the mission list, and only while it was opened from COOP, get a
// table that notes the mission and then runs the game's function for a row
// without a url instead. That is what the game does for READY: nothing.
// So the stock briefing and sortie are never reached from here. MISSION itself
// does the same nothing while this pilot is not the host. LEAVE LOBBY asks first: the
// press opens the game's question, and only its YES counts. A row with a grayout
// condition has another function that asks the condition again; what a row may do
// is decided here, so its node goes straight to the function of a plain row.
//
// The game's own sorties get a table, too, while this pilot is in a lobby: it does
// that same nothing as long as `barred` is set, and else what the game would do.
namespace press {
inline constexpr size_t kSlots = 6;  // copy, move, call, type, delete, target
inline constexpr size_t kMissions = kRows.size();
using Slots = std::array<void*, kSlots>;
struct Shared {
    std::atomic<uint32_t> count{};
    std::atomic<uintptr_t> node{};   // the menu node the object has to belong to
    std::atomic<bool> shut{};        // MISSION: do not open the game's screen
};
inline std::array<Shared, kRows.size()> shared;
inline constexpr size_t kConditions = kMissions + 1;  // + n: row n with a grayout condition
inline constexpr size_t kBarred = kConditions + kRows.size();  // + 0: a plain row, + 1: one with a grayout condition
inline std::array<Slots, kBarred + 2> table{};
inline Slots stock{}, stockMission{}, stockGrey{};
template<size_t N> const Slots& original() noexcept { return N < kMissions || N == kBarred ? stock : N == kMissions ? stockMission : stockGrey; }
inline std::atomic<bool> barred{};
inline std::atomic<uint32_t> refused{};
inline std::atomic<uintptr_t> granted{};              // node of the one sortie row that opens all the same: REPLAY MISSION, for the host
inline std::atomic<uint64_t> chosen{};                // count << 32 | mission
inline std::atomic<uintptr_t> nothing{};              // node of a row without a url
inline std::atomic<bool> asking{};                    // LEAVE LOBBY means leaving now, and the text of its question stands
inline std::atomic<uint32_t> asked{}, unknown{};      // questions opened; and not opened, because the game built another one than we know
inline Slots stockYes{}, yes{};                       // of the function object behind YES
using Clone = void* (*)(void*, void*);
using Call = void* (*)(void*, void*, void*, void*);
template<size_t N, size_t Slot> void* clone(void* self, void* where) {
    void* made = reinterpret_cast<Clone>(original<N>()[Slot])(self, where);
    if (made) *static_cast<void**>(made) = table[N].data();
    return made;
}
inline constexpr size_t kLeave = indexOf(Row::Leave);
template<size_t Slot> void* cloneYes(void* self, void* where) {
    void* made = reinterpret_cast<Clone>(stockYes[Slot])(self, where);
    if (made) *static_cast<void**>(made) = yes.data();
    return made;
}
inline void leave(void*) { shared[kLeave].count.fetch_add(1, std::memory_order_release); }
// A job the menu does not get, as the game lets go of one: the count of its owners is at +8.
inline void drop(uintptr_t job) {
    if (job && _InterlockedExchangeAdd(reinterpret_cast<volatile long*>(job + 8), -1) == 1) (**reinterpret_cast<void (***)(uintptr_t)>(job))(job);
}
template<size_t N> void* call(void* self, void* a, void* b, void* c) {
    constexpr size_t row = N < kMissions ? N : N - kConditions;
    const auto node = static_cast<uintptr_t*>(self)[1], none = nothing.load(std::memory_order_acquire);
    const bool own = node == shared[row].node.load(std::memory_order_acquire);
    if constexpr (row == kLeave) {
        uintptr_t plain[2]{reinterpret_cast<uintptr_t>(table[row].data()), node};
        if (own && asking.load(std::memory_order_acquire)) {
            const auto made = static_cast<uintptr_t*>(reinterpret_cast<Call>(stock[2])(plain, a, b, c));
            if (made && coopask::take(mem::process(), *made, yes.data())) { asked.fetch_add(1, std::memory_order_release); return made; }
            if (made) drop(*made);
            unknown.fetch_add(1, std::memory_order_release);   // the pilot can leave all the same, without a question
        }
        if (own) leave(nullptr);
        plain[1] = none;                                       // known before this row was taken over: Presses::watch()
        return reinterpret_cast<Call>(stock[2])(plain, a, b, c);
    }
    if (own) shared[row].count.fetch_add(1, std::memory_order_release);
    uintptr_t plain[2]{reinterpret_cast<uintptr_t>(table[row].data()), none && shared[row].shut.load(std::memory_order_acquire) ? none : node};
    return reinterpret_cast<Call>(stock[2])(plain, a, b, c);
}
inline void* choose(void* self, void* a, void* b, void* c) {
    const auto mission = uint64_t(static_cast<uint32_t*>(self)[2]);
    chosen.store(((chosen.load(std::memory_order_relaxed) >> 32) + 1) << 32 | mission, std::memory_order_release);
    uintptr_t none[2]{*static_cast<uintptr_t*>(self), nothing.load(std::memory_order_acquire)};
    return reinterpret_cast<Call>(stock[2])(none, a, b, c);
}
template<size_t N> void* bar(void* self, void* a, void* b, void* c) {
    const auto none = nothing.load(std::memory_order_acquire);
    const auto node = static_cast<uintptr_t*>(self)[1];
    if (!none || !barred.load(std::memory_order_acquire) || (node && node == granted.load(std::memory_order_acquire)))
        return reinterpret_cast<Call>(original<N>()[2])(self, a, b, c);
    refused.fetch_add(1, std::memory_order_release);
    uintptr_t plain[2]{reinterpret_cast<uintptr_t>(stock.data()), none};
    return reinterpret_cast<Call>(stock[2])(plain, a, b, c);
}
template<size_t N> void build(const Slots& from) {
    table[N] = from;
    table[N][0] = reinterpret_cast<void*>(&clone<N, 0>);
    table[N][1] = reinterpret_cast<void*>(&clone<N, 1>);
    if constexpr (N == kMissions) table[N][2] = reinterpret_cast<void*>(&choose);
    else if constexpr (N >= kBarred) table[N][2] = reinterpret_cast<void*>(&bar<N>);
    else table[N][2] = reinterpret_cast<void*>(&call<N>);
}
// Exchanges [address] only while it still has the expected value: the game may
// close the menu at any moment on its own thread.
inline bool exchange(uintptr_t address, uint64_t expected, uint64_t value) noexcept {
#ifndef AC6_MEM_NO_WINDOWS
    __try {
        return uint64_t(InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(address),
                                                     LONG64(value), LONG64(expected))) == expected;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
#else
    (void)address; (void)expected; (void)value;
    return false;
#endif
}
}  // namespace press
// In-process only (the add-on). watch() once per presented frame with lists().
class Presses {
public:
    struct Press {
        Row row{};
        int32_t mission{};  // for Row::Mission and Row::Replay: the mission chosen in the list, 0 = the list was opened
        bool operator==(const Press&) const = default;
    };
    // Rows armed right now: those of the innermost list, when it belongs to COOP.
    unsigned watch(const mem::Memory& m, const std::vector<List>& open, const View& view) {
        for (const auto r : {Row::Mission, Row::Replay}) press::shared[indexOf(r)].shut.store(act(r, view) != Act::Mission, std::memory_order_release);
        press::asking.store(text && press::yes[0] && view.in() && act(Row::Leave, view) == Act::Leave, std::memory_order_release);
        bar(m, open, view.in() || view.busy(), view.canChoose);
        if ((!focus(open) && !(view.canChoose && replays(open))) || open.size() < 2 || !tables(m)) return 0;
        const auto& list = open.back();
        const bool missions = list.kind == List::Kind::Missions;
        if (missions && !press::nothing.load(std::memory_order_acquire)) return 0;
        if (missions) from = focus(open).value_or(Row::Replay);    // the list is closed again when its press is taken
        const auto plain = m.base() + (missions ? rva::MissionDecide : rva::RowDecide), condition = m.base() + rva::GreyRowDecide;
        unsigned armed = 0;
        for (int32_t i = 0; i < list.rows; ++i) {
            const auto d = decide(m, list, i);
            const auto n = missions ? press::kMissions : d ? indexOf(static_cast<Row>(d->caption)) : kRows.size();
            if (!d || (!missions && (n == kRows.size() || !d->node))) continue;
            const auto ours = reinterpret_cast<uint64_t>(press::table[n].data());
            const auto oursGrey = missions ? 0 : reinterpret_cast<uint64_t>(press::table[press::kConditions + n].data());
            const bool taken = d->type == ours || (oursGrey && d->type == oursGrey);
            const auto want = d->type == plain ? ours : d->type == condition ? oursGrey : 0;
            if ((!taken && !want) || (!missions && kRows[n] == Row::Leave && !press::nothing.load(std::memory_order_acquire))) continue;
            if (!missions) press::shared[n].node.store(d->node, std::memory_order_release);
            // READY has no url. Its node lives as long as the garage menu,
            // below the mission list that is opened from the same list.
            if (!missions && kRows[n] == Row::Ready) press::nothing.store(d->node, std::memory_order_release);
            const bool mine = taken || press::exchange(d->object, d->type, want);
            armed += mine;
            // The choice is made: back to the COOP list by itself, as after a sortie.
            int32_t end{};
            if (missions && mine && mem::get(m, d->row + off::Row_End, end) && !end) (void)mem::put(m, d->row + off::Row_End, int32_t{2});
        }
        return armed;
    }
    // One of the game's own sorties was pressed in a lobby, since the last call.
    [[nodiscard]] bool barred() noexcept { const auto n = press::refused.load(std::memory_order_acquire); return std::exchange(turned, n) != n; }
    // Does the text of the question stand (NativeRow::asks())? Without it LEAVE LOBBY leaves at once.
    void question(bool stands) noexcept { text = stands; }
    // Rows of the game whose press is watched now, for the log.
    [[nodiscard]] unsigned watched() const noexcept { return held; }
    // What was pressed since the last call, each press once.
    [[nodiscard]] std::optional<Press> take() noexcept {
        if (const auto now = press::chosen.load(std::memory_order_acquire); now >> 32 != seenMission >> 32) {
            seenMission = now;  // only the last one counts
            return Press{from, int32_t(uint32_t(now))};
        }
        for (size_t n = 0; n < kRows.size(); ++n)
            if (press::shared[n].count.load(std::memory_order_acquire) != seen[n]) {
                ++seen[n];
                return Press{kRows[n], 0};
            }
        return {};
    }
private:
    std::array<uint32_t, kRows.size()> seen{};
    uint64_t seenMission{};
    Row from{Row::Mission};                                    // the row whose list was open last
    uint32_t turned{};
    unsigned held{};
    bool text{};

    // MISSION, REPLAY MISSION, TRAINING, ARENA and NEST: another sortie would tear the lobby apart.
    static constexpr int32_t kOperation = 100004, kReplay = 104003;
    static constexpr std::array<int32_t, 5> kSorties{104001, kReplay, 104010, 104000, 100005};
    // The list of the cleared missions, opened from OPERATION. The host of a lobby chooses there as in the list of MISSION.
    static bool replays(const std::vector<List>& open) noexcept {
        return open.size() == 3 && open[0].kind == List::Kind::Rail && open[0].caption == kOperation &&
               open[1].kind == List::Kind::Group && open[1].caption == kReplay && open[2].kind == List::Kind::Missions;
    }
    void bar(const mem::Memory& m, const std::vector<List>& open, bool in, bool chooses) {
        held = 0;
        uintptr_t may{};
        struct Tell { uintptr_t& v; ~Tell() { press::granted.store(v, std::memory_order_release); } } tell{may};   // on every way out
        const bool rail = !open.empty() && open.size() <= 2 && open[0].kind == List::Kind::Rail && (open.size() == 1 || open[1].kind == List::Kind::Group);
        // The node of READY is the row that does nothing. It is in the tree whether or not COOP was ever opened.
        uintptr_t none{};
        if (in && rail) (void)show(m, open, View{}, &none, false);
        if (none) press::nothing.store(none, std::memory_order_release);
        press::barred.store(in, std::memory_order_release);
        if (!in || !rail || !press::nothing.load(std::memory_order_acquire) || !tables(m)) return;
        for (const auto& list : open) for (int32_t i = 0; i < list.rows; ++i) {
            const auto d = decide(m, list, i);
            if (!d || std::find(kSorties.begin(), kSorties.end(), d->caption) == kSorties.end()) continue;
            const auto plain = reinterpret_cast<uint64_t>(press::table[press::kBarred].data()), grey = reinterpret_cast<uint64_t>(press::table[press::kBarred + 1].data());
            const auto want = d->type == m.base() + rva::RowDecide ? plain : d->type == m.base() + rva::GreyRowDecide ? grey : 0;
            held += d->type == plain || d->type == grey || (want && press::exchange(d->object, d->type, want));
            if (chooses && d->caption == kReplay) may = d->node;
        }
    }

    static bool tables(const mem::Memory& m) {
        if (press::stock[0]) return true;
        press::Slots rows{}, missions{}, conditions{};
        if (!m.read(m.base() + rva::RowDecide, rows.data(), sizeof(rows)) || !rows[0] || !rows[2] ||
            !m.read(m.base() + rva::MissionDecide, missions.data(), sizeof(missions)) || !missions[0] ||
            !m.read(m.base() + rva::GreyRowDecide, conditions.data(), sizeof(conditions)) || !conditions[0]) return false;
        if (press::Slots home{}; m.read(m.base() + coopask::rva::Yes, home.data(), sizeof(home)) && home[0] && home[1]) {
            press::stockYes = press::yes = home;
            press::yes[0] = reinterpret_cast<void*>(&press::cloneYes<0>);
            press::yes[1] = reinterpret_cast<void*>(&press::cloneYes<1>);
            press::yes[2] = reinterpret_cast<void*>(&press::leave);
        }
        press::stockMission = missions;
        press::stockGrey = conditions;
        press::stock = rows;
        [&]<size_t... N>(std::index_sequence<N...>) { ((press::build<N>(rows), press::build<press::kConditions + N>(conditions)), ...); }(std::make_index_sequence<kRows.size()>{});
        press::build<press::kMissions>(missions);
        press::build<press::kBarred>(rows);
        press::build<press::kBarred + 1>(conditions);
        return true;
    }
};

// ------------------------------------------------------------------ the row
class NativeRow {
public:
    enum class State {
        Waiting,  // the game has not loaded the menu text yet
        Placed,   // the row is in the text the next garage is built from
        Refused   // not the stock menu: nothing was written
    };
    struct Status {
        State state{State::Waiting};
        unsigned texts{};    // captions and help lines in place, kTexts when complete
        bool operator==(const Status&) const = default;
    };
    static constexpr unsigned kTexts = 2 * unsigned(kRows.size());
    // Called from Present, always on the same thread. The menu text is in memory about 10 s before the first garage
    // reads it. Cheap: looks four times a second until complete, then once, and at once when the lobby has changed.
    // `read`: the game may be reading the menu's description now, because the garage is on the screen. Then it is only
    // looked at. It is there from the title on, so the row is in it long before.
    bool updateRow() const noexcept { return !placed.empty() && placed.find(kUpdateXml)!=std::string::npos; }
    Status tick(const mem::Memory& m, uint64_t nowMs, const View& view = {}, bool read = false, bool offer = false) {
        if(offer!=advertised) { advertised=offer;next=0; }
        if (nowMs < next && view == last) return status;
        // Also false while the image is still being unpacked at start-up.
        if (!mem::supported(m)) { next = nowMs + 1000; return status; }
        const bool ja = japanese(m);
        for (size_t i = 0; i < kRows.size(); ++i) {
            const auto t = rowText(kRows[i], view, ja);
            wanted[i] = {keep(t.caption), keep(t.help)};
        }
        last = view;
        // The game reloads its text tables on the way to the garage, so a
        // table seen for the first time is filled again. The full search runs
        // only when a table has moved: this is the render thread.
        if (known.empty() || std::any_of(known.begin(), known.end(),
                                         [&](const Table& t) { return mem::ptr(m, t.home) != t.fmg; }))
            known = tables(m);
        bool caption=false,help=false;
        if(offer || updateRow()) for(const auto& t:known) if(t.update) {
            const auto word=keep(t.captions?L"MOD UPDATE":ja?L"MOD の更新を確認する。":L"Review the mod update.");
            if(put(m,t.update,reinterpret_cast<uintptr_t>(word)-t.fmg)) (t.captions?caption:help)=true;
        }
        status.state=xml(m,read,offer && caption && help);
        unsigned done = 0;
        for (const auto& t : known)
            for (size_t i = 0; i < kRows.size(); ++i) done += text(m, t, i);
        status.texts = done;
        if (!asks_.fmg || mem::ptr(m, asks_.home) != asks_.fmg) asks_ = question(m);
        // The line break is the game's own way of asking.
        const bool host = view.role == lobby::Role::Host;
        const auto ask = keep(host ? (ja ? L"ロビーを解散します\nよろしいですか？" : L"Disband the lobby?") : (ja ? L"ロビーから退出します\nよろしいですか？" : L"Leave the lobby?"));
        stands = asks_.fmg && put(m, asks_.slot, reinterpret_cast<uintptr_t>(ask) - asks_.fmg);
        next = nowMs + (status.state == State::Placed && done >= kTexts ? 1000 : 250);
        return status;
    }
    // The text of LEAVE LOBBY's question is in place.
    [[nodiscard]] bool asks() const noexcept { return stands; }
    // Puts back every value that is still ours. The open garage keeps its row
    // until it is built again.
    void restore(const mem::Memory& m) {
        for (const auto& w : written) {
            uint64_t now{};
            if (mem::get(m, w.slot, now) && now == w.value) (void)mem::put(m, w.slot, uint64_t{0});
        }
        written.clear();
        known.clear();
        asks_ = {};
        stands = false;
        std::string now(stock.size(), '\0');
        if (!stock.empty() && m.read(data, now.data(), now.size()) && now == placed)
            m.write(data, stock.data(), stock.size());
        stock.clear();
        placed.clear();
        status = {};
        next = 0;
        last = {};
    }
private:
    struct Written { uintptr_t slot{}; uint64_t value{}; };
    std::string stock, placed;
    std::vector<Written> written;
    std::vector<Table> known;
    Question asks_;
    bool stands{}, advertised{};
    uintptr_t data{};
    uint64_t next{};
    Status status{};
    View last;
    std::array<std::pair<const wchar_t*, const wchar_t*>, kRows.size()> wanted{};

    // The game reads the texts on its own thread whenever it likes, so a text
    // that was shown once stays in memory: names, counts and missions are few.
    static const wchar_t* keep(const std::wstring& text) {
        static std::set<std::wstring> all;
        return all.insert(text).first->c_str();
    }
    State xml(const mem::Memory& m, bool read, bool offer) {
        const auto r = resource(m, L"TopMenu");
        if (!r) return State::Waiting;
        std::string now(size_t(r->size), '\0');
        if (!m.read(r->data, now.data(), now.size())) return State::Waiting;
        const bool already=hasRow(now);
        if(already && (read || !offer || now!=placed || data!=r->data || updateRow())) return State::Placed;
        if (read) return State::Waiting;
        auto changed = withRow(already?stock:now,offer);
        if(!changed && offer) {
            if(already) return State::Placed;
            changed=withRow(now);
        }
        if (!changed) return State::Refused;
        std::string back(changed->size(), '\0');
        if (!m.write(r->data, changed->data(), changed->size()) ||
            !m.read(r->data, back.data(), back.size()) || back != *changed) return State::Refused;
        data = r->data;
        if(!already) stock = std::move(now);
        placed = std::move(*changed);
        return State::Placed;
    }
    // 1 when the row's text is there. A text of the game itself is never replaced.
    unsigned text(const mem::Memory& m, const Table& t, size_t i) {
        return put(m, t.slot[i], reinterpret_cast<uintptr_t>(t.captions ? wanted[i].first : wanted[i].second) - t.fmg);
    }
    unsigned put(const mem::Memory& m, uintptr_t slot, uint64_t want) {
        uint64_t now{};
        if (!mem::get(m, slot, now)) return 0;
        if (now == want) return 1;
        const bool ours = std::any_of(written.begin(), written.end(),
                                      [&](const Written& w) { return w.slot == slot && w.value == now; });
        if ((now && !ours) || !mem::put(m, slot, want)) return 0;
        std::erase_if(written, [&](const Written& w) { return w.slot == slot; });
        written.push_back({slot, want});
        return 1;
    }
};
}  // namespace ac6::coopnative
