#pragma once
// Extra enemies and a higher durability for co-op, with the running game's own
// parts.
//
// The game has one object that creates characters on request
// (CSDebugChrCreator, [WorldChrMan+0xA658]). It is a small state machine that
// the game updates on its own thread. This header fills its fields and sets its
// next state; loading and creating are done by the game. No code is called or
// changed, only values of heap objects.
//
//  - One request at a time. Every field that is changed is put back when the
//    request is over.
//  - A request that does not finish ends in State::Failed and nothing is asked
//    again.
//  - Host only. Which enemies are doubled is decided by CoopMissionDifficulty.
//  - Addresses, evidence and the live runs: docs/coop_game_link.md, chapter 5.
#include "ac6_mem.hpp"
#include "coop_origin.hpp"
#include "coop_put_place.hpp"
#include "coop_foes_places.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

namespace ac6::coopfoes {
namespace rva {
    constexpr uint32_t CreatorVtable   = 0x38453C8;  // CSDebugChrCreator
    constexpr uint32_t EnemyVtable     = 0x3833BB8;  // EnemyIns: everything that is not an AC
    constexpr uint32_t DataVtable      = 0x38067B8;  // CSChrDataModule
    constexpr uint32_t ParamRepository = 0x4E27300;  // SoloParamRepository*
}
namespace off {
    // WorldChrMan
    // Characters are kept in sets. The set is part of a character's handle (setOf); the ones a mission has placed
    // are in the set of its map, and only what the creator below has made is in the set inside WorldChrMan.
    constexpr uint32_t WCM_Limits       = 0x6390;    // -> +0x190 int32: the table has so many sets more than kSets
    constexpr uint32_t WCM_CreatorSet   = 0x65E8;
    constexpr uint32_t WCM_Sets         = 0xA588;    // -> ChrSet*[]
    constexpr uint32_t Limits_MoreSets  = 0x190;
    constexpr uint32_t Set_Capacity     = 0x10;      // int32
    constexpr uint32_t Set_Places       = 0x18;      // -> {ChrIns*, state}[], empty places are 0
    constexpr uint32_t WCM_MadeBegin    = 0xA640;    // std::vector<ChrIns*> of what the creator has made.
    constexpr uint32_t WCM_MadeEnd      = 0xA648;    // A request first deletes as many of its last entries as it creates
    constexpr uint32_t WCM_Creator      = 0xA658;
    // creator
    constexpr uint32_t Cr_State         = 0x40;      // int32: 0 idle, 1 load, 2 wait and create, 3 count down, then request
    constexpr uint32_t Cr_Next          = 0x44;      // int32: the state of the next update
    constexpr uint32_t Cr_Position      = 0x100;     // float[4]
    constexpr uint32_t Cr_Think         = 0x140;     // int32, NpcThinkParam
    constexpr uint32_t Cr_Npc           = 0x144;     // int32, NpcParam
    constexpr uint32_t Cr_UsePosition   = 0x1B8;     // byte: 1 = Cr_Position as it is, 0 = in front of the player
    constexpr uint32_t Cr_Chara         = 0x1D4;     // int32, CharaInitParam of an AC, -1 = not an AC
    constexpr uint32_t Cr_Model         = 0x3B0;     // int32. State 3 adds 1 until chr/c%04d exists
    constexpr uint32_t Cr_Count         = 0x3B4;     // int32
    constexpr uint32_t Cr_Ring          = 0x3C4;     // float: radius of the circle several are placed on
    constexpr uint32_t Cr_Idle          = 0x3CC;     // byte
    constexpr uint32_t Cr_Repeat        = 0x3D8;     // byte: 0 = one request only
    constexpr uint32_t Cr_Timer         = 0x3E0;     // float, seconds left in state 3
    // characters
    constexpr uint32_t Chr_Handle       = 0x08;
    constexpr uint32_t Chr_NpcId        = 0x88;      // int32
    constexpr uint32_t Chr_Model        = 0x8C;      // int32
    constexpr uint32_t Chr_Side         = 0x90;      // int32, what it is: 0 the player, 5 an enemy, also when it helps the player
    constexpr uint32_t Chr_Team         = 0xA0;      // byte, whom it fights: Team
    constexpr uint32_t Chr_Place        = 0x10;      // -> its place in its set
    constexpr uint32_t Place_State      = 0x08;      // byte, 4 = loaded
    constexpr uint32_t Place_Flags      = 0x0A;      // byte, 1 = the mission's script has disabled it, 2 = waits for its model
    constexpr uint32_t Ctrl_Model       = 0xC8;
    constexpr uint32_t Model_Flags      = 0x18;      // uint32, 0x800 = hidden by the script
    constexpr uint32_t Model_Loaded     = 0x28;      // byte, bit 0
    constexpr uint32_t Enemy_NpcRecord  = 0x4718;    // -> {int32 id, int32, NpcParam row*}, one per character
    constexpr uint32_t Enemy_Think      = 0x4720;    // int32
    // An AC is another class; its +0x88 is 0 when a mission has placed it.
    constexpr uint32_t Ac_Ai            = 0x4710;    // only when the game drives it
    constexpr uint32_t Ai_Npc           = 0x394;     // int32
    constexpr uint32_t Ai_Think         = 0x398;     // int32
    constexpr uint32_t Ac_Chara         = 0x4B90;    // int32, CharaInitParam
    constexpr uint32_t Ac_NpcRecord     = 0x4788;    // as Enemy_NpcRecord
    constexpr uint32_t Ac_Gear          = 0x47E0;
    constexpr uint32_t Gear_Frame       = 0x13C;     // int32[4]: head, core, arms, legs (EquipParamProtector)
    constexpr uint32_t Ac_Pilot         = 0x4700;
    constexpr uint32_t Pilot_Id         = 0x08;      // int32
    constexpr uint32_t Pilot_Chara      = 0x168C;    // int32: a row of CharaInitParam. -1 when it is made (0x14048C223)
    // CSChrDataModule
    constexpr uint32_t Data_Ap          = 0x278;     // int32
    constexpr uint32_t Data_ApMax       = 0x27C;     // int32, made from Data_ApBase in every update
    constexpr uint32_t Data_ApBase      = 0x280;     // int32
    constexpr uint32_t Data_Chara       = 0x1B0;     // int32: the row of CharaInitParam that an AC was made with, or 0
    // parameter rows
    constexpr uint32_t Npc_Radius       = 0x018;     // float: how wide its body is to each side, m
    constexpr uint32_t Npc_StaggerRow   = 0x58C;     // int32: row of DamageLevelConvThresholdParam
    constexpr uint32_t Npc_StaggerBonus = 0x648;     // int32, added to that row's value
    constexpr uint32_t Stagger_Full     = 0x20;      // int32: the amount that staggers
    constexpr uint32_t Frame_Stability  = 0x1E8;     // int32
    constexpr uint32_t Frame_Instead    = 0x364;     // int32: another row that stands for this one, or -1
    constexpr uint32_t Common_Stability = 0xBC;      // int32
    constexpr uint32_t Chara_Ap         = 0x120;     // int32 of CharaInitParam: the most AP of an AC, or -1: what its parts give
}
inline constexpr uint32_t kStaggerParam = 0xB6;      // DamageLevelConvThresholdParam in the repository
inline constexpr uint32_t kFrameParam = 2, kCurveParam = 0x2B, kCommonParam = 0x69;
inline constexpr int32_t kStabilityCurve = 300;
inline constexpr uint32_t kPilotParam = 0x24;        // CharaInitParam
inline constexpr int32_t kFriendsRow = 10800000;     // of it: the AC of a friend here (coop_partner_native.hpp, kBody)
inline constexpr size_t kNpcRowSize = 1920;
inline constexpr int32_t kLastModel = 9999, kDummyModel = 9980;  // c9980 has no body: points the mission script uses
inline constexpr uint64_t kTimeoutMs = 10000;
inline constexpr uint32_t kSets = 0x106, kCreatorSet = 0x3B;
// Players, one that stays empty, ghosts, the creator's, one more (0x140982600). The maps begin right behind them (0x14097F580).
inline constexpr uint32_t kFirstSpecialSet = 0x38, kLastSpecialSet = 0x3C;

// The names are the game's own. Enemies of the player are Enemy1 to Berserker.
enum class Team : uint8_t { None, Host, Guest, Support1, Support2, Enemy1, Enemy2, ThirdPower, Berserker };
[[nodiscard]] constexpr bool hostile(Team t) noexcept { return t >= Team::Enemy1 && t <= Team::Berserker; }
// Whom it fights, changed as the game does it (0x140745B40): with a mark that says so.
namespace off { constexpr uint32_t Chr_Changed = 0x367; }      // byte, bit 6
inline bool sideWith(const mem::Memory& m, uintptr_t chr, Team team) noexcept {
    Team is{};
    uint8_t marks{};
    if (!mem::get(m, chr + off::Chr_Team, is) || !mem::get(m, chr + off::Chr_Changed, marks)) return false;
    return is == team || (mem::put(m, chr + off::Chr_Changed, uint8_t(marks | 0x40)) && mem::put(m, chr + off::Chr_Team, team));
}
[[nodiscard]] constexpr uint32_t setOf(uint64_t handle) noexcept { return uint32_t(handle) >> 20 & 0xFF; }

struct Kind {
    int32_t model{}, npc{}, think{}, chara{-1};
    bool operator==(const Kind&) const = default;
};
struct Foe {
    uintptr_t chr{};
    uint64_t handle{mem::kNoHandle};
    Kind kind{};
    mem::Vec3 position{};
    int32_t ap{}, apMax{}, apBase{}, side{};
    Team team{};
    bool active{};  // false: placed, but the mission's script has not let it out yet, or has taken it back
};

[[nodiscard]] inline uintptr_t data(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto d = mem::module(m, chr, mem::off::Mod_Data);
    uint64_t type{};
    return d && mem::get(m, d, type) && type == m.base() + rva::DataVtable ? d : 0;
}
// Neither disabled nor hidden, by the two tests of the game (0x14073FD30, 0x140740AF0).
[[nodiscard]] inline bool active(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto place = mem::ptr(m, chr + off::Chr_Place);
    uint8_t state{}, flags{}, loaded{};
    if (!place || !mem::get(m, place + off::Place_State, state) || state != 4 ||
        !mem::get(m, place + off::Place_Flags, flags) || flags & 1) return false;
    const auto ctrl = mem::ptr(m, chr + mem::off::Chr_ChrCtrl), model = ctrl ? mem::ptr(m, ctrl + off::Ctrl_Model) : 0;
    uint32_t hidden{};
    return model && mem::get(m, model + off::Model_Flags, hidden) && !(hidden & 0x800) &&
           (!(flags & 2) || (mem::get(m, model + off::Model_Loaded, loaded) && loaded & 1));
}
// The game has it off only because the pilot is about 1 km away or more: it is in the list as it was, its place in another state,
// and the mission's script has not touched it (seen in the game at 1118 m and 1202 m, fit-stands-42v of 2026-12-26). Nearer than
// kFarOff the game lets nobody go for that.
inline constexpr float kFarOff = 500.f;
[[nodiscard]] inline bool isFarOff(const mem::Memory& m, const Foe& f) noexcept {
    const auto place = mem::ptr(m, f.chr + off::Chr_Place);
    uint8_t state{}, flags{};
    if (f.active || !place || !mem::get(m, place + off::Place_State, state) || state == 4 || !mem::get(m, place + off::Place_Flags, flags) || flags & 1) return false;
    const auto me = mem::physicsPose(m, mem::localPlayer(m));
    return me && std::hypot(f.position.x - me->position.x, f.position.y - me->position.y, f.position.z - me->position.z) > kFarOff;
}
// An AC that the creator has made has 0 where one of the mission's own has its NpcParam; its NpcThinkParam and CharaInitParam are
// right (seen in the game on 2026-12-27, fit-lead-probe-2). The first two are the same number but for these of the 60 kinds in the
// maps: NpcParam, NpcThinkParam, CharaInitParam. Two more cannot be told from another one with the same two: 12101101 is read as
// 12101100, and 12601100 as 12601000, on every PC. A test goes through every boss that is an AC (coop_foes_boss.cpp).
inline constexpr std::array<std::array<int32_t, 3>, 12> kOtherThink{{{10500000, 1, 10509000}, {10501010, 10501200, 10500000}, {10601001, 10601003, 10600000}, {10601002, 10601004, 10600000},
    {10901001, 10901000, 10900000}, {11401030, 11400010, 11400000}, {11401040, 11401000, 11400000}, {11501010, 11501000, 11500000}, {12001000, 12001100, 12000000}, {12101000, 12100010, 12100000},
    {12200000, 12201000, 12200000}, {12300000, 12301000, 12300000}}};
[[nodiscard]] constexpr int32_t npcOfMade(int32_t think, int32_t chara) noexcept {
    for (const auto& o : kOtherThink) if (o[1] == think && o[2] == chara) return o[0];
    return think;
}
[[nodiscard]] inline bool isMade(const mem::Memory& m, uintptr_t chr) noexcept {
    uint64_t handle{mem::kNoHandle};
    return mem::get(m, chr + off::Chr_Handle, handle) && handle != mem::kNoHandle && setOf(handle) == kCreatorSet;
}
// The numbers a character was made from. An AC has the model 0 and a CharaInitParam. The AC of a friend reads like the enemy that
// its body was made as: whoever asks goes by the handles of the copies, or by the team.
[[nodiscard]] inline std::optional<Kind> kindOf(const mem::Memory& m, uintptr_t chr) noexcept {
    uint64_t type{};
    Kind k;
    if (!chr || !mem::get(m, chr, type)) return {};
    if (type == m.base() + rva::EnemyVtable)
        return mem::get(m, chr + off::Chr_NpcId, k.npc) && mem::get(m, chr + off::Chr_Model, k.model) &&
               mem::get(m, chr + off::Enemy_Think, k.think) && k.model > 0 && k.model <= kLastModel ? std::optional(k) : std::nullopt;
    const auto ai = type == m.base() + mem::rva::PlayerInsVtable ? mem::ptr(m, chr + off::Ac_Ai) : 0;
    if (!ai || !mem::get(m, ai + off::Ai_Npc, k.npc) || !mem::get(m, ai + off::Ai_Think, k.think) || !mem::get(m, chr + off::Ac_Chara, k.chara)) return {};
    if (!k.npc && k.think > 0 && isMade(m, chr)) k.npc = npcOfMade(k.think, k.chara);
    return k.npc > 0 && k.chara > 0 ? std::optional(k) : std::nullopt;
}
// Any character that the game drives, ACs too. Not the player's.
[[nodiscard]] inline std::optional<Foe> read(const mem::Memory& m, uintptr_t chr) noexcept {
    Foe f{chr};
    const auto kind = kindOf(m, chr);
    const auto d = kind ? data(m, chr) : 0;
    const auto body = d ? mem::module(m, chr, mem::off::Mod_Physics) : 0;
    if (!body || !mem::get(m, chr + off::Chr_Handle, f.handle) || f.handle == mem::kNoHandle ||
        !mem::get(m, chr + off::Chr_Side, f.side) || !mem::get(m, chr + off::Chr_Team, f.team) ||
        !mem::get(m, body + mem::off::Phys_Position, f.position) || !mem::get(m, d + off::Data_Ap, f.ap) ||
        !mem::get(m, d + off::Data_ApMax, f.apMax) || !mem::get(m, d + off::Data_ApBase, f.apBase)) return {};
    if (!std::isfinite(f.position.x) || !std::isfinite(f.position.y) || !std::isfinite(f.position.z)) return {};
    f.kind = *kind;
    f.active = active(m, chr);
    return f;
}
[[nodiscard]] inline uintptr_t creatorSet(const mem::Memory& m) noexcept {
    const auto wcm = mem::worldChrMan(m);
    return wcm ? wcm + off::WCM_CreatorSet : 0;
}
// Every character of a set, dead or alive. Nothing: it cannot be read.
[[nodiscard]] inline std::optional<std::vector<uintptr_t>> placesOf(const mem::Memory& m, uintptr_t set) {
    struct Place { uint64_t chr, state; };
    std::vector<uintptr_t> out;
    int32_t capacity{};
    const auto places = set && mem::get(m, set + off::Set_Capacity, capacity) && capacity > 0 && capacity <= 1024
                            ? mem::ptr(m, set + off::Set_Places) : 0;
    std::vector<Place> all(places ? size_t(capacity) : 0);
    if (!places || !m.read(places, all.data(), all.size() * sizeof(Place))) return {};
    for (const auto& p : all) if (mem::plausible(p.chr)) out.push_back(uintptr_t(p.chr));
    return out;
}
[[nodiscard]] inline std::vector<uintptr_t> charactersOf(const mem::Memory& m, uintptr_t set) { return placesOf(m, set).value_or(std::vector<uintptr_t>{}); }
// How many more the creator can make. Its set has 76 places (0x14091A3F0) for everything that is made on a map, enemies and
// the ACs of friends, and what is shot down there keeps its own (seen in the game).
[[nodiscard]] inline size_t freePlaces(const mem::Memory& m) {
    const auto set = creatorSet(m);
    const auto on = placesOf(m, set);
    const auto all = on ? mem::getOr(m, set + off::Set_Capacity, int32_t{}) : 0;
    return on && all > 0 && size_t(all) > on->size() ? size_t(all) - on->size() : 0;
}
// Everything alive with a body that the mission has placed, whether it is out or not (Foe::active), on any side. What
// the creator has made is not in it. The same order on every PC. `points`: and those without a body of these NpcParams.
[[nodiscard]] inline std::vector<Foe> enemies(const mem::Memory& m, std::span<const int32_t> points = {}) {
    std::vector<Foe> out;
    const auto wcm = mem::worldChrMan(m);
    const auto table = wcm ? mem::ptr(m, wcm + off::WCM_Sets) : 0, limits = wcm ? mem::ptr(m, wcm + off::WCM_Limits) : 0;
    const auto more = limits ? std::clamp(mem::getOr(m, limits + off::Limits_MoreSets, int32_t{}), 0, 0x400) : 0;
    std::vector<uint64_t> sets(kSets + size_t(more));
    if (!table || !m.read(table, sets.data(), sets.size() * 8)) return out;
    for (uint32_t n = 0; n < sets.size(); ++n) {
        if (!mem::plausible(sets[n]) || (n >= kFirstSpecialSet && n <= kLastSpecialSet)) continue;
        for (const auto chr : charactersOf(m, uintptr_t(sets[n])))
            if (const auto f = read(m, chr); f && f->ap > 0 && (f->kind.model != kDummyModel || std::find(points.begin(), points.end(), f->kind.npc) != points.end())) out.push_back(*f);
    }
    return out;
}

// -------------------------------------------------------------- durability
// The game makes the maximum from the base value in its next update and gives
// the difference to the current AP itself.
[[nodiscard]] inline bool setBaseAp(const mem::Memory& m, const Foe& f, int32_t value) noexcept {
    uint64_t handle{};
    int32_t now{};
    const auto d = data(m, f.chr);
    return d && value > 0 && mem::get(m, f.chr + off::Chr_Handle, handle) && handle == f.handle &&
           mem::get(m, d + off::Data_ApBase, now) && now == f.apBase && mem::put(m, d + off::Data_ApBase, value);
}
[[nodiscard]] inline uintptr_t paramFile(const mem::Memory& m, uint32_t table) noexcept {
    const auto repo = mem::ptr(m, m.base() + rva::ParamRepository);
    const auto entry = repo ? mem::ptr(m, repo + table * 72ull + 0x88) : 0;
    const auto holder = entry ? mem::ptr(m, entry + 0x80) : 0;
    return holder ? mem::ptr(m, holder + 0x80) : 0;
}
[[nodiscard]] inline uintptr_t paramRow(const mem::Memory& m, uint32_t table, int32_t id) noexcept {
    const auto file = paramFile(m, table);
    uint16_t rows{};
    if (!file || !mem::get(m, file + 0x0A, rows)) return 0;
    struct Entry { int32_t id, pad; int64_t at, name; };
    // Most tables are in the order of their ids. CharaInitParam is not: the numbers turn back in four places, and a search by
    // halves misses 105 of its 802 rows, those of the enemy ACs among them; of the 121 of the frames (table 2) it misses four. So
    // whatever is not found is looked for in all rows. (The game asks a list of the numbers behind the rows: 0x141595940.)
    for (uint32_t low = 0, high = rows; low < high;) {
        const auto mid = (low + high) / 2;
        Entry e{};
        if (!mem::get(m, file + 0x40 + mid * sizeof(Entry), e)) return 0;
        if (e.id == id) return e.at > 0 && e.at < 0x10000000 ? file + uintptr_t(e.at) : 0;
        (e.id < id ? low : high) = e.id < id ? mid + 1 : mid;
    }
    std::array<Entry, 64> some{};
    for (uint32_t from = 0; from < rows;) {
        const bool many = rows - from >= some.size() && mem::get(m, file + 0x40 + from * sizeof(Entry), some);
        if (!many && !mem::get(m, file + 0x40 + from * sizeof(Entry), some[0])) return 0;
        const auto end = some.begin() + (many ? some.size() : 1), at = std::find_if(some.begin(), end, [&](const Entry& e) { return e.id == id; });
        if (at != end) return at->at > 0 && at->at < 0x10000000 ? file + uintptr_t(at->at) : 0;
        from += uint32_t(end - some.begin());
    }
    return 0;
}
// What the frame of an AC adds to its stagger limit: the parts' stability through a curve of the game (0x140B684D0).
[[nodiscard]] inline std::optional<int32_t> frameLimit(const mem::Memory& m, uintptr_t chr) noexcept {
    struct Curve { std::array<float, 5> at, value, bend; } c{};
    std::array<int32_t, 4> parts{};
    const auto gear = mem::ptr(m, chr + off::Ac_Gear), file = paramFile(m, kCommonParam), curve = paramRow(m, kCurveParam, kStabilityCurve);
    int64_t first{};
    int32_t sum{};
    if (!gear || !file || !curve || !mem::get(m, gear + off::Gear_Frame, parts) || !mem::get(m, curve, c) ||
        !mem::get(m, file + 0x48, first) || first <= 0 || first > 0x10000 ||
        !mem::get(m, file + uintptr_t(first) + off::Common_Stability, sum)) return {};
    for (const auto id : parts) {
        auto row = id < 0 ? 0 : paramRow(m, kFrameParam, id / 100 * 100);
        int32_t other{}, more{};
        if (!row) continue;
        if (!mem::get(m, row + off::Frame_Instead, other)) return {};
        if (const auto instead = other >= 0 ? paramRow(m, kFrameParam, other) : 0) row = instead;
        if (!mem::get(m, row + off::Frame_Stability, more)) return {};
        sum += more;
    }
    const float x = std::min(float(std::max(sum, 0)), c.at[4]);
    if (!(x > c.at[0])) return int32_t(c.value[0]);
    size_t i = 0;
    while (i < 3 && c.at[i + 1] < x) ++i;
    const float part = (x - c.at[i]) / std::max(c.at[i + 1] - c.at[i], 1e-6f), bend = c.bend[i];
    const float y = c.value[i] + (c.value[i + 1] - c.value[i]) * (bend >= 0 ? std::pow(part, bend) : 1 - std::pow(1 - part, -bend));
    return std::isfinite(y) && std::abs(y) < 1e6f ? std::optional(int32_t(y)) : std::nullopt;
}
// More AP for an AC. The game works the most AP of an AC out anew in every update (0x140B6AD30), whatever was written to its base value: what its
// row of CharaInitParam says, or what its parts give when that is -1. So it is written into the row, in memory. Every AC of that row has it then, the
// copies too. Whether the game gives the difference to the AP they have now is not known: Given::ap. A row of the own AC or of a friend's is left alone.
class PilotRows {
public:
    [[nodiscard]] bool has(int32_t chara) const { return rows.contains(chara); }
    // The number of its row, or -1. First the one in what it wears; of the mission's ACs (0x140B69090: 40 ids) then the one it was made with.
    [[nodiscard]] static int32_t of(const mem::Memory& m, uintptr_t chr) noexcept {
        constexpr int32_t kFirst = 10000000, kLast = 10000039;
        const auto pilot = chr ? mem::ptr(m, chr + off::Ac_Pilot) : 0;
        int32_t id{}, chara{};
        if (!pilot || !mem::get(m, pilot + off::Pilot_Id, id) || !mem::get(m, pilot + off::Pilot_Chara, chara)) return -1;
        if (chara >= 0 && paramRow(m, kPilotParam, chara)) return chara;
        const auto d = id >= kFirst && id <= kLast ? data(m, chr) : 0;
        return d && mem::get(m, d + off::Data_Chara, chara) && chara > 0 ? chara : -1;
    }
    // The AP for one pilot of this AC, whose row has this number. Nothing: it does not go by a row.
    [[nodiscard]] std::optional<int32_t> base(const mem::Memory& m, const Foe& f, int32_t chara) {
        if (chara < 0 || chara == kFriendsRow) return {};
        if (const auto r = rows.find(chara); r != rows.end()) return r->second.base;
        const auto at = paramRow(m, kPilotParam, chara);
        int32_t before{};
        if (!at || of(m, mem::localPlayer(m)) == chara || !mem::get(m, at + off::Chara_Ap, before) ||
            f.apBase <= 1 || f.apBase != f.apMax || (before >= 0 && before != f.apBase)) return {};
        rows[chara] = {before, f.apBase, f.apBase};
        return f.apBase;
    }
    [[nodiscard]] bool set(const mem::Memory& m, int32_t chara, int32_t value) {
        const auto r = rows.find(chara);
        const auto at = r != rows.end() ? paramRow(m, kPilotParam, chara) : 0;
        int32_t is{};
        if (!at || value <= 0 || !mem::get(m, at + off::Chara_Ap, is) || (is != r->second.before && is != r->second.now)) return false;
        const auto to = value == r->second.base ? r->second.before : value;
        if (is != to && !mem::put(m, at + off::Chara_Ap, to)) return false;
        r->second.now = value;
        return true;
    }
    // As the game has them again, but for the rows of `now`.
    void giveBack(const mem::Memory& m, std::span<const Foe> now) {
        for (const auto& [chara, r] : rows) if (r.now != r.base && std::none_of(now.begin(), now.end(), [&, c = chara](const Foe& f) { return f.kind.chara >= 0 && of(m, f.chr) == c; })) (void)set(m, chara, r.base);
    }
private:
    struct Row { int32_t before{}, base{}, now{}; };           // what the game has there; the AP for one pilot; the AP that it says now
    std::map<int32_t, Row> rows;                               // by its number
};
// A higher stagger limit for single characters. The limit comes from parameter
// rows that all enemies of a kind share, so the character gets its own copy of
// its row. The copies live as long as this object, which has to outlive the
// characters. An AC has the frame's part on top, and the same bonus.
class StaggerRows {
public:
    // Total resistance now, 0 when it cannot be read.
    [[nodiscard]] static int32_t limit(const mem::Memory& m, uintptr_t chr) noexcept {
        const auto kind = kindOf(m, chr);
        const auto row = kind ? rowOf(m, chr) : 0;
        if (!row) return 0;
        int32_t id{}, bonus{}, full{};
        const auto level = mem::get(m, row + off::Npc_StaggerRow, id) ? paramRow(m, kStaggerParam, id) : 0;
        const auto frame = kind->model ? std::optional(0) : frameLimit(m, chr);
        if (!level || !frame || !mem::get(m, row + off::Npc_StaggerBonus, bonus) ||
            !mem::get(m, level + off::Stagger_Full, full) || full < 0 || full > 1000000) return 0;
        return std::max(full + bonus + *frame, 0);
    }
    // 0: cannot be read.
    [[nodiscard]] static float width(const mem::Memory& m, uintptr_t chr) noexcept {
        const auto row = rowOf(m, chr);
        const float r = row ? mem::getOr(m, row + off::Npc_Radius, 0.f) : 0.f;
        return std::isfinite(r) && r > 0 && r <= places::kWidest ? r : 0.f;
    }
    [[nodiscard]] bool raise(const mem::Memory& m, const Foe& f, float factor) {
        const auto now = limit(m, f.chr);
        const auto row = now ? rowOf(m, f.chr) : 0;
        if (!row || !(factor >= 1.f) || factor > 10.f ||
            std::any_of(rows.begin(), rows.end(), [&](const auto& r) { return r.at() == row; }))
            return false;
        auto own = std::make_unique<Row>();
        int32_t bonus{};
        if (!m.read(row, own->data(), own->size())) return false;
        std::memcpy(&bonus, own->data() + off::Npc_StaggerBonus, 4);
        bonus += int32_t(std::lround(now * (factor - 1.f)));
        std::memcpy(own->data() + off::Npc_StaggerBonus, &bonus, 4);
        const auto record = recordOf(m, f.chr);
        rows.push_back({std::move(own), row});  // kept even when the write fails
        return mem::put(m, record + 8, rows.back().at());
    }
    // Before the game takes the character away.
    void giveBack(const mem::Memory& m, uintptr_t chr) const noexcept {
        const auto record = recordOf(m, chr), now = record ? mem::ptr(m, record + 8) : 0;
        for (const auto& r : rows) if (now && r.at() == now) (void)mem::put(m, record + 8, r.before);
    }
private:
    struct alignas(16) Row : std::array<uint8_t, kNpcRowSize> {};
    struct Own {
        std::unique_ptr<Row> row;
        uintptr_t before{};
        [[nodiscard]] uintptr_t at() const noexcept { return reinterpret_cast<uintptr_t>(row->data()); }
    };
    std::vector<Own> rows;
    [[nodiscard]] static uintptr_t recordOf(const mem::Memory& m, uintptr_t chr) noexcept {
        const auto kind = kindOf(m, chr);
        const auto record = kind ? mem::ptr(m, chr + (kind->model ? off::Enemy_NpcRecord : off::Ac_NpcRecord)) : 0;
        int32_t id{};
        return record && mem::get(m, record, id) && (id == kind->npc || (!id && !kind->model && isMade(m, chr))) ? record : 0;
    }
    [[nodiscard]] static uintptr_t rowOf(const mem::Memory& m, uintptr_t chr) noexcept {
        const auto record = recordOf(m, chr);
        return record ? mem::ptr(m, record + 8) : 0;
    }
};

// ---------------------------------------------------------------- creating
class Creator {
public:
    enum class State { Free, Busy, Removing, Failed };
    [[nodiscard]] State state() const noexcept { return now; }
    // The game has nothing more in hand for it. After a failure it may still be at work: then `stray` comes.
    [[nodiscard]] bool through() const noexcept { return saved.empty(); }
    // Would the game take a request now? Nothing is written.
    [[nodiscard]] bool open(const mem::Memory& m) { return now == State::Free && freePlaces(m) && idle(m) && Turn::open(m); }

