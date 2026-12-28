#pragma once
// The game's side of coop_catch_up.hpp: what the add-on reads and writes for it. docs/coop_catch_up.md
//
//   Script   the running events of the mission's script. A condition of the game has a mark of its own, "taken as met" (+0x24),
//            that its group looks at before its result; the game writes it, too. Set on what an event asks of the player, the
//            event goes on by itself. No code is changed, and nothing stays: the condition is gone with the step.
//   Carrier  the own AC is put down by the function behind the script's own short warp, and the view turned by the one behind
//            the script's own command for it. The restart is what the menu's "yes" runs.
//   Ground   the map of the moment, by the game's own ray test, and where its enemies are: coop_catch_up_place.hpp asks it.
//
// Carrier and Ground: on the game's thread, in the update of the own AC (coopGameWork of coop_air.hpp). The script: at the
// head of the script system's own update (scripttask), which runs on another thread, now and then at the same time.
#include "ac6_mem.hpp"
#include "coop_catch_up.hpp"
#include "coop_foes_native.hpp"
#include "coop_origin.hpp"
#include "mission_progress.hpp"
#include "mission_start.hpp"
#include <atomic>
#include <numbers>

namespace ac6::catchup {
namespace rva {
inline constexpr uint32_t ScriptSystem = 0x4E12690;       // CSEmkSystem*: +0 and +8 are the heads of two lists of events
inline constexpr uint32_t ScriptRun = 0xA9F6A0;           // void(CSEmkSystem*, time*): runs the events of the first list and gives back those that are over
inline constexpr uint32_t EventVt = 0x387CFD0;            // an event of a script
inline constexpr uint32_t Place = 0x748CA0;               // void(ChrIns*, const float pos[4], const float rot[4], bool)
inline constexpr uint32_t View = 0xAFD9C0;                // void(float pitch, float yaw, bool, bool)
inline constexpr uint32_t Resume = 0xB003E0, Restart = 0xB00660;   // bool(): from the checkpoint, from the beginning
inline constexpr uint32_t Ray = 0x14AC0B0;                // bool(world, what, const float from[4], const float way[4], float hit[4], float normal[4], 4 more)
inline constexpr uint32_t Havok = 0x4E210F8;              // the manager of the physics*
}
namespace off {
inline constexpr uint32_t Script_Run = 0xB0;              // of the script system: its task at +0x88 calls the function that is written there
inline constexpr uint32_t Event_Next = 0xA8, Event_Number = 0x30, Event_First = 0x50, Event_Line = 0x60;
inline constexpr uint32_t Cond_Next = 0x10, Cond_Taken = 0x24;                  // Taken: bit 0 taken as, bit 1 met
inline constexpr uint32_t Chr_Warped = 0x364;
inline constexpr uint32_t Havok_World = 0x78, World_Physics = 0x10;
inline constexpr uint32_t AimTurn_Motion = 0x3BCA0;       // the motion that plays
}
// The conditions that look at what a player does in person.
struct Kind { uint32_t vt, judge; };
inline constexpr uint32_t kHitVt = 0x3877968;
inline constexpr std::array<Kind, 9> kPersonal{{
    {0x387BF20, 0xA93F20},   // in an area
    {0x3877540, 0xA84FD0},   // near something
    {0x38755E8, 0xA7DF40},   // has pressed the button there
    {kHitVt, 0xA86190},      // has hit something
    {0x3878E50, 0xA8A880},   // has an effect on him
    {0x3875E98, 0xA801B0},   // has damaged it
    {0x387B3C0, 0xA91A40},   // has destroyed a thing of the map
    {0x3878B30, 0xA89D60},   // has got into a system
    {0x3879F00, 0xA8D520},   // has locked on to it
}};
inline constexpr std::array<mem::Signature, 8> kSites{{
    {rva::ScriptRun, 16, {0x48, 0x8B, 0xC4, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x50}},
    {rva::Place, 16, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x8B, 0x89, 0x80, 0x00, 0x00, 0x00}},
    {rva::View, 16, {0x48, 0x83, 0xEC, 0x38, 0x48, 0x8B, 0x0D, 0xDD, 0x5F, 0x31, 0x04, 0x48, 0x85, 0xC9, 0x74, 0x14}},
    {rva::Resume, 16, {0x40, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x48, 0xC7, 0x44, 0x24, 0x28, 0xFE, 0xFF, 0xFF, 0xFF, 0x48}},
    {rva::Restart, 16, {0x40, 0x53, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0xC7, 0x44, 0x24, 0x28, 0xFE, 0xFF, 0xFF}},
    {0xA93F20, 16, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x80, 0x79, 0x29, 0x00, 0x48, 0x8D, 0x51, 0x38, 0x48, 0x89}},
    {rva::Ray, 16, {0x4C, 0x8B, 0xDC, 0x48, 0x83, 0xEC, 0x68, 0x48, 0x8B, 0x84, 0x24, 0xB8, 0x00, 0x00, 0x00, 0x49}},
    {0xA96490, 16, {0x80, 0x39, 0x00, 0x48, 0x8B, 0x41, 0x08, 0x7D, 0x2A, 0x48, 0x85, 0xC0, 0x74, 0x52, 0x66, 0x90}},
}};
// Another build of the game: the part stays off.
[[nodiscard]] inline bool fits(const mem::Memory& m) noexcept {
    for (const auto& s : kSites) if (!mem::matches(m, s)) return false;
    for (const auto& k : kPersonal) {
        uintptr_t judge{};
        if (!mem::get(m, m.base() + k.vt + 8, judge) || judge != m.base() + k.judge) return false;
    }
    return true;
}
[[nodiscard]] constexpr uint32_t firstNumber(int script) noexcept { return uint32_t(2100 + script / 100) * 1000000u + uint32_t(script % 100) * 10000u; }

