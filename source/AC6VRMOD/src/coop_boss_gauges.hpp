#pragma once
// A gauge of its own for every boss of a squad. The HUD has places for three bosses, each with name, AP and stagger:
// CSFeMan +0x3A30, 0x20 apart, the number of the name at +0 and the handle of the enemy at +8, both all ones when the
// place is free. The script writes them (2003[11], 0x140B010B0) and closes all three at once (0x140CF1570); the game
// draws whatever stands in them (0x140CF9F60). So a copy gets a free place, with the name of the mission's own boss and a 2 or 3 behind it
// (coop_boss_names.hpp), and has it as long as that one's gauge is there. A place the mission has written since is the mission's again.
#include "coop_boss_names.hpp"
#include "coop_foes_native.hpp"
#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>

namespace ac6::coopfoes {
namespace gauge {
constexpr uint32_t FeMan = 0x4E15708;                          // CSFeMan*
constexpr uint32_t Places = 0x3A30, Step = 0x20, Handle = 0x08, Damage = 0x10, DamageTime = 0x18;
constexpr size_t kPlaces = 3;
struct Place {
    int32_t name{-1};
    uint64_t handle{mem::kNoHandle};
    [[nodiscard]] bool free() const noexcept { return name == -1 && handle == mem::kNoHandle; }
    bool operator==(const Place&) const = default;
};
using All = std::array<Place, kPlaces>;
[[nodiscard]] inline uintptr_t at(const mem::Memory& m, size_t i) noexcept {
    const auto fe = mem::ptr(m, m.base() + FeMan);
    return fe ? fe + Places + i * Step : 0;
}
[[nodiscard]] inline std::optional<All> read(const mem::Memory& m) noexcept {
    All all;
    for (size_t i = 0; i < kPlaces; ++i) {
        const auto p = at(m, i);
        if (!p || !mem::get(m, p, all[i].name) || !mem::get(m, p + Handle, all[i].handle)) return {};
    }
    return all;
}
[[nodiscard]] inline const Place* find(const All& all, uint64_t handle) noexcept {
    for (const auto& p : all) if (p.handle == handle && !p.free()) return &p;
    return nullptr;
}
// Has the mission shown this one as a boss? Where the places cannot be read nobody waits for them.
[[nodiscard]] inline bool shown(const mem::Memory& m, uint64_t handle) noexcept {
    const auto all = read(m);
    return !all || find(*all, handle);
}
}  // namespace gauge

class BossGauges {
public:
    static constexpr uint64_t kEmptyMs = 1500;                 // an empty gauge stays this long, to be seen
    static constexpr uint64_t kWishMs = 800, kStayMs = 4000;   // locked on to so long before it takes a place; shown at least so long
    // Every frame, on the game's thread. `target`: whom the pilot has locked on to; it gets a place before the others. With
    // more bosses than places it takes the place of another copy, but not in a hurry: a gauge has to stay to be read.
    void step(const mem::Memory& m, std::span<const Reinforcements::Replica> copies, uint64_t now, uint64_t target = mem::kNoHandle) {
        auto all = gauge::read(m);
        if (!all) return;
        std::erase_if(ours, [&](const Ours& o) {
            if ((*all)[o.place] == o.what) return false;
            BossNames::back(m, o.what.name);
            return true;
        });
        std::array<bool, gauge::kPlaces> mine{};
        for (const auto& o : ours) mine[o.place] = true;
        std::erase_if(ours, [&](Ours& o) {
            const auto f = o.chr ? coopfoes::read(m, o.chr) : std::nullopt;
            const bool here = f && f->handle == o.what.handle, stands = here && f->ap > 0;
            if (stands) o.empty = 0;
            else if (!o.empty) o.empty = now;
            bool twice = false;                                // the mission has shown it again itself
            for (size_t i = 0; i < gauge::kPlaces; ++i) twice |= !mine[i] && (*all)[i].handle == o.what.handle;
            const bool alone = o.what.handle != o.original && !gauge::find(*all, o.original);
            if (!twice && !alone && here && (stands || now - o.empty < kEmptyMs)) return false;
            if (!put(m, o.place, {})) return false;
            BossNames::back(m, o.what.name);
            (*all)[o.place] = {};
            return true;
        });
        std::vector<const Reinforcements::Replica*> out;       // the ones without a gauge
        for (const auto& c : copies) {
            const auto f = c.chr ? coopfoes::read(m, c.chr) : std::nullopt;
            if (f && f->handle == c.handle && f->ap > 0 && f->active && gauge::find(*all, c.original) && !gauge::find(*all, c.handle)) out.push_back(&c);
        }
        const bool wished = std::any_of(out.begin(), out.end(), [&](const auto* c) { return c->handle == target; });
        if (!wished || wish != target) { wish = wished ? target : mem::kNoHandle; asked = now; }
        std::stable_partition(out.begin(), out.end(), [&](const auto* c) { return c->handle == target; });
        for (const auto* c : out) {
            size_t i = 0;
            int32_t before = -1;                               // the name of the one that makes room: back when it is no longer shown
            while (i < gauge::kPlaces && !(*all)[i].free()) ++i;
            if (i == gauge::kPlaces && c->handle == target && now - asked >= kWishMs) {
                const auto o = std::find_if(ours.rbegin(), ours.rend(), [&](const Ours& x) { return x.what.handle != x.original && now - x.since >= kStayMs; });
                if (o == ours.rend()) break;
                i = o->place;
                before = o->what.name;
                ours.erase(std::next(o).base());
            }
            if (i == gauge::kPlaces) break;
            // The same on every PC: 2 for the first copy. If one of a form before still has it, the lowest that is free.
            const auto used = [&](unsigned n) { return std::any_of(ours.begin(), ours.end(), [&](const Ours& o) { return o.original == c->original && o.number == n; }); };
            unsigned number = c->place ? c->place + 1 : 2;
            if (used(number)) for (number = 2; used(number);) ++number;
            const gauge::Place p{BossNames::give(m, gauge::find(*all, c->original)->name, number), c->handle};
            const bool there = put(m, i, p);
            BossNames::back(m, before);
            if (!there) { BossNames::back(m, p.name); break; }
            (*all)[i] = p;
            ours.push_back({i, p, c->original, c->chr, 0, now, number});
        }
    }
    // The mission's own boss goes on in the place of a copy (Bosses::takeOver), and the copy falls in its place: their
    // gauges change, too, so that the one that has run empty is the one that goes.
    void change(const mem::Memory& m, uint64_t original, uintptr_t chr, uint64_t copy) {
        const auto all = gauge::read(m);
        const auto o = std::find_if(ours.begin(), ours.end(), [&](const Ours& x) { return x.what.handle == copy; });
        if (!all || o == ours.end() || (*all)[o->place] != o->what) return;
        size_t i = 0;
        while (i < gauge::kPlaces && (*all)[i].handle != original) ++i;
        if (i == gauge::kPlaces) return;
        const auto body = o->chr;
        unsigned number = 1;
        for (const auto& x : ours) if (x.place == i) number = x.number;
        const gauge::Place first{(*all)[i].name, copy}, second{o->what.name, original};
        if (!put(m, i, first) || !put(m, o->place, second)) return;
        std::erase_if(ours, [&](const Ours& x) { return x.place == i; });
        const auto p = std::find_if(ours.begin(), ours.end(), [&](const Ours& x) { return x.what.handle == copy; });
        const auto since = p->since;
        *p = {p->place, second, original, chr, 0, since, p->number};
        ours.push_back({i, first, original, body, 0, since, number});
    }
    // The map is gone.
    void forget(const mem::Memory& m) {
        const auto all = gauge::read(m);
        for (const auto& o : ours) {
            if (all && (*all)[o.place] == o.what) (void)put(m, o.place, {});
            BossNames::back(m, o.what.name);
        }
        ours.clear();
    }
    [[nodiscard]] unsigned shown() const noexcept { return unsigned(ours.size()); }
private:
    struct Ours {
        size_t place{};
        gauge::Place what;
        uint64_t original{};
        uintptr_t chr{};
        uint64_t empty{}, since{};                             // since when it is empty; when it was given
        unsigned number{};                                     // 2 for "NAME 2", 1 for the name alone
    };
    std::vector<Ours> ours;
    uint64_t wish{mem::kNoHandle}, asked{};
    // The handle last when it is shown and first when it goes: a handle is never there without its name.
    static bool put(const mem::Memory& m, size_t i, const gauge::Place& p) noexcept {
        const auto at = gauge::at(m, i);
        return at && mem::put(m, at + gauge::Handle, mem::kNoHandle) && mem::put(m, at + gauge::Damage, uint64_t{}) &&
               mem::put(m, at + gauge::DamageTime, uint32_t{}) && mem::put(m, at, p.name) && (p.free() || mem::put(m, at + gauge::Handle, p.handle));
    }
};
}  // namespace ac6::coopfoes