    // False: not possible at this moment, or never again after a failure.
    [[nodiscard]] bool request(const mem::Memory& m, const Kind& k, const mem::Vec3& at, uint64_t nowMs) {
        if (!freePlaces(m)) return false;
        if (now != State::Free || k.model < 0 || k.model > kLastModel || (k.model == 0) != (k.chara >= 0) ||
            k.npc <= 0 || !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z) || !idle(m) ||
            !turn.take(m)) return false;
        // An empty list keeps the request from deleting what was made before.
        // The game writes the new one into the first place and reads no other.
        uint64_t begin{}, end{};
        if (!mem::get(m, wcm + off::WCM_MadeBegin, begin) || !mem::get(m, wcm + off::WCM_MadeEnd, end) || end < begin ||
            end - begin > 0x2000) { turn.release(); return false; }
        const std::array<float, 4> position{at.x, at.y, at.z, 1.f};
        bool ok = set(m, wcm + off::WCM_MadeEnd, begin) && set(m, self + off::Cr_Position, position) &&
                  set(m, self + off::Cr_Think, k.think) && set(m, self + off::Cr_Npc, k.npc) &&
                  set(m, self + off::Cr_UsePosition, uint8_t{1}) && set(m, self + off::Cr_Chara, k.chara) &&
                  set(m, self + off::Cr_Model, k.model - 1) && set(m, self + off::Cr_Count, int32_t{1}) &&
                  set(m, self + off::Cr_Ring, 0.f) && set(m, self + off::Cr_Repeat, uint8_t{0}) &&
                  set(m, self + off::Cr_Timer, -1.f);
        ok = ok && mem::put(m, self + off::Cr_Next, int32_t{3});  // last: from here on the game works
        if (!ok) { restore(m, true); return false; }
        begins(nowMs);
        now = State::Busy;
        return true;
    }
    // Takes a character off the map that was made here before: the game deletes the last of its list before it makes
    // the next one, and nothing is made for a model that does not exist. state() is Free again when it is gone.
    // Nothing of ours may be in the character any more (cooppartner::Puppet::release).
    [[nodiscard]] bool remove(const mem::Memory& m, uintptr_t chr, uint64_t nowMs) {
        uint64_t begin{}, end{}, room{};
        if (now != State::Free || !chr || !idle(m) || !onMap(m, chr) || !mem::get(m, wcm + off::WCM_MadeBegin, begin) ||
            !mem::get(m, wcm + off::WCM_MadeEnd, end) || !mem::get(m, wcm + off::WCM_MadeEnd + 8, room) || !begin || end < begin ||
            end - begin > 0x2000 || room < begin + 8 || !turn.take(m)) return false;
        bool ok = set(m, wcm + off::WCM_MadeEnd, begin) && mem::put(m, uintptr_t(begin), uint64_t(chr)) &&
                  mem::put(m, wcm + off::WCM_MadeEnd, begin + 8) && set(m, self + off::Cr_Count, int32_t{1}) &&
                  set(m, self + off::Cr_Model, kNoModel) && set(m, self + off::Cr_Timer, -1.f);
        ok = ok && mem::put(m, self + off::Cr_Next, int32_t{3});
        if (!ok) {
            (void)mem::put(m, wcm + off::WCM_MadeEnd, begin);   // the first place has been written over
            restore(m, false);
            return false;
        }
        gone = chr;
        begins(nowMs);
        now = State::Removing;
        return true;
    }
    // Every frame. The new character once, else 0.
    [[nodiscard]] uintptr_t poll(const mem::Memory& m, uint64_t nowMs) {
        if (saved.empty()) return 0;
        // The time in which the game ran: when the PC stood still, the maker did too.
        waited += std::min<uint64_t>(nowMs - std::min(last, nowMs), 250);
        last = nowMs;
        int32_t state{}, next{};
        uint8_t free{};
        uint64_t type{}, begin{}, end{};
        if (mem::worldChrMan(m) != wcm || !mem::get(m, self, type) || type != m.base() + rva::CreatorVtable) {
            now = State::Failed;  // the world is gone and the fields with it
            saved.clear();
            turn.release();
            return 0;
        }
        const bool read = mem::get(m, self + off::Cr_State, state) && mem::get(m, self + off::Cr_Next, next) &&
                          mem::get(m, self + off::Cr_Idle, free) && mem::get(m, wcm + off::WCM_MadeBegin, begin) &&
                          mem::get(m, wcm + off::WCM_MadeEnd, end);
        if (now == State::Removing) {
            // The game goes on counting models up; it is told to stop as soon as the character is gone.
            if (read && end == begin && state == 3) (void)mem::put(m, self + off::Cr_Next, int32_t{0});
            if (read && end == begin && !state && !next) {
                restore(m, false);
                now = onMap(m, gone) ? State::Failed : State::Free;
            } else if (waited > kTimeoutMs) {
                if (read && state == 3) (void)mem::put(m, self + off::Cr_Next, int32_t{0});
                now = State::Failed;
            }
            return 0;
        }
        if (read && !state && !next && free == 1) {
            const auto chr = end == begin + 8 ? mem::ptr(m, uintptr_t(begin)) : 0;
            const bool late = now == State::Failed;
            restore(m, false);
            now = chr && !late ? State::Free : State::Failed;
            if (late) stray = chr;
            return late ? 0 : chr;
        }
        if (now == State::Busy && waited > kTimeoutMs) {
            // Counting down for a model that does not exist: back to idle. In any
            // other state the game is still loading with these fields: they are
            // put back when it has finished (the lines above).
            if (read && state == 3) (void)mem::put(m, self + off::Cr_Next, int32_t{0});
            now = State::Failed;
        }
        return 0;
    }
    // One that came when nobody waited for it any more. It is on the map all the same.
    uintptr_t stray{};
private:
    // A game has one creator, and there may be two users of it here, enemies and ACs. The next one waits until the
    // one before has looked at the result: else it would take the new character for its own.
    class Turn {
        using Game = const mem::Memory*;
    public:
        Turn() = default;
        Turn(Turn&& o) noexcept : held(std::exchange(o.held, nullptr)) {}
        Turn& operator=(Turn&& o) noexcept { if (this != &o) { release(); held = std::exchange(o.held, nullptr); } return *this; }
        ~Turn() { release(); }
        [[nodiscard]] static bool open(const mem::Memory& m) { const std::scoped_lock hold(lock()); return !of(&m); }
        [[nodiscard]] bool take(const mem::Memory& m) {
            const std::scoped_lock hold(lock());
            auto* const place = of(&m) ? nullptr : of(nullptr);
            if (!place) return false;
            held = *place = &m;
            return true;
        }
        void release() noexcept {
            if (!held) return;
            const std::scoped_lock hold(lock());
            if (auto* const place = of(std::exchange(held, nullptr))) *place = nullptr;
        }
    private:
        Game held{};
        static std::mutex& lock() { static std::mutex l; return l; }
        static Game* of(Game g) { static std::array<Game, 8> taken{}; const auto at = std::find(taken.begin(), taken.end(), g); return at == taken.end() ? nullptr : &*at; }
    };
    void begins(uint64_t nowMs) noexcept { last = nowMs; waited = 0; }
    static constexpr int32_t kNoModel = 9999;
    struct Saved { uintptr_t address{}; std::array<uint8_t, 16> bytes{}; size_t size{}; };
    State now{State::Free};
    uintptr_t wcm{}, self{}, gone{};
    uint64_t last{}, waited{};
    std::vector<Saved> saved;
    Turn turn;

