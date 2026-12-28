#pragma once
// Every hit in the running game goes through one entry of a vtable: the 7th of the part that takes it (0x143816528 of an AC,
// 0x143815E00 of any other enemy), with the AC or enemy that shot and the hit itself. The entries are changed (as in
// ac6_arms_hook.hpp), no code: before and behind the game's own work this looks at the AP, the shield and the strain of who
// was hit, so each hit is counted by itself and with its shooter. Nothing else can tell: the game notes only who has brought
// one down (+0x310), and of the strain what goes after 1.5 s and what comes is often the same amount in the same frame.
// The part of a boss hands the hit on to the boss's own (0x14086FA60), through the entry again: counted for that one there.
//
// The same place makes the hits of a boss stronger that there is only one of for a squad (kAloneScale, coop_foes_boss.hpp):
// the hit has a factor of its own for the AP (+0x220, 1 unless somebody changes it), which the game multiplies in once at the
// end (0x14087686C). The strain is worked out without it. It is raised for hits on the own AC only, and put back afterwards.
// In the same way a friend's AC here adds next to nothing to the strain of an enemy (+0x214, 0x1409A94A1): the gauge is
// looked at in the same call (0x1409A9786), so what is given back later would be too late.
#include "coop_foes_boss.hpp"
#include "coop_foes_shield.hpp"
#include "coop_foes_strain.hpp"
#include "coop_hit_entry.hpp"
#include <windows.h>
#include <atomic>