// A place in the script system's own update, before its events run. No code is changed: the game reads there what to call.
namespace scripttask {
using Run = void (*)(void* system, void* time);
inline std::atomic<void (*)() noexcept> before{};
inline std::atomic<Run> theirs{};
inline void run(void* system, void* time) {
    if (const auto ours = before.load(std::memory_order_acquire)) ours();
    theirs.load(std::memory_order_acquire)(system, time);
}
// Ours is there, or is put there. False: no script system yet, or what is there is not the game's.
inline bool into(const mem::Memory& m) noexcept {
    const auto system = mem::ptr(m, m.base() + rva::ScriptSystem), ours = reinterpret_cast<uintptr_t>(&run);
    uintptr_t now{};
    if (!system || !mem::get(m, system + off::Script_Run, now)) return false;
    if (now == ours) return true;
    if (now != m.base() + rva::ScriptRun) return false;
    theirs.store(reinterpret_cast<Run>(now), std::memory_order_release);
    return mem::put(m, system + off::Script_Run, ours);
}
inline void out(const mem::Memory& m) noexcept {
    const auto system = mem::ptr(m, m.base() + rva::ScriptSystem);
    uintptr_t now{};
    if (system && mem::get(m, system + off::Script_Run, now) && now == reinterpret_cast<uintptr_t>(&run))
        (void)mem::put(m, system + off::Script_Run, m.base() + rva::ScriptRun);
}
}  // namespace scripttask