    [[nodiscard]] bool onMap(const mem::Memory& m, uintptr_t chr) const {
        int32_t n{};
        const auto set = wcm + off::WCM_CreatorSet, places = mem::ptr(m, set + off::Set_Places);
        if (!places || !mem::get(m, set + off::Set_Capacity, n) || n < 0 || n > 4096) return false;
        for (int32_t i = 0; i < n; ++i) if (mem::ptr(m, places + uintptr_t(i) * 16) == chr) return true;
        return false;
    }

    bool idle(const mem::Memory& m) noexcept {
        uint64_t type{};
        int32_t state{}, next{};
        uint8_t free{};
        wcm = mem::worldChrMan(m);
        self = wcm ? mem::ptr(m, wcm + off::WCM_Creator) : 0;
        return self && mem::get(m, self, type) && type == m.base() + rva::CreatorVtable &&
               mem::get(m, self + off::Cr_State, state) && !state && mem::get(m, self + off::Cr_Next, next) && !next &&
               mem::get(m, self + off::Cr_Idle, free) && free == 1;
    }
    template<class T> bool set(const mem::Memory& m, uintptr_t address, const T& value) {
        static_assert(sizeof(T) <= 16);
        Saved s{address, {}, sizeof(T)};
        if (!m.read(address, s.bytes.data(), s.size) || !mem::put(m, address, value)) return false;
        saved.push_back(s);
        return true;
    }
    void restore(const mem::Memory& m, bool list) {
        for (auto s = saved.rbegin(); s != saved.rend(); ++s) {
            // Once the game has worked on the list its end is not put back: the
            // game takes every removed character out of it (0x140981D50), and an
            // entry it could not see then would point to a freed object.
            if (!list && s->address == wcm + off::WCM_MadeEnd) continue;
            (void)m.write(s->address, s->bytes.data(), s->size);
        }
        saved.clear();
        turn.release();
    }
};

