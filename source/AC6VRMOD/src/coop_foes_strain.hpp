#pragma once
// The strain (ACS) of an enemy: a gauge for every pilot, and one stagger for all. The enemy of each PC has its own strain
// anyway, which is that pilot's. The own hits fill it as in a sortie of one, those of a friend by a quarter of what they do
// (friendPart). It is as large as for one pilot: whoever falls or leaves takes nothing away from the others.
//
// How the game does it (1.09.0.0, read in its code; docs/coop_game_link.md chapter 5): a hit adds a part that is gone after
// 1.5 s, all at once, and a lasting part that goes down slowly while there is nothing of the first kind. Only a hit
// looks whether the sum has come to the limit; then the enemy staggers, and afterwards the strain is 0.
//
//   SharedStrain  pure. What each pilot's own hits have added, as sums, over the same SharedDamage as the AP: a packet
//                 that comes twice, late or not at all changes nothing in the end. A friend's AC here adds next to nothing
//                 (softenHit), and that is given back; the friend's own PC tells of it. What nobody of the squad does stays
//                 as each PC has it. Staggered for one is staggered for all, once: the others begin it by the game's own
//                 reaction (coop_foes_reaction.hpp), or fill the strain up, and the next hit does it.
//                 Afterwards the strain of all is 0, also where nothing came. What has been added up while a friend was not
//                 heard, or not yet in this try, is no hit of now: it fills no gauge and begins nothing.
//   StrainWork    writes it for one enemy. Only the sums, which are plain numbers. The game's list of the hits of the last
//                 1.5 s is only read: what is added here has its own ends, and the sum is always made anew from both.
//
// Both are used by FoeLink, under its lock.
#include "coop_strain_part.hpp"
#include "coop_foes_shared.hpp"
#include "coop_numbers.hpp"
#include <cmath>
#include <map>
#include <set>

namespace ac6::coopfoes {
namespace off {
constexpr std::array<uint32_t, 2> Strain_Of{0xC8, 0x140};      // two of the same form; a hit goes into both
constexpr uint32_t Part_Effect = 0xB0;                         // Effect, below
constexpr uint32_t Sum_List = 0x08, Sum_ListEnd = 0x10;        // { int amount; float seconds left }, at most 32
constexpr uint32_t Sum_Quick = 0x60, Sum_Lasting = 0x64, Sum_All = 0x68, Sum_Rest = 0x70;  // int, float, int; float s: takes nothing yet
}
struct Strain {
    uintptr_t part{};
    int32_t quick{};
    float lasting{};
    bool down{};                                               // staggers, or has just done so: takes nothing
};
// What an effect has done to its AP last (0x14086B370, the same part): the AP before, and how much is gone since. Below 0 it
// has got AP: a repair kit. Hits, and what a script or somebody else writes, are not noted there.
struct Effect { int32_t before{}, gone{}; bool operator==(const Effect&) const = default; };
[[nodiscard]] inline std::optional<Effect> effectOn(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto part = mem::module(m, chr, off::Mod_Strain);
    Effect e;
    return isStrain(m, part) && mem::get(m, part + off::Part_Effect, e) ? std::optional(e) : std::nullopt;
}
[[nodiscard]] inline std::optional<Strain> strainAt(const mem::Memory& m, uintptr_t part) noexcept {
    Strain s{part};
    uint8_t down{};
    float rest{};
    const auto sum = part + off::Strain_Of[0];
    if (!isStrain(m, part) || !mem::get(m, part + off::Strain_Down, down) ||
        !mem::get(m, sum + off::Sum_Quick, s.quick) || !mem::get(m, sum + off::Sum_Lasting, s.lasting) || !mem::get(m, sum + off::Sum_Rest, rest) ||
        !std::isfinite(s.lasting) || !std::isfinite(rest)) return {};
    s.down = down || rest > 0;
    return s;
}
[[nodiscard]] inline std::optional<Strain> strainOf(const mem::Memory& m, uintptr_t chr) noexcept { return strainAt(m, mem::module(m, chr, off::Mod_Strain)); }

// An enemy that is up again after a stagger takes next to no strain for so long, by how many pilots can fight, 1 to 4: ms. Every
// gauge is empty then, but with a gauge for each pilot a squad could knock it down by turns, again and again (the user, 12-26).
// One pilot: as the game has it. The numbers are in coop_numbers.hpp. The hits do it (softenHit), FoeLink says for whom.
[[nodiscard]] inline uint64_t guardMs(unsigned able) noexcept { return uint64_t(std::lround(coopnumbers::of(coopnumbers::table.guardSeconds, able, 0.f) * 1000.f)); }
// What the hit of a friend adds to the own gauge: so much of what it does to the friend's. An event (the Ice Worm) is the same for
// any number of pilots, that of two: ask with Trial::pilotsIn().
[[nodiscard]] inline double friendPart(unsigned able) noexcept { return double(coopnumbers::of(coopnumbers::table.friendPercent, std::max(able, 2u), 0.f)) / 100.; }

class SharedStrain {
public:
    using Pilot = SharedDamage::Pilot;
    using By = SharedDamage::By;
    struct Added { int32_t quick{}, lasting{}; };
    // To add here, or to take back. fill: staggered at a friend's; begins: since now; wipe: it was not to be had here.
    struct More : Added { bool fill{}, begins{}, wipe{}; };
    static constexpr uint8_t kPacket = 0x58, kForm = 2;
    static constexpr uint64_t kGap = 1500;                     // ms without a word of a friend: what it did meanwhile is over
    static constexpr uint64_t kSettle = 600;                   // ms after the first word: a sum of many enemies comes in two packets
    static constexpr uint64_t kTenth = 100;                    // ms: how long ago the last stagger was, in the packets
    static constexpr uint64_t kWait = 3000;                    // ms to wait for the hit that does it here, too