// Goes through the running events; f(event, number) until it says stop. The second list (+8) is of those that begin with the
// next update: other parts of the game put them there at any time, and nothing of them has run.
template<class F> inline void eachEvent(const mem::Memory& m, F&& f) {
    const auto system = mem::ptr(m, m.base() + rva::ScriptSystem);
    auto e = system ? mem::ptr(m, system) : 0;
    for (int k = 0; e && k < 2000; ++k, e = mem::ptr(m, e + off::Event_Next)) {
        uintptr_t vt{};
        int32_t number{};
        if (!mem::get(m, e, vt) || !mem::get(m, e + off::Event_Number, number)) break;
        if (vt == m.base() + rva::EventVt && !f(e, uint32_t(number))) return;
    }
}
// f(condition, its mark "taken as") for all that the event waits for now of what a player does in person.
template<class F> inline void eachPersonal(const mem::Memory& m, int script, uintptr_t e, F&& f) {
    auto c = mem::ptr(m, e + off::Event_First);
    for (int k = 0; c && k < 64; ++k, c = mem::ptr(m, c + off::Cond_Next)) {
        uintptr_t vt{};
        uint8_t taken{};
        if (!mem::get(m, c, vt) || !mem::get(m, c + off::Cond_Taken, taken)) break;
        const auto kind = std::find_if(kPersonal.begin(), kPersonal.end(), [&](const Kind& p) { return m.base() + p.vt == vt; });
        if (kind != kPersonal.end() && !(script == 680 && kind->vt == kHitVt)) f(c, taken);       // 680: work 58 counts everybody's hits there
    }
}
// The instruction the event goes on with: while it waits, the one after that. -1, before the first, counts as 0.
[[nodiscard]] inline uint16_t lineOf(const mem::Memory& m, uintptr_t e) noexcept {
    int32_t line{};
    return mem::get(m, e + off::Event_Line, line) ? uint16_t(std::clamp(line, 0, 60000)) : uint16_t(0);
}
// Which events of the row run, and where they are.
[[nodiscard]] inline std::vector<Now> lookAt(const mem::Memory& m, const Row& row) {
    std::vector<Now> all;
    const auto first = firstNumber(row.script);
    eachEvent(m, [&](uintptr_t e, uint32_t number) {
        if (number < first || number - first >= 5000 || !row.matters(int(number - first))) return true;
        Now n{uint16_t(number - first), lineOf(m, e)};
        if (row.isWay(n.event)) eachPersonal(m, row.script, e, [&](uintptr_t, uint8_t) { n.asks = true; });
        all.push_back(n);
        return all.size() < 400;
    });
    return all;
}
// What the events `wanted` of `script` ask of the player before the line told counts as met now. told(n, line): it was so for one that waits.
template<class Told> inline int takeAsMet(const mem::Memory& m, int script, std::span<const Want> wanted, Told&& told) {
    if (!script || wanted.empty()) return 0;
    int marks = 0;
    const auto first = firstNumber(script);
    eachEvent(m, [&](uintptr_t e, uint32_t number) {
        const auto want = std::find_if(wanted.begin(), wanted.end(), [&](const Want& w) { return first + w.event == number; });
        if (want == wanted.end()) return true;
        const auto line = lineOf(m, e);
        if (line >= want->line) return true;
        bool waits = false;
        eachPersonal(m, script, e, [&](uintptr_t c, uint8_t taken) {
            waits = true;
            if ((taken & 3) != 3 && mem::put(m, c + off::Cond_Taken, uint8_t(taken | 3))) ++marks;
        });
        if (waits) told(int(want->event), int(line));
        return true;
    });
    return marks;
}

// The wait until he has left a zone again: in the events `stay` it is not so yet. In the others the game judges by itself again.
inline void holdIn(const mem::Memory& m, int script, std::span<const uint16_t> stay) {
    const auto first = firstNumber(script);
    eachEvent(m, [&](uintptr_t e, uint32_t number) {
        if (number < first || number - first >= 5000) return true;
        const auto n = uint16_t(number - first);
        const auto out = ours::leaves(script, n);
        if (!out || lineOf(m, e) != out) return true;
        const bool hold = std::find(stay.begin(), stay.end(), n) != stay.end();
        eachPersonal(m, script, e, [&](uintptr_t c, uint8_t taken) {
            const auto to = hold ? uint8_t((taken & ~2) | 1) : (taken & 3) == 1 ? uint8_t(taken & ~1) : taken;
            if (to != taken) (void)mem::put(m, c + off::Cond_Taken, to);
        });
        return true;
    });
}