// AP 0 alone leaves an enemy standing until something hits it once more (seen in the game, fit-foes-1). The game's own way
// (0x140739670, also for the script's 2004[04] and at the end of every fall) is the AP and a mark, which the next update of
// the enemy works off (0x140746B30): it falls, explodes, is paid for and counts for the script. False: nothing is changed.
namespace off { constexpr uint32_t Chr_Behind = 0x80, Behind_State = 0xC8, State_Dead = 0x28, Chr_Falls = 0x366; }  // bit 0 of both
[[nodiscard]] inline bool fallen(const mem::Memory& m, uintptr_t chr) noexcept {
    uint64_t behind{}, state{};
    uint32_t dead{};
    return mem::get(m, chr + off::Chr_Behind, behind) && behind && mem::get(m, uintptr_t(behind) + off::Behind_State, state) && state &&
           mem::get(m, uintptr_t(state) + off::State_Dead, dead) && (dead & 1);
}
[[nodiscard]] inline bool bringDown(const mem::Memory& m, uintptr_t chr) noexcept {
    uint64_t behind{}, state{};
    uint32_t dead{};
    uint8_t marks{};
    const auto d = data(m, chr);
    if (!d || !mem::get(m, chr + off::Chr_Behind, behind) || !behind || !mem::get(m, uintptr_t(behind) + off::Behind_State, state) || !state ||
        !mem::get(m, uintptr_t(state) + off::State_Dead, dead) || !mem::get(m, chr + off::Chr_Falls, marks)) return false;
    return (dead & 1) || (mem::put(m, d + off::Data_Ap, int32_t{0}) && mem::put(m, chr + off::Chr_Falls, uint8_t(marks | 1)));
}

