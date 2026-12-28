#pragma once
// The COOP entry of the garage as a row of the game's own menu.
//
// The garage menu is built from an XML text ("TopMenu") that the game keeps in
// its menu repository and parses every time the garage opens. The stock text
// has one empty row (<NullCmd/>) between NEST and OPERATION. Before the garage
// is parsed that row is exchanged for a COOP group with two entries, and the
// captions go into ids that are empty in the game's own text tables. The game
// then draws, sounds and moves the cursor itself, on the monitor and in VR.
//
//  - Only heap data of the running game changes: no file, no code, no save.
//    restore() puts the menu text and the captions back. Without the MOD
//    nothing is different.
//  - Anything that does not look exactly like the stock 1.09.0.0 data is left
//    alone (State::Refused).
//  - Addresses and evidence: docs/coop_game_link.md, chapter 2.
#include "ac6_mem.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ac6::coopnative {
namespace rva {
    constexpr uint32_t MenuRepository = 0x4E24B30;  // MenuRepositoryImp*: named menu texts
    constexpr uint32_t MsgRepository  = 0x4E256D8;  // MsgRepositoryImp*: text tables by category
    constexpr uint32_t MenuMan        = 0x4E15530;  // CSMenuMan*
    constexpr uint32_t ListWindow     = 0x39206A8;  // vtable: a menu window with one list of rows
    constexpr uint32_t RowDecide      = 0x3920C78;  // vtable of the std::function a row runs when it is pressed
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
    // MsgRepositoryImp
    constexpr uint32_t Msg_Groups     = 0x08;       // table**: [0] is the array by category
    constexpr uint32_t Msg_Categories = 0x14;       // uint32
    // text table (FMG): groups of consecutive ids, then 64-bit offsets from the table
    constexpr uint32_t Fmg_One     = 0x08;          // uint32, 1
    constexpr uint32_t Fmg_Groups  = 0x0C;          // uint32
    constexpr uint32_t Fmg_Offsets = 0x18;          // uint64*
    constexpr uint32_t Fmg_Group   = 0x28;          // {uint32 index, first id, last id, 0}[]
}

// Ids that are empty in both the caption table and the help-line table of the
// stock game. The same id is used for a row's caption and for its help line.
enum class Row : uint32_t { Coop = 100003, Create = 104005, Accept = 104006 };
inline constexpr std::array<Row, 3> kRows{Row::Coop, Row::Create, Row::Accept};
inline constexpr uint32_t kNest = 100005, kDesign = 102002;

struct Label { const wchar_t *caption, *help; };
// The help line is Japanese or English by the game's text language; other
// languages get English. Row names are Latin capitals in every language, as in
// the stock menu: the font of these rows has no Japanese glyphs.
[[nodiscard]] constexpr Label label(Row r, bool japanese) noexcept {
    switch (r) {
    case Row::Coop:   return japanese ? Label{L"COOP", L"フレンドと協力してミッションに出撃します"}
                                      : Label{L"COOP", L"Sortie on missions together with friends"};
    case Row::Create: return japanese ? Label{L"CREATE SQUAD", L"部隊を作り、Steam のフレンドを招待します"}
                                      : Label{L"CREATE SQUAD", L"Create a squad and invite Steam friends"};
    case Row::Accept: return japanese ? Label{L"ACCEPT INVITE", L"フレンドから届いた招待で部隊に入ります"}
                                      : Label{L"ACCEPT INVITE", L"Join the squad of a friend who invited you"};
    }
    return {L"", L""};
}

// ------------------------------------------------------------------- the XML
// Same camera events as the stock OPERATION group, so no other event flag is
// ever written. The two entries have no url: the game does nothing with them.
inline constexpr std::string_view kRowXml =
    "<Group captionID=\"100003\" onclick=\"changeCamera/eventFlag=5001,camIdx=3\""
    " onfocus=\"changeCamera/eventFlag=5011,camIdx=0\" onreturn=\"changeCamera/eventFlag=5011,camIdx=0\""
    " resource=\"01_GarageSubMenu\" autoHide=\"false\" expandable=\"true\">"
    "<Cmd captionID=\"104005\" autoHide=\"false\"/><Cmd captionID=\"104006\" autoHide=\"false\"/></Group>";

[[nodiscard]] inline bool hasRow(std::string_view xml) noexcept { return xml.find(kRowXml) != std::string_view::npos; }