// All of it, once per update of the script system. How many conditions were taken as met.
class Marks {
public:
    static constexpr uint64_t kScan = 100;                    // ms between two looks at the running events
    int work(const mem::Memory& m, CatchUp& part, uint64_t ms) {
        const auto [script, wanted] = part.wanted();
        const int marks = takeAsMet(m, script, wanted, [&](int n, int line) { part.forced(n, line); });
        if (const auto stay = part.stays(); !stay.empty() || staying) holdIn(m, script, stay), staying = !stay.empty();
        if (ms >= scan) if (const auto row = part.watched()) scan = ms + kScan, part.running(row, lookAt(m, *row));
        return marks;
    }
private:
    uint64_t scan{};
    bool staying{};                                           // a wait may still bear our mark
};

// Whether a mark may be set down here for others: the AC stood on something for a moment.
class Footing {
public:
    bool step(const mem::Vec3& at, uint64_t ms) noexcept {
        if (!since || std::fabs(at.y - y) > .3f || ms < since) y = at.y, since = ms ? ms : 1;
        return ms - since >= 300;
    }
private:
    float y{};
    uint64_t since{};
};
// On the map (coop_origin.hpp), as every place of this part: the ways of the others, the marks, what is held. Only Ground
// and put() know where that is in this world.
[[nodiscard]] inline std::optional<mem::Vec3> whereIs(const mem::Memory& m, uintptr_t chr) noexcept {
    const coopplace::Origin origin(m);
    mem::Vec3 p{};
    const auto body = chr ? mem::module(m, chr, mem::off::Mod_Physics) : 0;
    if (!body || !mem::get(m, body + mem::off::Phys_Position, p) || !std::isfinite(p.x + p.y + p.z)) return {};
    return origin.map(p);
}
// Shot down and waiting for a friend: the co-op holds the AP at 1 then (coop_down_native.hpp).
[[nodiscard]] inline bool isDown(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto d = chr ? coopfoes::data(m, chr) : 0;
    int32_t ap{};
    return d && mem::get(m, d + coopfoes::off::Data_Ap, ap) && ap <= 1;
}
// In a quick boost or an assault boost, by the motion that plays (docs/ac6_memory_map.md).
[[nodiscard]] constexpr bool boosting(int32_t motion) noexcept {
    const int32_t n = motion >= 100000 && motion < 200000 ? motion - 100000 : motion;
    return (n >= 22700 && n < 22900) || (n >= 26800 && n < 26900);
}
[[nodiscard]] inline bool isBoosting(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto turn = chr ? mem::module(m, chr, mem::off::Mod_AimTurn) : 0;
    int32_t motion{};
    return turn && mem::get(m, turn + off::AimTurn_Motion, motion) && boosting(motion);
}
// How things stand here, for step(). `still`: a scene, a load, or no AC of the player's own.
[[nodiscard]] inline Facts factsOf(const progress::State& s, uint64_t self, bool still, const std::optional<mem::Vec3>& at, bool ground) noexcept {
    Facts f;
    f.self = self, f.mission = s.mission, f.attempt = s.attempt, f.load = s.load;
    f.place = s.checkpoint ? s.place : -1;
    f.running = s.loaded && s.running && s.outcome == progress::Outcome::open && s.mission != progress::garage;
    f.script = f.running ? s.script : 0;
    f.resumed = s.start == progress::Start::checkpoint, f.lost = s.outcome == progress::Outcome::failed;
    f.scene = still, f.ground = ground, f.won = s.outcome == progress::Outcome::succeeded, f.loading = !s.loaded;
    if (at) f.at = Vec3{at->x, at->y, at->z};
    return f;
}