// An enemy far from the own pilot is updated in every 2nd, 5th or 30th frame only (0x1409860E0), and brought down then it never gets to
// the end of its fall (seen in the game, stands-1 and stands-3 of 2026-12-26). The same with one that has just come out: -1, not counted
// in yet. 0: in every frame. So many more updates it gets in every frame; the game counts them down.
namespace off { constexpr uint32_t Chr_Thinned = 0x188, Chr_EveryFrame = 0x3E0, Chr_Ends = 0x36A; }
[[nodiscard]] inline bool thinned(const mem::Memory& m, uintptr_t chr) noexcept { return mem::getOr(m, chr + off::Chr_Thinned, 0) != 0; }
inline void everyFrame(const mem::Memory& m, uintptr_t chr) noexcept {
    constexpr int32_t kUpdates = 10;
    if (mem::getOr(m, chr + off::Chr_EveryFrame, kUpdates) < kUpdates) (void)mem::put(m, chr + off::Chr_EveryFrame, kUpdates);
}
// Dead with its next update, without a fall: the game's own mark for that (0x1407562C0 works it off, as the end of a fall does it).
[[nodiscard]] inline bool endNow(const mem::Memory& m, uintptr_t chr) noexcept {
    uint8_t marks{};
    return mem::get(m, chr + off::Chr_Ends, marks) && mem::put(m, chr + off::Chr_Ends, uint8_t(marks | 0x40));
}