// The stock text with the empty row exchanged, in exactly the same number of
// bytes. Comments and indentation make the room. nullopt = not the stock menu.
[[nodiscard]] inline std::optional<std::string> withRow(std::string_view xml) {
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
[[nodiscard]] inline bool japanese(const mem::Memory& m) noexcept {
    uint32_t v = ~0u;
    return mem::get(m, m.base() + rva::Language, v) && v == 0;
}

// ------------------------------------------------------------- the selection
struct List {
    enum class Kind { Other, Rail, Group } kind{};  // Rail: AC DESIGN ... OPERATION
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
        if (!l.window || !mem::get(m, l.window, type) || type != m.base() + rva::ListWindow ||
            !mem::get(m, l.window + off::Win_Rows, l.rows) || !mem::get(m, l.window + off::Win_Selected, l.selected) ||
            !mem::get(m, l.window + off::Win_Name, name) ||
            l.rows < 0 || l.rows > 64 || l.selected < -1 || l.selected >= std::max(l.rows, 1)) return {};
        l.kind = named(m, name, L"01_GarageTopMenu") ? List::Kind::Rail :
                 named(m, name, L"01_GarageSubMenu") ? List::Kind::Group : List::Kind::Other;
        const auto rows = mem::ptr(m, l.window + off::Win_RowArray);
        if (l.selected >= 0 && l.rows && (!rows || !mem::get(m, rows + l.selected * off::Row_Stride + off::Row_Caption, l.caption)))
            return {};
        open.push_back(l);
    }
    return open;
}
enum class Focus { None, Row, Create, Accept };
// Where the cursor is, as far as COOP is concerned. The ids are empty in the
// stock game, so a row that has one of them is ours.
[[nodiscard]] inline Focus focus(const std::vector<List>& open) noexcept {
    if (open.empty() || open.size() > 2 || open[0].kind != List::Kind::Rail ||
        open[0].caption != int32_t(Row::Coop)) return Focus::None;
    if (open.size() == 1) return Focus::Row;
    if (open[1].kind != List::Kind::Group) return Focus::None;
    return open[1].caption == int32_t(Row::Create) ? Focus::Create :
           open[1].caption == int32_t(Row::Accept) ? Focus::Accept : Focus::None;
}