// The game has been asked for the mission it is in once more, by the pilot or by Carrier: about half a second before the world goes. "From the
// checkpoint" keeps it, "again" takes it away before that (mission_progress.hpp).
[[nodiscard]] inline Again asksOf(const mem::Memory& m, const progress::State& s) noexcept {
    const auto g = start::game(m);
    if (!g || s.mission == progress::garage || g->request != s.mission) return Again::no;
    return g->savedMission == g->mission && g->savedMap != -1 ? Again::checkpoint : Again::beginning;
}

// What the map says now, for choose(). The game asks its ground the same way: 0x48, straight down (0x1411F599D).
class Ground {
public:
    using Ray = bool (*)(void*, uint32_t, const float*, const float*, float*, float*, void*, void*, void*, void*);
    static constexpr uint32_t kMap = 0x48;
    static constexpr float kFlat = .6f;                       // the least of a floor's normal that is up
    Ground(const mem::Memory& m, Ray ray, bool withFoes = true) : ray(ray), origin(m) {
        const auto man = mem::ptr(m, m.base() + rva::Havok);
        world = man ? mem::ptr(m, man + off::Havok_World) : 0;
        if (world && !mem::ptr(m, world + off::World_Physics)) world = 0;
        if (world && withFoes) for (const auto& f : coopfoes::enemies(m)) if (f.active && coopfoes::hostile(f.team)) {
            const auto p = origin.map(f.position);
            foes.push_back({p.x, p.y, p.z});
        }
    }
    [[nodiscard]] bool works() const noexcept { return world && ray; }
    [[nodiscard]] std::optional<Floor> floor(const Vec3& top, float depth) const {
        std::array<float, 8> hit{};
        if (!cast(top, {0, -depth, 0}, hit)) return {};
        return Floor{hit[1], hit[5] < kFlat};
    }
    [[nodiscard]] bool open(const Vec3& a, const Vec3& b) const {
        std::array<float, 8> hit{};
        return apart(a, b) < .01f || !cast(a, {b.x - a.x, b.y - a.y, b.z - a.z}, hit);
    }
    [[nodiscard]] float foe(const Vec3& at) const noexcept {
        float best = 1e6f;
        for (const auto& f : foes) best = std::min(best, apart(f, at));
        return best;
    }
    mutable unsigned rays{};
private:
    bool cast(const Vec3& from, const Vec3& way, std::array<float, 8>& out) const {
        if (!works()) return false;
        const auto start = origin.here(mem::Vec3{from.x, from.y, from.z});
        alignas(16) const float a[4]{start.x, start.y, start.z, 1}, w[4]{way.x, way.y, way.z, 0};
        alignas(16) float hit[4]{}, normal[4]{};
        ++rays;
        if (!ray(reinterpret_cast<void*>(world), kMap, a, w, hit, normal, nullptr, nullptr, nullptr, nullptr)) return false;
        const auto met = origin.map({hit[0], hit[1], hit[2]});
        out = {met.x, met.y, met.z, hit[3], normal[0], normal[1], normal[2], normal[3]};
        return std::isfinite(met.x + met.y + met.z);
    }
    Ray ray;
    coopplace::Origin origin;
    uintptr_t world{};
    std::vector<Vec3> foes;                                    // on the map
};