// The script marks a boss as the last one of its kind on the map (its order 2003[1038], 0x140B02390), and only so marked these
// have a motion to fall with. It names the ones of the mission; the copies have no name there.
namespace off { constexpr uint32_t Mod_Behaviour = 0x8, Behaviour_Last = 0x124B; }  // byte
inline constexpr std::array<int32_t, 3> kFallsAsLast{41000100, 41000200, 81350000};
inline bool fallsAsLast(const mem::Memory& m, const Foe& f) noexcept {
    const auto b = std::find(kFallsAsLast.begin(), kFallsAsLast.end(), f.kind.npc) != kFallsAsLast.end() ? mem::module(m, f.chr, off::Mod_Behaviour) : 0;
    uint8_t is{};
    return b && mem::get(m, b + off::Behaviour_Last, is) && (is == 1 || (!is && mem::put(m, b + off::Behaviour_Last, uint8_t{1})));
}

// Effects that an enemy has from the start, by its NpcParam, until the mission's script takes them off (its order 2004[21]):
// blind or with a short sight before the fight, sitting there, hidden. A copy is made with them, too, but the script names
// its own ones alone (build/tmp/ws-fit/bosses/review61/taken.py: all missions, without the enemies there is only one of).
inline constexpr std::array<int32_t, 11> kTakenOff{2120700, 2240500, 3320010, 4010100, 4020010, 5050850, 9995000, 9995100, 9999040, 99993100, 99993200};
namespace off { constexpr uint32_t Chr_Effects = 0x308, Effects_First = 0x08, Effect_Next = 0x38, Effect_Left = 0x48; }  // the number is at +0; seconds, -1: no end
struct Lasting { int32_t id{}; uintptr_t at{}; };
// Those of the effects above that it has now, without an end. Nothing: its list cannot be read.
[[nodiscard]] inline std::optional<std::vector<Lasting>> takenOffLater(const mem::Memory& m, uintptr_t chr) {
    const auto list = mem::ptr(m, chr + off::Chr_Effects);
    uint64_t at{};
    if (!list || !mem::get(m, list + off::Effects_First, at)) return {};
    std::vector<Lasting> out;
    for (unsigned n = 0; at && n < 256; ++n) {
        int32_t id{};
        float left{};
        if (!mem::plausible(at) || !mem::get(m, uintptr_t(at), id) || !mem::get(m, uintptr_t(at) + off::Effect_Left, left)) return {};
        if (left < 0 && std::find(kTakenOff.begin(), kTakenOff.end(), id) != kTakenOff.end()) out.push_back({id, uintptr_t(at)});
        if (!mem::get(m, uintptr_t(at) + off::Effect_Next, at)) return {};
    }
    return out;
}
// Its time is over: the game takes it off in its next updates itself (0x14096F230, then 0x140969574).
inline bool endEffect(const mem::Memory& m, const Lasting& e) noexcept {
    int32_t id{};
    float left{};
    return mem::get(m, e.at, id) && id == e.id && mem::get(m, e.at + off::Effect_Left, left) && left < 0 && mem::put(m, e.at + off::Effect_Left, 0.f);
}