// ---------------------------------------------------------------- the presses
// Every row owns a function object that the game copies while the row has the
// cursor and calls once when it is pressed, whatever the input device. The two
// COOP entries have nothing to do in the stock game. Their objects get a table
// of our own that counts the call and then lets the game's function run. Only
// these heap objects change, never the game's table or its code.
namespace press {
inline constexpr size_t kSlots = 6;  // copy, move, call, type, delete, target
struct Shared {
    std::atomic<uint32_t> count{};
    std::atomic<uintptr_t> node{};   // the menu node the object has to belong to
};
inline std::array<Shared, 2> shared;              // [0] Create, [1] Accept
inline std::array<std::array<void*, kSlots>, 2> table{};
inline std::array<void*, kSlots> stock{};
using Clone = void* (*)(void*, void*);
using Call = void* (*)(void*, void*, void*, void*);
template<size_t N, size_t Slot> void* clone(void* self, void* where) {
    void* made = reinterpret_cast<Clone>(stock[Slot])(self, where);
    if (made) *static_cast<void**>(made) = table[N].data();
    return made;
}
template<size_t N> void* call(void* self, void* a, void* b, void* c) {
    if (static_cast<uintptr_t*>(self)[1] == shared[N].node.load(std::memory_order_acquire))
        shared[N].count.fetch_add(1, std::memory_order_release);
    return reinterpret_cast<Call>(stock[2])(self, a, b, c);
}
template<size_t N> void build() {
    table[N] = stock;
    table[N][0] = reinterpret_cast<void*>(&clone<N, 0>);
    table[N][1] = reinterpret_cast<void*>(&clone<N, 1>);
    table[N][2] = reinterpret_cast<void*>(&call<N>);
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
    // Rows armed right now, 2 while the COOP group is open.
    unsigned watch(const mem::Memory& m, const std::vector<List>& open) {
        const auto where = focus(open);
        if (where != Focus::Create && where != Focus::Accept) return 0;
        const auto stockTable = m.base() + rva::RowDecide;
        if (!press::stock[0]) {
            if (!m.read(stockTable, press::stock.data(), sizeof(press::stock)) || !press::stock[0]) return 0;
            press::build<0>();
            press::build<1>();
        }
        const auto rows = mem::ptr(m, open[1].window + off::Win_RowArray);
        unsigned armed = 0;
        for (int32_t i = 0; rows && i < open[1].rows; ++i) {
            const auto row = rows + i * off::Row_Stride;
            int32_t caption{};
            if (!mem::get(m, row + off::Row_Caption, caption)) return armed;
            const size_t n = caption == int32_t(Row::Create) ? 0 : caption == int32_t(Row::Accept) ? 1 : 2;
            const auto object = n < 2 ? mem::ptr(m, row + off::Row_Decide) : 0;
            uint64_t type{};
            uintptr_t node{};
            if (!object || !mem::get(m, object, type) || !mem::get(m, object + 8, node) || !node) continue;
            const auto ours = reinterpret_cast<uint64_t>(press::table[n].data());
            press::shared[n].node.store(node, std::memory_order_release);
            armed += type == ours || (type == stockTable && press::exchange(object, stockTable, ours));
        }
        return armed;
    }
    // The entry that was pressed since the last call, each press once.
    [[nodiscard]] Focus take() noexcept {
        for (size_t n = 0; n < 2; ++n)
            if (const auto now = press::shared[n].count.load(std::memory_order_acquire); now != seen[n]) {
                ++seen[n];
                return n ? Focus::Accept : Focus::Create;
            }
        return Focus::None;
    }
private:
    std::array<uint32_t, 2> seen{};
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
        unsigned texts{};    // captions and help lines in place, 6 when complete
        bool operator==(const Status&) const = default;
    };
    // Called from Present, always on the same thread. The menu text is in memory about 10 s before the first garage
    // reads it. Cheap: looks four times a second until complete, then once.
    Status tick(const mem::Memory& m, uint64_t nowMs) {
        if (nowMs < next) return status;
        // Also false while the image is still being unpacked at start-up.
        if (!mem::supported(m)) { next = nowMs + 1000; return status; }
        const bool ja = japanese(m);
        status.state = xml(m);
        // The game reloads its text tables on the way to the garage, so a
        // table seen for the first time is filled again. The full search runs
        // only when a table has moved: this is the render thread.
        if (known.empty() || std::any_of(known.begin(), known.end(),
                                         [&](const Table& t) { return mem::ptr(m, t.home) != t.fmg; }))
            known = tables(m);
        unsigned done = 0;
        for (const auto& t : known)
            for (size_t i = 0; i < kRows.size(); ++i) done += text(m, t, i, ja);
        status.texts = done;
        next = nowMs + (status.state == State::Placed && done >= 2 * kRows.size() ? 1000 : 250);
        return status;
    }
    // Puts back every value that is still ours. The open garage keeps its row
    // until it is built again.
    void restore(const mem::Memory& m) {
        for (const auto& w : written) {
            uint64_t now{};
            if (mem::get(m, w.slot, now) && now == w.value) (void)mem::put(m, w.slot, uint64_t{0});
        }
        written.clear();
        known.clear();
        std::string now(stock.size(), '\0');
        if (!stock.empty() && m.read(data, now.data(), now.size()) && now == placed)
            m.write(data, stock.data(), stock.size());
        stock.clear();
        placed.clear();
        status = {};
        next = 0;
    }
private:
    struct Written { uintptr_t slot{}; uint64_t value{}; };
    std::string stock, placed;
    std::vector<Written> written;
    std::vector<Table> known;
    uintptr_t data{};
    uint64_t next{};
    Status status{};

    State xml(const mem::Memory& m) {
        const auto r = resource(m, L"TopMenu");
        if (!r) return State::Waiting;
        std::string now(size_t(r->size), '\0');
        if (!m.read(r->data, now.data(), now.size())) return State::Waiting;
        if (hasRow(now)) return State::Placed;
        auto changed = withRow(now);
        if (!changed) return State::Refused;
        std::string back(changed->size(), '\0');
        if (!m.write(r->data, changed->data(), changed->size()) ||
            !m.read(r->data, back.data(), back.size()) || back != *changed) return State::Refused;
        data = r->data;
        stock = std::move(now);
        placed = std::move(*changed);
        return State::Placed;
    }
    // 1 when the row's text is there. A text of the game itself is never replaced.
    unsigned text(const mem::Memory& m, const Table& t, size_t i, bool ja) {
        const auto l = label(kRows[i], ja);
        const uint64_t want = reinterpret_cast<uintptr_t>(t.captions ? l.caption : l.help) - t.fmg;
        uint64_t now{};
        if (!mem::get(m, t.slot[i], now)) return 0;
        if (now == want) return 1;
        const bool ours = std::any_of(written.begin(), written.end(),
                                      [&](const Written& w) { return w.slot == t.slot[i] && w.value == now; });
        if ((now && !ours) || !mem::put(m, t.slot[i], want)) return 0;
        std::erase_if(written, [&](const Written& w) { return w.slot == t.slot[i]; });
        written.push_back({t.slot[i], want});
        return 1;
    }
};
}  // namespace ac6::coopnative