class Carrier {
public:
    struct Calls {
        void (*place)(void*, const float*, const float*, bool){};
        void (*view)(float, float, bool, bool){};
        bool (*resume)(){};
        bool (*restart)(){};
        Ground::Ray ray{};
        [[nodiscard]] static Calls of(const mem::Memory& m) noexcept {
            const auto at = [&]<class F>(F& f, uint32_t site) { f = reinterpret_cast<F>(m.base() + site); };
            Calls c;
            at(c.place, rva::Place), at(c.view, rva::View), at(c.resume, rva::Resume), at(c.restart, rva::Restart), at(c.ray, rva::Ray);
            return c;
        }
    };
    explicit Carrier(Calls c) : calls(c) {}
    // A restart is asked for until the game does it: who stays behind plays in another world than his friends. After kAsks ms less often.
    static constexpr uint64_t kAsks = 10000, kLater = 3000;
    static constexpr uint64_t kLook = 250, kTry = 500, kHold = 8000;   // ms between two looks for a place, two tries to begin again; the map may take to be there
    struct Report { int marks{}; std::optional<Move> moved; Again began{}; bool inside{}, none{}; size_t spots{}; };
    // Once per update of the own AC `player`.
    Report work(const mem::Memory& m, CatchUp& part, uintptr_t player, uint64_t ms) {
        Report r;
        if (const auto ask = part.again(); ask == Again::no) since = 0;
        else {
            if (!since) since = ms;
            const auto g = start::game(m);
            if (g && g->request == -1 && ms >= next) {
                next = ms + (ms - since < kAsks ? kTry : kLater);
                const bool kept = ask == Again::checkpoint && g->savedMission == g->mission && g->savedMap != -1;
                if (kept ? calls.resume() : calls.restart()) r.began = kept ? Again::checkpoint : Again::beginning, part.begun(), since = 0;
                return r;                                     // the world goes down now
            }
        }
        const auto at = whereIs(m, player);
        if (!at) { held.reset(); return r; }
        if (held) keepUp(m, player, {at->x, at->y, at->z}, ms);
        if (ms < look) return r;
        if (const auto need = part.need(); need.asked) {
            look = ms + kLook;
            const Ground map(m, calls.ray);
            if (!map.works()) return r;
            r.spots = need.spots.size();
            if (isInside(need, map)) part.settled({}), r.inside = true;
            else if (const auto to = choose(need, map); to && put(m, player, *to)) {
                part.settled(to), r.moved = to;
                if (to->blind) held = to, heldUntil = ms + kHold;
            } else r.none = true;
        }
        return r;
    }
    // Put down where this PC had no map yet: back to the place until there is a floor, should he fall through.
    void keepUp(const mem::Memory& m, uintptr_t player, const Vec3& at, uint64_t ms) {
        const bool gone = std::hypot(at.x - held->at.x, at.z - held->at.z) > 60 || ms >= heldUntil;
        if (!gone && at.y < held->at.y - 10) {
            auto again = *held;
            again.turn = false;
            (void)put(m, player, again);
            return;
        }
        const Ground map(m, calls.ray, false);
        if (gone || map.floor({held->at.x, held->at.y + room::kEye, held->at.z}, room::kEye + room::kStep)) held.reset();
    }
    bool put(const mem::Memory& m, uintptr_t player, const Move& to) {
        uint8_t was{};
        if (!player || !mem::get(m, player + off::Chr_Warped, was)) return false;
        const auto body = mem::module(m, player, mem::off::Mod_Physics);
        std::array<float, 4> q{};
        if (!body || !mem::get(m, body + mem::off::Phys_Orientation, q)) return false;
        // An AC at yaw 0 looks along -z, the view at yaw 0 along +z.
        constexpr float pi = std::numbers::pi_v<float>;
        const float own = to.turn ? std::remainder(to.yaw + pi, 2 * pi) : std::remainder(2 * std::atan2(q[1], q[3]), 2 * pi);
        const auto there = coopplace::Origin(m).here(mem::Vec3{to.at.x, to.at.y, to.at.z});
        alignas(16) const float at[4]{there.x, there.y, there.z, 1}, turn[4]{0, own, 0, 0};
        calls.place(reinterpret_cast<void*>(player), at, turn, true);
        (void)mem::put(m, player + off::Chr_Warped, uint8_t(was | 2));
        if (to.turn) calls.view(0, to.yaw, true, false);
        return true;
    }
private:
    Calls calls;
    uint64_t since{}, next{}, look{}, heldUntil{};             // since: a restart is asked for
    std::optional<Move> held;
};
}  // namespace ac6::catchup