namespace ac6::coopfoes {
namespace rva { constexpr uint32_t HitEntry = 0x3816560, HitTake = 0x8889C0, HitEntryFoe = 0x3815E38, HitTakeFoe = 0x86FA60; }
namespace off { constexpr uint32_t Hit_Quick = 0x38, Hit_Lasting = 0x3C, Hit_StrainFactor = 0x214, Hit_ApFactor = 0x220; }  // int, int, float, float

// By whatever thread the game works on; taken once per update by FoeLink.
class HitWatch {
public:
    struct Done { SharedStrain::Added strain; int32_t ap{}; float shield{}; };  // what it has taken off or added
    struct Hit : Done { uint64_t of{}, by{}; };                // handles
    static constexpr size_t kMost = 1024;                      // nobody takes them: a map without a squad
    void add(const Hit& h) {
        const std::scoped_lock hold(lock);
        if (hits.size() >= kMost) hits.clear();
        auto& s = hits[{h.of, h.by}];
        s.strain.quick += h.strain.quick;
        s.strain.lasting += h.strain.lasting;
        s.ap += h.ap;
        s.shield += h.shield;
    }
    [[nodiscard]] std::vector<Hit> take() {
        const std::scoped_lock hold(lock);
        std::vector<Hit> out;
        for (const auto& [who, s] : hits) out.push_back({s, who.first, who.second});
        hits.clear();
        return out;
    }
    // The friends' ACs on this PC, by their handles.
    void friendsAre(std::span<const uint64_t> all) { const std::scoped_lock hold(lock); friends.assign(all.begin(), all.end()); }
    [[nodiscard]] bool isFriend(uint64_t handle) const { const std::scoped_lock hold(lock); return std::find(friends.begin(), friends.end(), handle) != friends.end(); }
    // The enemies that take next to no strain now (guardMs), by their handles. All of them, with every update of FoeLink.
    void guard(std::vector<uint64_t> all) { const std::scoped_lock hold(lock); guarded = std::move(all); anyGuarded = !guarded.empty(); }
    [[nodiscard]] bool guards(uint64_t handle) const {
        if (!anyGuarded) return false;
        const std::scoped_lock hold(lock);
        return std::find(guarded.begin(), guarded.end(), handle) != guarded.end();
    }
    // Between the two looks at a hit. What somebody writes to the AP, a shield or the strain meanwhile would be taken for a
    // part of the hit: FoeLink waits for its next update then. Nobody waits here: the game may work on hits on many threads.
    struct Look {
        HitWatch& w;
        explicit Look(HitWatch& watch) noexcept : w(watch) { ++w.looks; }
        ~Look() { --w.looks; }
        Look(const Look&) = delete;
        Look& operator=(const Look&) = delete;
    };
    [[nodiscard]] bool looking() const noexcept { return looks > 0; }
private:
    mutable std::mutex lock;
    std::atomic<int> looks{};
    std::map<std::pair<uint64_t, uint64_t>, Done> hits;
    std::vector<uint64_t> friends, guarded;
    std::atomic<bool> anyGuarded{};
};
inline HitWatch& hitWatch() { static HitWatch w; return w; }

// Whose hits take more AP off the own pilot now.
class HitStrength {
public:
    // `everybody`: the squad has chosen "only stronger", so it is every enemy that is made so (everyScale). `added`: else, those that
    // there may be more of.
    void set(float factor, std::vector<int32_t> bosses, bool everybody = false, float added = 1.f) {
        const bool on = factor > 1.f && factor <= 3.f;
        const std::scoped_lock hold(lock);
        all = on ? std::move(bosses) : std::vector<int32_t>{};
        each = on && everybody;
        much = factor;
        more = !everybody && added > 1.f && added <= 3.f ? added : 1.f;
        any = each || more > 1.f || !all.empty();
    }
    [[nodiscard]] float of(const mem::Memory& m, uintptr_t by) const {
        if (!any || !by) return 1.f;
        const auto k = kindOf(m, by);
        {
            const std::scoped_lock hold(lock);
            if (k && std::any_of(all.begin(), all.end(), [&](int32_t boss) { return belongsTo(*k, boss); })) return much;
        }
        const bool every = each;
        const float its = more;
        if (!every && its <= 1.f) return 1.f;
        const auto f = read(m, by);                            // not of a point that a boss shoots from: that has no body
        if (!f || !hostile(f->team)) return 1.f;
        return every ? isForAll(f->kind) ? much.load() : 1.f : isAdded(f->kind) ? its : 1.f;
    }
    [[nodiscard]] bool wanted() const noexcept { return any; }
    std::atomic<unsigned> count{};                             // hits that were made stronger
private:
    mutable std::mutex lock;
    std::vector<int32_t> all;
    std::atomic<float> much{1.f}, more{1.f};
    std::atomic<bool> any{}, each{};
};
inline HitStrength& hitStrength() { static HitStrength s; return s; }
// One hit on the own AC, around the game's own work `take`.
template<class Take>
inline auto strengthenHit(const mem::Memory& m, HitStrength& strength, uintptr_t part, uintptr_t by, uintptr_t hit, const Take& take) {
    uintptr_t chr{};
    float was{};
    const auto more = mem::get(m, part + 8, chr) && chr && chr == mem::localPlayer(m) ? strength.of(m, by) : 1.f;
    const bool on = more > 1.f && mem::get(m, hit + off::Hit_ApFactor, was) && std::isfinite(was) && was > 0 && was < 100 && mem::put(m, hit + off::Hit_ApFactor, was * more);
    const auto result = take();
    if (on) { (void)mem::put(m, hit + off::Hit_ApFactor, was); ++strength.count; }
    return result;
}

// One hit of a friend's AC here on somebody else, around the game's own work `take`. Not to nothing at all: a hit that adds
// nothing has no reaction, whatever the gauge is (0x1409A96BB), and the gauge may be full by what the friends have told.
// The same for every hit, whoever it is of, on an enemy that has just got up from a stagger (guardMs). The AP goes on as ever.
inline constexpr float kSoftened = 3.f;
template<class Take>
inline auto softenHit(const mem::Memory& m, const HitWatch& watch, uintptr_t part, uintptr_t by, uintptr_t hit, const Take& take) {
    uintptr_t chr{};
    int32_t quick{}, lasting{};
    float was{};
    const bool other = mem::get(m, part + 8, chr) && chr && chr != mem::localPlayer(m);
    const bool soft = other && ((by && watch.isFriend(mem::getOr(m, by + off::Chr_Handle, mem::kNoHandle))) || watch.guards(mem::getOr(m, chr + off::Chr_Handle, mem::kNoHandle)));
    const bool known = soft && mem::get(m, hit + off::Hit_Quick, quick) && mem::get(m, hit + off::Hit_Lasting, lasting) &&
                       mem::get(m, hit + off::Hit_StrainFactor, was) && std::isfinite(was) && was > 0 && was < 100;
    const auto most = float(std::max(quick, lasting));
    // One that a part of a boss hands on is softened already.
    const bool on = known && most * was > kSoftened + .5f && mem::put(m, hit + off::Hit_StrainFactor, kSoftened / most);
    const auto result = take();
    if (on) (void)mem::put(m, hit + off::Hit_StrainFactor, was);
    return result;
}

// One hit, around the game's own work `take`. Who staggers already is not strained: that is not counted either.
template<class Take>
inline auto countHit(const mem::Memory& m, HitWatch& watch, uintptr_t part, uintptr_t by, const Take& take) {
    struct Oldest { int32_t amount{}; uint64_t n{}; };
    const auto oldest = [&] {                                  // the 33rd hit in 1.5 s pushes the oldest one out
        Oldest o;
        uint64_t from{}, to{};
        const auto sum = part + off::Strain_Of[0];
        if (mem::get(m, sum + off::Sum_List, from) && mem::get(m, sum + off::Sum_ListEnd, to) && to > from) {
            o.n = (to - from) / 8;
            if (o.n >= 32) (void)mem::get(m, uintptr_t(from), o.amount);
        }
        return o;
    }();
    uintptr_t chr{};
    uint64_t of{};
    if (!mem::get(m, part + 8, chr) || !chr || chr == mem::localPlayer(m) || !mem::get(m, chr + off::Chr_Handle, of)) return take();
    const HitWatch::Look looks(watch);
    const auto left = [&] { int32_t ap{}; const auto d = data(m, chr); return d && mem::get(m, d + off::Data_Ap, ap) ? std::max(ap, 0) : 0; };
    const auto guard = [&] { const auto s = shieldOf(m, chr); return s && !s->broken ? std::max(s->now, 0.f) : 0.f; };
    const auto before = strainAt(m, part);
    const auto ap = left();
    const auto shield = guard();
    const auto result = take();
    HitWatch::Hit hit{{{}, std::max(0, ap - left()), std::max(0.f, shield - guard())}, of, by ? mem::getOr(m, by + off::Chr_Handle, mem::kNoHandle) : mem::kNoHandle};
    int32_t quick{};
    float lasting{};
    const auto sum = part + off::Strain_Of[0];
    if (before && !before->down && mem::get(m, sum + off::Sum_Quick, quick) && mem::get(m, sum + off::Sum_Lasting, lasting) && std::isfinite(lasting))
        hit.strain = {std::max(0, quick - before->quick + (oldest.n >= 32 ? oldest.amount : 0)), int32_t(std::lround(std::max(0.f, lasting - before->lasting)))};
    if (hit.ap || hit.shield > 0 || hit.strain.quick || hit.strain.lasting) watch.add(hit);
    return result;
}

namespace detail {
using TakeHit = uint64_t (*)(uintptr_t part, uintptr_t by, uintptr_t hit);
inline std::array<std::atomic<TakeHit>, 2> takeHit{};          // of an AC, of every other enemy
inline std::atomic<bool> hitsWanted{};
// The game is above us: nothing is thrown through it, and its own work is done exactly once.
template<size_t Which> inline uint64_t hitTaken(uintptr_t part, uintptr_t by, uintptr_t hit) noexcept {
    // The own AC lies there shut down (coop_squad_down.hpp): sparks, and nothing else comes of it.
    if constexpr (Which == 0) if (const auto spared = hitSpared.load(std::memory_order_acquire); spared && spared(part, by, hit)) return 0;
    const auto real = takeHit[Which].load(std::memory_order_acquire);
    const bool counts = hitsWanted.load(std::memory_order_relaxed);
    if (!counts && !hitStrength().wanted()) return real(part, by, hit);
    bool done = false;
    uint64_t result = 0;
    try {
        const auto& m = mem::process();
        const auto game = [&] { done = true; return result = real(part, by, hit); };
        const auto strong = [&] { return strengthenHit(m, hitStrength(), part, by, hit, game); };
        if (counts) (void)countHit(m, hitWatch(), part, by, [&] { return softenHit(m, hitWatch(), part, by, hit, strong); }); else (void)strong();
    } catch (...) {
        if (!done) result = real(part, by, hit);
    }
    return result;
}
}  // namespace detail
// Once, when it is first needed. False: another version of the game, or somebody else has an entry: then only the own hits
// of each PC fill the strain, a boss hits as hard as for one pilot, and whose hits they were is not known (SharedDamage::By).
inline bool installHits() noexcept {
    static const bool on = [] {
        const auto& m = mem::process();
        struct Entry { uint32_t slot; mem::Signature code; detail::TakeHit ours; };
        const std::array<Entry, 2> entries{{
            {rva::HitEntry, {rva::HitTake, 16, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x41}}, &detail::hitTaken<0>},
            {rva::HitEntryFoe, {rva::HitTakeFoe, 16, {0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0xAC, 0x24}}, &detail::hitTaken<1>}}};
        if (!mem::supported(m)) return false;
        for (const auto& e : entries) {                        // both or none
            uintptr_t is{};
            if (!mem::matches(m, e.code) || !mem::get(m, m.base() + e.slot, is) || is != m.base() + e.code.rva) return false;
        }
        for (size_t i = 0; i < entries.size(); ++i) detail::takeHit[i].store(reinterpret_cast<detail::TakeHit>(m.base() + entries[i].code.rva), std::memory_order_release);
        ourHitEntry = reinterpret_cast<uint64_t>(entries[0].ours);
        const auto change = [&](size_t i, bool ours) {
            const auto slot = m.base() + entries[i].slot;
            DWORD old{}, ignored{};
            if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(slot), PAGE_READWRITE, &old)) return false;
            InterlockedExchangePointer(reinterpret_cast<void**>(slot), reinterpret_cast<void*>((ours ? entries[i].ours : detail::takeHit[i].load())));
            VirtualProtect(reinterpret_cast<void*>(slot), sizeof(slot), old, &ignored);
            return true;
        };
        if (!change(0, true)) return false;
        if (!change(1, true)) { (void)change(0, false); return false; }
        return true;
    }();
    return on;
}
// The hits are counted only while there is a squad. False: they cannot be.
inline bool watchHits(bool wanted) noexcept {
    const bool on = wanted && installHits();
    detail::hitsWanted = on;
    return on || !wanted;
}
// For FoeLink::Frame: the watch while it is on.
[[nodiscard]] inline HitWatch* seenHits() noexcept { return detail::hitsWanted ? &hitWatch() : nullptr; }
}  // namespace ac6::coopfoes
