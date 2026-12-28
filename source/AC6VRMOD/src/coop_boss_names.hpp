#pragma once
// "NAME 2" for the gauge of a second boss of the same name. A gauge has only a number, and that is a row of ACCOUNT_PARAM:
// its first word is the id of two texts of the NPC names (category 18), the machine and behind it the pilot (0x140E3E2E0).
// So a row that has no text in any language is lent for as long as the gauge is shown. It points to ids without a text, and
// the offsets there to texts of ours (coop_squad_rows.hpp does the same with the rows of the garage).
#include "ac6_mem.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <string>
#include <vector>

namespace ac6::coopfoes {
class BossNames {
public:
    // No script and no enemy has such a row. The ids: free in all languages, with the three behind them.
    struct Lent { int32_t row, text; };
    static constexpr std::array<Lent, 8> kFree{{{91000, 14}, {91010, 18}, {91020, 54}, {91030, 64}, {91040, 114}, {91050, 124}, {91060, 134}, {91070, 144}}};
    // What the mission calls the one whose gauge has this name. Any thread.
    [[nodiscard]] static int32_t mission(int32_t name) noexcept {
        for (size_t i = 0; i < kFree.size(); ++i) if (name == kFree[i].row) if (const auto is = of()[i].load(std::memory_order_acquire); is >= 0) return is;
        return name;
    }
    // The number to show for the `number`th of them (2 or more). `name` itself where that cannot be done.
    [[nodiscard]] static int32_t give(const mem::Memory& m, int32_t name, unsigned number) {
        name = mission(name);
        if (number < 2 || number > 9) return name;
        const Table t(m);
        Row its{};
        const auto from = rowOf(m, name);
        if (!from || !mem::get(m, from, its)) return name;
        const auto machine = t.text(m, its.text), pilot = t.text(m, its.text + 1);
        if (machine.empty() && pilot.empty()) return name;
        // The game reads the texts when the number in a gauge changes, so the same one does not come twice in a row.
        const auto first = next().load();
        for (size_t n = 0; n < kFree.size(); ++n) {
            const auto i = (first + n) % kFree.size();
            if (of()[i].load() >= 0) continue;
            const auto row = rowOf(m, kFree[i].row);
            Row is{};
            if (!row || !mem::get(m, row, is) || is != Row{kFree[i].row, 0} || !t.isFree(m, i, 0) || !t.isFree(m, i, 1)) continue;
            auto& w = words()[i];
            w = {};
            if (machine.empty()) std::swprintf(w[1].data(), kMost, L"%.*ls %u", int(kMost) - 4, pilot.c_str(), number);
            else {
                std::swprintf(w[0].data(), kMost, L"%.*ls %u", int(kMost) - 4, machine.c_str(), number);
                std::swprintf(w[1].data(), kMost, L"%.*ls", int(kMost) - 1, pilot.c_str());
            }
            if (t.put(m, i, 0) && t.put(m, i, 1) && mem::put(m, row, Row{kFree[i].text, its.emblem})) {
                of()[i].store(name, std::memory_order_release);
                next().store((i + 1) % kFree.size());
                return kFree[i].row;
            }
            restore(m, t, i);
            return name;
        }
        return name;
    }
    // Its gauge is gone.
    static void back(const mem::Memory& m, int32_t given) {
        for (size_t i = 0; i < kFree.size(); ++i) if (given == kFree[i].row && of()[i].load() >= 0) {
            restore(m, Table(m), i);
            of()[i].store(-1, std::memory_order_release);      // the texts themselves stay: somebody may just be reading them
        }
    }
private:
    struct Row { int32_t text{}, emblem{}; bool operator==(const Row&) const = default; };
    static constexpr uint32_t kParams = 0x4E27300, kAccountParam = 199;
    static constexpr size_t kMost = 80;
    using Words = std::array<std::array<std::array<wchar_t, kMost>, 2>, kFree.size()>;
    static Words& words() noexcept { static Words w{}; return w; }
    static std::array<std::atomic<int32_t>, kFree.size()>& of() noexcept { static std::array<std::atomic<int32_t>, kFree.size()> a{-1, -1, -1, -1, -1, -1, -1, -1}; return a; }
    static std::atomic<size_t>& next() noexcept { static std::atomic<size_t> n{}; return n; }
    [[nodiscard]] static uintptr_t rowOf(const mem::Memory& m, int32_t id) noexcept {
        const auto repo = mem::ptr(m, m.base() + kParams), entry = repo ? mem::ptr(m, repo + kAccountParam * 72ull + 0x88) : 0;
        const auto holder = entry ? mem::ptr(m, entry + 0x80) : 0, file = holder ? mem::ptr(m, holder + 0x80) : 0;
        uint16_t rows{};
        if (!file || !mem::get(m, file + 0x0A, rows)) return 0;
        struct Entry { int32_t id, pad; int64_t at, name; } e{};
        for (uint32_t low = 0, high = rows; low < high;) {     // sorted by id
            const auto mid = (low + high) / 2;
            if (!mem::get(m, file + 0x40 + mid * sizeof(Entry), e)) return 0;
            if (e.id == id) return e.at > 0 && e.at < 0x1000000 ? file + uintptr_t(e.at) : 0;
            (e.id < id ? low : high) = e.id < id ? mid + 1 : mid;
        }
        return 0;
    }
    struct Table {
        static constexpr uint32_t kRepository = 0x4E256D8, kCategory = 18;
        uintptr_t fmg{}, offsets{};
        std::vector<std::array<uint32_t, 4>> groups;           // index, first id, last id, 0
        explicit Table(const mem::Memory& m) {
            const auto repo = mem::ptr(m, m.base() + kRepository);
            uint32_t categories{}, one{}, count{};
            const auto lists = repo && mem::get(m, repo + 0x14, categories) && categories > kCategory && categories <= 4096 ? mem::ptr(m, repo + 0x08) : 0;
            const auto array = lists ? mem::ptr(m, lists) : 0;
            const auto f = array ? mem::ptr(m, array + kCategory * 8ull) : 0;
            if (!f || !mem::get(m, f + 0x08, one) || one != 1 || !mem::get(m, f + 0x0C, count) || !count || count > 4096) return;
            offsets = mem::ptr(m, f + 0x18);
            groups.resize(count);
            if (!offsets || !m.read(f + 0x28, groups.data(), count * sizeof(groups[0]))) { groups.clear(); return; }
            fmg = f;
        }
        [[nodiscard]] uintptr_t slot(int32_t id) const noexcept {
            for (const auto& g : groups) if (id >= 0 && uint32_t(id) >= g[1] && uint32_t(id) <= g[2]) return offsets + (uint64_t(g[0]) + uint32_t(id) - g[1]) * 8;
            return 0;
        }
        [[nodiscard]] std::wstring text(const mem::Memory& m, int32_t id) const {
            const auto s = slot(id);
            uint64_t at{};
            std::wstring name;
            if (!s || !mem::get(m, s, at) || !at) return {};
            for (wchar_t c{}; name.size() < kMost && mem::get(m, fmg + uintptr_t(at) + name.size() * 2, c) && c;) name += c;
            return name;
        }
        [[nodiscard]] uint64_t ours(size_t i, int which) const noexcept { return uint64_t(uintptr_t(words()[i][size_t(which)].data()) - fmg); }
        // No text of the game there. One of ours may be left from a moment when it could not be taken away.
        [[nodiscard]] bool isFree(const mem::Memory& m, size_t i, int which) const {
            const auto s = slot(kFree[i].text + which);
            uint64_t at{};
            return s && mem::get(m, s, at) && (!at || at == ours(i, which));
        }
        [[nodiscard]] bool put(const mem::Memory& m, size_t i, int which) const { return mem::put(m, slot(kFree[i].text + which), words()[i][size_t(which)][0] ? ours(i, which) : uint64_t{}); }
    };
    // As they were: the row first, so that nothing points to a text that goes.
    static void restore(const mem::Memory& m, const Table& t, size_t i) {
        Row is{};
        if (const auto row = rowOf(m, kFree[i].row); row && mem::get(m, row, is) && is.text == kFree[i].text) (void)mem::put(m, row, Row{kFree[i].row, 0});
        for (const int which : {0, 1}) {
            uint64_t at{};
            if (const auto s = t.slot(kFree[i].text + which); s && mem::get(m, s, at) && at == t.ours(i, which)) (void)mem::put(m, s, uint64_t{});
        }
    }
};
}  // namespace ac6::coopfoes