    void begin(int32_t mission, uint32_t load, uint64_t now) {
        foes.clear();
        heard.clear();
        begun = now;
        fell = 0;
        for (auto* s : {&quick, &lasting, &downs}) s->begin(mission, load, now);
    }
    void friends(double part) noexcept { share = part; }       // from now on (friendPart)
    // One enemy in one update. `by`: what was added here since the last one, by whom (as By). `down`: it staggers.
    [[nodiscard]] More step(const Key& k, const std::array<Added, 3>& by, bool down, uint64_t now) {
        for (auto* s : {&quick, &lasting, &downs}) s->look(now);
        auto& f = foes[k];
        const bool first = !f.seen, here = now - std::min(now, f.seen) <= kGap;
        f.seen = std::max<uint64_t>(now, 1);
        // Fresh: what is new in a sum has just happened. Else it is long ago.
        const auto isFresh = [&](const Sums& s, uint32_t& epoch) { return std::exchange(epoch, s.epoch) == s.epoch && here && now >= s.quiet; };
        More out;
        const auto count = [&](Sums& of, uint32_t& epoch, int32_t& left, double& part, int32_t Added::*what) {
            auto& sums = of.all;
            const bool fresh = isFresh(of, epoch);
            if (first) left = sums.step(k, left, By::Other, now).value_or(left);  // from now on it is known
            const auto n = [&](By who) { return down ? 0 : std::clamp(by[size_t(who)].*what, 0, 100000); };
            left = std::max(1, left - n(By::Own));
            if (const auto want = sums.step(k, left, By::Own, now)) {
                if (fresh && !down) part += double(left - *want) * share;
                left = *want;
            }
            if (down) part = 0;
            const auto whole = int32_t(part);                  // the rest of a point waits for the next hit
            part -= whole;
            return whole - n(By::Friend);
        };
        out.quick = count(quick, f.epochs[0], f.quick, f.quickPart, &Added::quick);
        out.lasting = count(lasting, f.epochs[1], f.lasting, f.lastingPart, &Added::lasting);
        // A stagger is a shield that breaks: how often, and whoever has missed one breaks with it.
        if (f.asked && (down || now - f.asked > kWait)) { f.asked = 0; out.wipe = !down; }
        const int32_t up = down || f.asked ? 0 : 1;
        const bool fresh = isFresh(downs, f.epochs[2]);
        const auto times = downs.all.broken(k);
        if (const auto want = downs.all.step(k, up, By::Other, now); up && want && *want <= 0 && fresh) { f.asked = now; out.begins = true; }
        if (downs.all.broken(k) > times && (!up || out.begins)) fell = now;  // the friends' news of it is told on, too
        out.fill = f.asked != 0;
        return out;
    }
    [[nodiscard]] std::vector<std::vector<uint8_t>> packets(uint64_t now) {
        std::vector<std::vector<uint8_t>> out;
        for (auto* s : {&quick, &lasting, &downs}) if (auto p = s->all.packet(now)) {
            const auto ago = fell ? std::min<uint64_t>((now - std::min(now, fell)) / kTenth, 255) : 255;
            p->insert(p->begin(), {kPacket, kForm, uint8_t(ago)});
            out.push_back(std::move(*p));
        }
        return out;
    }
    bool hear(Pilot id, std::span<const uint8_t> bytes, uint64_t now) {
        if (bytes.size() < 4 || bytes[0] != kPacket || bytes[1] != kForm) return false;
        const auto in = bytes.subspan(3);
        auto* s = in[0] == kQuick ? &quick : in[0] == kLasting ? &lasting : in[0] == shared::kShield ? &downs : nullptr;
        // A stagger says itself how old it is: one from before the friend was heard (again) is over.
        const auto h = heard.find(id);
        const bool again = h == heard.end() || now - std::min(now, h->second.last) > kGap;
        const auto since = again ? now : h->second.since, ago = bytes[2] * kTenth;
        if (!s || !s->all.hear(id, in, now, ago > kGap || now - std::min(now, ago) < since)) return false;
        // Nobody sends before its first hit. A friend who has been at it for longer is heard as soon as we are here, so the
        // first word after some quiet is of a hit just now.
        if (again && (h != heard.end() || now - std::min(now, begun) < 2 * kGap)) { quick.old.insert(id); lasting.old.insert(id); }
        if (s->old.erase(id)) s->settle(now);
        heard[id] = {now, since};
        return true;
    }
    void forget(Pilot id) {
        for (auto* s : {&quick, &lasting, &downs}) { s->all.forget(id); s->old.erase(id); }
        heard.erase(id);
    }
    [[nodiscard]] unsigned staggers(const Key& k) const { return downs.all.broken(k); }
private:
    static constexpr uint8_t kQuick = 1, kLasting = 2;         // inside of the packet
    static constexpr int32_t kFull = shared::kMostAp;          // the sums run as an AP that only goes down
    // One of the three sums: each comes in packets of its own, so for each it is known by itself what is old.
    struct Sums {
        SharedDamage all;
        std::set<Pilot> old;                                   // whose next word is of long ago
        uint32_t epoch{1};
        unsigned open{};                                       // friends who are still in the try before
        uint64_t quiet{};
        explicit Sums(uint8_t kind, bool times = false) : all(kind, times) {}
        void begin(int32_t mission, uint32_t load, uint64_t now) { all.begin(mission, load, now); old.clear(); open = 0; quiet = 0; }
        void settle(uint64_t now) noexcept { ++epoch; quiet = now + kSettle; }
        // A friend is in this try now, or was here all the time: all that it has done counts at once.
        void look(uint64_t now) { const auto n = all.waiting(now); if (n < open) settle(now); open = n; }
    };
    struct Foe { int32_t quick{kFull}, lasting{kFull}; std::array<uint32_t, 3> epochs{}; uint64_t asked{}, seen{}; double quickPart{}, lastingPart{}; };
    Sums quick{kQuick}, lasting{kLasting}, downs{shared::kShield, true};
    std::map<Key, Foe> foes;
    struct Heard { uint64_t last{}, since{}; };                // since: without a gap
    std::map<Pilot, Heard> heard;
    double share{friendPart(2)};
    uint64_t begun{}, fell{};                                  // since when; the last stagger here, or at a friend's that began one here
};

class StrainWork {
public:
    static constexpr uint64_t kQuickMs = 1500;                 // GAME_SYSTEM_PARAM_ST +0x198
    // False: refused. `limit`: where it staggers; 0: never, or not known.
    [[nodiscard]] bool step(const mem::Memory& m, const Foe& f, const Strain& s, const SharedStrain::More& more, int32_t limit, uint64_t now) {
        std::erase_if(mine, [&](const Part& p) { return now >= p.until; });
        if (s.down) { mine.clear(); wrote = false; return true; }  // the game clears it
        if (more.wipe) mine.clear();
        else if (more.quick) mine.push_back({more.quick, now + kQuickMs});
        if (mine.empty() && !more.lasting && !more.fill && !more.wipe && !wrote) return true;
        uint64_t handle{};
        if (!mem::get(m, f.chr + off::Chr_Handle, handle) || handle != f.handle || mem::module(m, f.chr, off::Mod_Strain) != s.part) return false;
        if (more.wipe) (void)forEach(m, s.part + off::Strain_Of[0], [&](int32_t amount, float left) {
            if (left > 0) mine.push_back({-amount, now + uint64_t(std::min(left, 10.f) * 1000.f)});
        });
        int64_t own = 0;
        for (const auto& p : mine) own += p.amount;
        wrote = !mine.empty() || more.fill;
        bool good = true;
        for (const auto of : off::Strain_Of) good &= put(m, s.part + of, own, more, limit);
        return good;
    }
private:
    struct Part { int32_t amount{}; uint64_t until{}; };
    std::vector<Part> mine;                                    // of the friends; below 0: given back
    bool wrote{};
    template<class Call> [[nodiscard]] static bool forEach(const mem::Memory& m, uintptr_t sum, const Call& call) {
        struct Hit { int32_t amount; float left; };
        std::array<Hit, 64> hits;
        uint64_t from{}, to{};
        if (!mem::get(m, sum + off::Sum_List, from) || !mem::get(m, sum + off::Sum_ListEnd, to) || to < from || (to - from) % sizeof(Hit) ||
            to - from > sizeof(hits)) return false;
        const auto n = size_t(to - from) / sizeof(Hit);
        if (n && !m.read(uintptr_t(from), hits.data(), size_t(to - from))) return false;
        for (size_t i = 0; i < n; ++i) call(hits[i].amount, hits[i].left);
        return true;
    }
    [[nodiscard]] static bool put(const mem::Memory& m, uintptr_t sum, int64_t own, const SharedStrain::More& more, int32_t limit) {
        float lasting{};
        if (!forEach(m, sum, [&](int32_t amount, float) { own += amount; }) || !mem::get(m, sum + off::Sum_Lasting, lasting) || !std::isfinite(lasting)) return false;
        lasting = more.wipe ? 0.f : std::clamp(lasting + float(more.lasting), 0.f, 1e6f);
        auto quick = int32_t(std::clamp<int64_t>(own, 0, 1'000'000));
        if (more.fill && limit > 0) quick = std::max(quick, limit - int32_t(lasting));
        return mem::put(m, sum + off::Sum_Quick, quick) && mem::put(m, sum + off::Sum_Lasting, lasting) &&
               mem::put(m, sum + off::Sum_All, quick + int32_t(lasting));
    }
};
}  // namespace ac6::coopfoes