// ---------------------------------------------------------- reinforcements
// Host: `copies` of every given enemy in total, all of them with the scaled
// durability. One creation at a time, in the given order.
class Reinforcements {
public:
    struct Scale {
        unsigned copies{1};              // total including the original
        float durability{1.f}, stagger{1.f};
    };
    // number: the same for the same copy on every PC, and never the same twice, also when its original gets copies again.
    // place: which of the copies of its original it is, 1, 2, ...
    // there: it has been seen in its set. One that is gone has no handle any more.
    // down, off: since when it has no AP any more, and since when the game has switched it off after that.
    struct Replica { uint64_t original{}, handle{}; uintptr_t chr{}; uint32_t number{}, place{}; bool there{}; uint64_t down{}, off{}; };
    static constexpr uint64_t kOffMs = 3000, kWreckMs = 30000;  // so long after that it goes; the second one only when places are short
    static constexpr size_t kTight = 24;                       // fewer places free than this: they are short
    static constexpr uint64_t kSweepMs = 500;
    // Enemies that are already planned, or were made here, are left out.
    size_t plan(const mem::Memory& m, std::span<const Foe> originals, const Scale& s) {
        if (!s.copies || s.copies > 8 || !(s.durability >= 1.f) || !(s.stagger >= 1.f) || s.durability > 10.f) return 0;
        size_t added = 0;
        for (const auto& f : originals) {
            if (f.kind.model == kDummyModel || known(f.handle)) continue;
            seen.push_back(f.handle);
            strengthen(m, f, s);
            for (unsigned n = 1; n < s.copies; ++n) add(m, f, s, n, n);
            ++added;
        }
        return added;
    }
    // Its AP for the squad, as soon as it is out, wherever that is; what it had for more pilots than there are now goes. Copies are
    // another matter: plan().
    void harden(const mem::Memory& m, const Foe& f, float more) {
        if (known(f.handle) || !(more >= 1.f) || more > 10.f || (more == 1.f && !given.contains(f.handle)) || !hard.insert(f.handle).second) return;
        strengthen(m, f, {1, more, 1.f});
    }
    void tick(const mem::Memory& m, uint64_t nowMs) {
        forgetGone(m);
        // A pause or a scene does not count as lying there.
        if (const auto gap = ticked && nowMs > ticked + 1000 ? nowMs - ticked : 0) for (auto& r : made) for (auto* t : {&r.down, &r.off}) if (*t) *t += gap;
        ticked = nowMs;
        fill(m);
        if (creator.state() != Creator::State::Free) {
            if (const auto chr = creator.poll(m, nowMs)) {
                uint64_t handle{mem::kNoHandle};
                (void)mem::get(m, chr + off::Chr_Handle, handle);
                // The origin has moved while the game made it: it stands where that place was before.
                if (const auto to = coopplace::Origin(m).here(place(current)); std::hypot(to.x - asked.x, to.y - asked.y, to.z - asked.z) > 100) (void)coopplace::putAt(m, chr, to);
                forget(handle);
                made.push_back({current.original.handle, handle, chr, current.number, current.place});
                seen.push_back(handle);
                (void)sideWith(m, chr, current.original.team);
                if (std::exchange(late, false)) leaving.push_back(made.back());
                else fresh.push_back({chr, handle, current.scale});
            }
            // Too late to be one of them: it is in no list, and nobody else has it. Once it has its AP, it falls.
            if (const auto f = creator.stray ? read(m, creator.stray) : std::nullopt; f && f->apBase > 0 && f->apMax == f->apBase && bringDown(m, f->chr)) creator.stray = 0;
        } else if (leave(m, nowMs) || clearAway(m, nowMs)) {
        } else if (!jobs.empty()) {
            const auto& j = jobs.front();
            if (const auto to = coopplace::Origin(m).here(place(j)); creator.request(m, j.original.kind, to, nowMs)) {
                asked = to;
                current = j;
                jobs.erase(jobs.begin());
            }
        }
        // A new character has its values only after its first update.
        std::erase_if(fresh, [&](const Fresh& n) {
            const auto f = read(m, n.chr);
            if (!f) return ++n.tries > 600;
            if (f->handle != n.handle) return true;
            if (f->apBase <= 0 || f->apMax != f->apBase) return false;
            // An AC has 10000 at first. What it is to have comes with its parts, about 60 ms later (fit-lead-probe-1).
            if (f->kind.chara >= 0) {
                if (!f->active || n.base != f->apBase) { n.base = f->active ? f->apBase : 0; n.since = nowMs; return false; }
                if (nowMs - n.since < kDressedMs) return false;
            }
            strengthen(m, *f, n.scale);
            (void)fallsAsLast(m, *f);
            return true;
        });
    }
    // One that the game has made anew under its old handle, or whose form took its AP from the settings again, has lost what
    // it was given: once more. How many of `now`, and of the copies, that were.
    unsigned keep(const mem::Memory& m, std::span<const Foe> now) {
        unsigned n = 0;
        const auto once = [&](const Foe& f) {
            const auto g = given.find(f.handle);
            if ((known(f.handle) || hard.contains(f.handle)) && g != given.end() && f.kind.npc == g->second.npc && f.apBase == g->second.before && g->second.times < mostTimes(f)) { ++g->second.times; n += g->second.row >= 0 ? pilots.set(m, g->second.row, g->second.after) : setBaseAp(m, f, g->second.after); }
        };
        for (const auto& f : now) once(f);
        for (const auto& r : made) if (const auto f = r.chr ? read(m, r.chr) : std::nullopt; f && f->handle == r.handle && f->ap > 0) once(*f);
        return n;
    }
    // The script changes whom an enemy fights (its order 2004[2]), so that two of a mission fight each other, say. It names
    // its own ones alone: their copies would go on as they were made, and fight their original.
    void sides(const mem::Memory& m, std::span<const Foe> now) const {
        for (const auto& r : made) for (const auto& f : now) if (f.handle == r.original && alive(m, r)) (void)sideWith(m, r.chr, f.team);
    }
    // What the script has taken off an enemy goes from its copies, too, when it is gone for two looks: one that the game has
    // just made anew has none for a moment. How many that were.
    unsigned effects(const mem::Memory& m, std::span<const Foe> now) {
        unsigned n = 0;
        std::set<std::pair<uint64_t, int32_t>> gone;
        for (const auto& r : made) {
            const auto f = std::find_if(now.begin(), now.end(), [&](const Foe& e) { return e.handle == r.original; });
            if (f == now.end() || !f->active || !alive(m, r)) continue;
            const auto its = takenOffLater(m, r.chr);
            const auto own = its && !its->empty() ? takenOffLater(m, f->chr) : std::nullopt;
            if (!own) continue;
            for (const auto& e : *its) if (std::none_of(own->begin(), own->end(), [&](const Lasting& o) { return o.id == e.id; })) {
                gone.insert({r.original, e.id});
                if (missing.contains({r.original, e.id})) n += endEffect(m, e);
            }
        }
        missing = std::move(gone);
        return n;
    }
    // One that only shows the AP of another, which has got this much more.
    void raise(const mem::Memory& m, const Foe& f, float more) {
        if (known(f.handle)) return;
        seen.push_back(f.handle);
        strengthen(m, f, {1, more, 1.f});
    }
    // What was given on the map before: an enemy that is still there, made stronger, is not made so twice.
    void inherit(const Reinforcements& before) { for (const auto& [h, g] : before.given) given[h] = g; pilots = before.pilots; }
    // Alone, `now` are all the enemies: those of another mission have nothing to give back any more.
    void only(const mem::Memory& m, std::span<const Foe> now) {
        pilots.giveBack(m, now);
        std::erase_if(given, [&](const auto& g) { return std::none_of(now.begin(), now.end(), [&](const Foe& f) { return f.handle == g.first; }); });
    }
    // Its map is over, and with it what the game was making for it: the next one can ask the creator again.
    void abandon() { creator = {}; }
    // Has an enemy still what it got here, for more pilots than one?
    [[nodiscard]] bool owes() const noexcept { return !given.empty(); }
    // The copies that are gone. Every frame, also in a scene: the next one that is made gets the handle of one of them.
    void forgetGone(const mem::Memory& m) {
        if (std::none_of(made.begin(), made.end(), [](const Replica& r) { return r.chr != 0; })) return;
        const auto on = placesOf(m, creatorSet(m));
        if (!on) return;
        for (auto& r : made) if (r.chr) {
            if (std::find(on->begin(), on->end(), r.chr) != on->end()) r.there = true;
            else if (r.there) forget(r.handle);
        }
    }
    // Has it the AP it was given here, or none to get? After too many tries: yes, else the friends' hits would wait for ever. A copy
    // that has just been made gets it with its first update.
    [[nodiscard]] bool has(const Foe& f) const {
        const auto g = given.find(f.handle);
        return g == given.end() ? (known(f.handle) || hard.contains(f.handle)) && std::none_of(fresh.begin(), fresh.end(), [&](const Fresh& n) { return n.handle == f.handle; }) : f.kind.npc != g->second.npc || (f.apBase != g->second.before && f.apMax != g->second.before && !g->second.owed) || g->second.times >= mostTimes(f);
    }
    // Its most AP before that; one that has got nothing here: as it is.
    [[nodiscard]] int32_t before(const Foe& f) const {
        const auto g = given.find(f.handle);
        return g != given.end() && g->second.npc == f.kind.npc && g->second.after == f.apBase ? g->second.before : f.apBase;
    }
    // How much more AP it has got here.
    [[nodiscard]] float factor(uint64_t handle) const {
        const auto g = given.find(handle);
        return g != given.end() && g->second.before > 0 ? float(g->second.after) / float(g->second.before) : 1.f;
    }
    // The same enemy once more, in a new form: its copies again, itself as it is.
    void again(const mem::Memory& m, const Foe& f, const Scale& s) {
        const auto before = ++rounds[f.handle] * (std::max(1u, s.copies) - 1);
        for (unsigned n = 1; n < s.copies; ++n) add(m, f, s, before + n, n);
    }
    // Is a copy of this enemy still standing, or on its way? One that is to go does not count.
    [[nodiscard]] bool stands(const mem::Memory& m, uint64_t original) const {
        if (!failed() && (std::any_of(jobs.begin(), jobs.end(), [&](const Job& j) { return j.original.handle == original; }) ||
                          (creator.state() == Creator::State::Busy && current.original.handle == original && !late))) return true;
        // One that has just been made has no AP before its first update: it stands all the same.
        const auto isNew = [&](const Replica& r) { return std::any_of(fresh.begin(), fresh.end(), [&](const Fresh& n) { return n.handle == r.handle; }); };
        return std::any_of(made.begin(), made.end(), [&](const Replica& r) { return r.original == original && (alive(m, r) || isNew(r)) && !goes(r.handle); });
    }
    // A copy that has the AP it is to have. Before that its AP still changes by itself, even when it is down.
    [[nodiscard]] bool ready(const Foe& f) const {
        const auto g = given.find(f.handle);
        return f.apMax == f.apBase && (g == given.end() || !g->second.owed) && std::none_of(fresh.begin(), fresh.end(), [&](const Fresh& n) { return n.handle == f.handle; });
    }
    // The mission has taken this enemy back: its copies go too.
    void dismiss(uint64_t original) {
        std::erase_if(jobs, [&](const Job& j) { return j.original.handle == original; });
        for (const auto& r : made) if (r.original == original && !goes(r.handle)) leaving.push_back(r);
        if (creator.state() == Creator::State::Busy && current.original.handle == original) late = true;
    }
    // How many the game has still to make for it.
    [[nodiscard]] size_t coming() const noexcept { return jobs.size() + (creator.state() == Creator::State::Busy); }
    // How many more characters there are because of this object, with the ones that are still to come.
    [[nodiscard]] size_t extra(const mem::Memory& m) const {
        size_t n = jobs.size() + (creator.state() == Creator::State::Busy);
        for (const auto chr : charactersOf(m, creatorSet(m)))
            if (const auto f = read(m, chr); f && f->ap > 0 &&
                std::any_of(made.begin(), made.end(), [&](const Replica& r) { return r.handle == f->handle; })) ++n;
        return n;
    }
    [[nodiscard]] bool planned(uint64_t handle) const { return known(handle); }
    // It is still there, but on its way out.
    [[nodiscard]] bool leaves(uint64_t handle) const { return goes(handle); }
    // How many copies of an enemy that stands where a row of coop_foes_places.hpp says; how many there was no room for.
    [[nodiscard]] unsigned atKnownPlaces() const noexcept { return known_; }
    [[nodiscard]] unsigned withoutRoom() const noexcept { return crowded_; }
    [[nodiscard]] bool done() const noexcept { return jobs.empty() && fresh.empty() && leaving.empty() && creator.state() != Creator::State::Busy; }
    [[nodiscard]] bool failed() const noexcept { return creator.state() == Creator::State::Failed; }
    [[nodiscard]] const std::vector<Replica>& replicas() const noexcept { return made; }
private:
    struct Job { Foe original; Scale scale; uint32_t number{}, place{}; mem::Vec3 to{}; };  // original.position and `to`: on the map
    struct Fresh { uintptr_t chr{}; uint64_t handle{}; Scale scale; mutable unsigned tries{}; mutable int32_t base{}; mutable uint64_t since{}; };
    static constexpr uint64_t kDressedMs = 300;                // so long an AC has had the same most AP: it has its parts
    Creator creator;
    StaggerRows stagger;
    PilotRows pilots;
    std::vector<Job> jobs;
    std::vector<Fresh> fresh;
    std::vector<Replica> made, leaving;
    uint64_t going{mem::kNoHandle};                            // the one that the game is taking off the map: no longer in `leaving`
    std::vector<uint64_t> seen;
    struct Given { int32_t npc{}, before{}, after{}; unsigned times{}; int32_t owed{}, ap{}, row{-1}; uintptr_t chr{}; };  // the AP: from the settings, and from here; byRow(): what it gets with it, what it had then
    // An AC that does not go by a row (PilotRows) never has more (in the friends' logs of 2026-12-27), and what they took off it waited for 20 s.
    static constexpr unsigned kMostTimes = 20, kMostTimesAc = 3;
    [[nodiscard]] static constexpr unsigned mostTimes(const Foe& f) noexcept { return f.kind.chara >= 0 ? kMostTimesAc : kMostTimes; }
    std::map<uint64_t, Given> given;                           // by handle
    std::set<uint64_t> hard;                                   // harden() has been there: by handle
    std::map<uint64_t, uint32_t> rounds;                       // how often it has got its copies again
    std::set<std::pair<uint64_t, int32_t>> missing;            // effects() of the look before: an enemy, and what it has no more
    bool late{};    // the one that is being made is not wanted any more
    uint64_t swept{}, ticked{};                                // when it was last looked for ones to clear away; the last tick
    Job current{};
    mem::Vec3 asked{};                                         // where that one was to stand, in the world of that moment
    // For a job: the origin may have moved when its turn comes (coop_origin.hpp).
    static Foe onMap(const mem::Memory& m, Foe f) { f.position = coopplace::Origin(m).map(f.position); return f; }

    bool known(uint64_t handle) const { return std::find(seen.begin(), seen.end(), handle) != seen.end(); }
    bool goes(uint64_t handle) const { return (creator.state() == Creator::State::Removing && handle == going) || std::any_of(leaving.begin(), leaving.end(), [&](const Replica& r) { return r.handle == handle; }); }
    static bool alive(const mem::Memory& m, const Replica& r) noexcept {
        const auto f = read(m, r.chr);
        return f && f->handle == r.handle && f->ap > 0;
    }
    // The place of one that is gone, and with it its handle, is given to the next that the creator makes: another copy, or
    // the AC of a friend.
    void forget(uint64_t handle) {
        for (auto& r : made) if (r.handle == handle) { r.handle = mem::kNoHandle; r.chr = 0; }
        std::erase_if(leaving, [&](const Replica& r) { return r.handle == handle; });
        std::erase_if(fresh, [&](const Fresh& n) { return n.handle == handle; });
    }
    // The game leaves the ones that are shot down in their places. One that it has switched off is gone for the pilots: it gives
    // its place back. A wreck that can still be seen stays until places are short; then the oldest one goes.
    bool clearAway(const mem::Memory& m, uint64_t nowMs) {
        if (nowMs - swept < kSweepMs) return false;
        swept = nowMs;
        Replica* next{};
        const bool tight = freePlaces(m) < kTight;
        for (auto& r : made) {
            // Not by read(): what makes a living one may be gone from a wreck.
            const auto d = r.chr && r.there ? data(m, r.chr) : 0;
            uint64_t handle{};
            int32_t ap{};
            if (!d || !mem::get(m, r.chr + off::Chr_Handle, handle) || handle != r.handle || !mem::get(m, d + off::Data_Ap, ap) || ap > 0 || std::any_of(fresh.begin(), fresh.end(), [&](const Fresh& n) { return n.handle == r.handle; })) { r.down = r.off = 0; continue; }
            if (!r.down) r.down = nowMs;
            if (active(m, r.chr)) r.off = 0; else if (!r.off) r.off = nowMs;
            if ((r.off && nowMs - r.off >= kOffMs) || (tight && nowMs - r.down >= kWreckMs)) if (!next || r.down < next->down) next = &r;
        }
        if (!next) return false;
        stagger.giveBack(m, next->chr);
        if (!creator.remove(m, next->chr, nowMs)) return false;
        going = next->handle;
        return true;
    }
    // Takes the next one off the map that is to go although it stands.
    bool leave(const mem::Memory& m, uint64_t nowMs) {
        std::erase_if(leaving, [&](const Replica& r) { return !alive(m, r); });
        if (leaving.empty()) return false;
        stagger.giveBack(m, leaving.front().chr);
        if (!creator.remove(m, leaving.front().chr, nowMs)) return false;
        going = leaving.front().handle;
        leaving.erase(leaving.begin());
        return true;
    }
    void strengthen(const mem::Memory& m, const Foe& f, const Scale& s) {
        // One that is still there from the map before has what was given for as many pilots as there were then.
        const auto g = given.find(f.handle);
        const bool had = g != given.end() && g->second.npc == f.kind.npc && g->second.after == f.apBase;
        const bool row = byRow(m, f, s.durability, had);
        const auto base = had ? g->second.before : f.apBase, more = s.durability > 1.f ? int32_t(std::lround(base * s.durability)) : base;
        if (!row && (!had || f.ap > f.apBase - more)) {        // else it would fall for having less
            if (more == base) given.erase(f.handle); else given[f.handle] = {f.kind.npc, base, more};
            if (more != f.apBase) (void)setBaseAp(m, f, more);
        }
        if (s.stagger > 1.f) (void)stagger.raise(m, f, s.stagger);
    }
    // An AC. False: it does not go by a row.
    bool byRow(const mem::Memory& m, const Foe& f, float durability, bool had) {
        const auto chara = f.kind.chara < 0 ? -1 : PilotRows::of(m, f.chr);
        if (!(durability > 1.f) && !pilots.has(chara)) return false;
        const auto base = pilots.base(m, f, chara);
        const auto more = base ? durability > 1.f ? int32_t(std::lround(*base * durability)) : *base : 0;
        if (!base || !pilots.set(m, chara, more)) return false;
        if (had && more == f.apBase) return true;
        // Less: at once, before the game cuts it down to the new most. More: with the new most, fill(). One that came out when the row said more
        // already has it, as every AC is made whole; one that was there before has not, if it has no more than the parts give.
        if (const auto less = f.apBase - more; less > 0 && f.ap > less) if (const auto d = data(m, f.chr)) (void)mem::put(m, d + off::Data_Ap, f.ap - less);
        const auto owed = more > f.apBase ? more - f.apBase : more == f.apBase && more > *base && f.ap <= *base ? more - *base : 0;
        if (more == *base) given.erase(f.handle); else given[f.handle] = {f.kind.npc, *base, more, 0, owed, f.ap, chara, f.chr};
        return true;
    }
    void fill(const mem::Memory& m) {
        for (auto& [handle, g] : given) if (g.owed) if (const auto f = read(m, g.chr); f && f->handle == handle && f->ap > 0 && f->apBase == g.after && f->apMax == g.after) {
            if (f->ap > g.ap) g.owed = 0;                      // the game has given it
            else if (const auto d = data(m, f->chr); d && mem::put(m, d + off::Data_Ap, std::min(f->ap + g.owed, g.after))) g.owed = 0;
        }
    }
    // Beside the original (coop_foes_places.hpp). Without room for it there is none.
    void add(const mem::Memory& m, const Foe& f, const Scale& s, uint32_t number, uint32_t which) {
        const auto on = onMap(m, f);
        const auto who = places::whoOf(f.handle);
        const auto to = places::beside(who, on.position, StaggerRows::width(m, f.chr), which);
        known_ += places::spotOf(who, on.position) != nullptr;
        crowded_ += !to;
        if (to) jobs.push_back({on, s, number, which, *to});
    }
    static mem::Vec3 place(const Job& j) noexcept { return j.to; }
    unsigned known_{}, crowded_{};
};
}  // namespace ac6::coopfoes
