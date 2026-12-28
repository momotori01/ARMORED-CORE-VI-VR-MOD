#pragma once
// The start of a sortie of a squad. The game sets every pilot down at one and the same spot, each on his own PC. Here all but
// the host begin a little to the side of it, so that they see each other from the first moment, and nobody is inside of
// anybody. docs/coop_game_link.md
//
//   who     the seats of the lobby: the host stays, the second goes to the right, the third to the left, the fourth behind.
//           Every PC moves its own AC only. It works the places of those before it out as well, from the same map, so that
//           two do not take the same one when the first choice of somebody is no good.
//   where   on a floor like the one of the start (choose()). No such place: he begins where the game has put him, and the
//           friends are made once they are apart (Squadron::kTouch), as before.
//   how     every sortie begins with a short scene of the game's, in which the AC arrives. It plays at the place of the start,
//           whatever is done to the AC before, and leaves the AC there (tried in the game, 2026-12-26). So it is the scene that
//           is set aside: one place in its settings, written once, before its first picture. The AC and the camera of the scene
//           go with it, and nothing ever jumps.
//
// Nobody is moved who is alone, who goes on from a checkpoint, who begins in the air, or where there is no such scene.
// On the game's thread, with every write of the camera (camera_work.hpp). Not in the update of the own AC: that one begins only with
// the picture of the scene, too late (tried in the game, 2026-12-26). The camera is written all the time behind the loading picture as well.
#include "ac6_scene.hpp"
#include "coop_catch_up_native.hpp"
#include "coop_put_place.hpp"
#include "scene_step.hpp"
#include <array>
#include <mutex>
#include <string>

namespace ac6::coopaside {
using catchup::Vec3;
inline constexpr std::array<float, 2> kAway{13, 16};         // m from the start. Two medium ACs touch at 7.8 m, a friend is made from 9 m on
inline constexpr float kApart = 11;                          // m between two of the squad: legs touch below 8, a friend is shown from 9 on
inline constexpr float kLevel = 1, kStand = 1.5f;            // m: how far another floor may be above or below; how far under the feet one has to be
inline constexpr float kEye = 4, kRoom = 5.5f, kHead = 11;   // m: the middle of an AC, free beside it, free above its feet
inline constexpr float kFoe = 30, kAlly = 15;                // m to an enemy, to anybody else of the mission
inline constexpr unsigned kMost = 4;                         // pilots of a squad

enum class Why : uint8_t { good, nothing, step, steep, edge, low, tight, wall, gap, foe, ally, arrival, taken };
[[nodiscard]] constexpr const char* name(Why w) noexcept {
    constexpr const char* all[]{"good", "no floor", "step", "steep", "edge", "low", "tight", "wall", "gap", "enemy", "ally", "way in", "taken"};
    return all[size_t(w)];
}
// The way the game counts: at yaw 0 an AC looks along -z, and its right is -x (coop_put_place.hpp, heading()).
[[nodiscard]] inline Vec3 beside(const Vec3& from, float yaw, float right, float front, float away) noexcept {
    const float s = std::sin(yaw), c = std::cos(yaw), n = away / std::hypot(right, front);
    return {from.x + (-c * right - s * front) * n, from.y, from.z + (s * right - c * front) * n};
}
// Probe: optional<Floor> floor(top, depth); bool open(a, b); float foe(at), float ally(at): how far the nearest one is.
// `from`: the floor of the start. Is the place `to`, as high as `from`, one to begin at? If so, `to` is set on its floor.
// `in`: from where the AC comes in the scene of the arrival, seen from the place it comes to; {} when it only stands there.
template<class Probe> [[nodiscard]] Why judge(const Vec3& from, Vec3& to, const Vec3& in, Probe&& map) {
    const auto up = [](const Vec3& v, float y) { return Vec3{v.x, v.y + y, v.z}; };
    const auto floor = [&](float x, float z) { return map.floor(Vec3{x, from.y + kEye, z}, kEye + 3 * kLevel); };
    const auto level = [&](const catchup::Floor& f) { return std::fabs(f.y - from.y) <= kLevel; };
    const auto here = floor(to.x, to.z);
    if (!here) return Why::nothing;
    if (!level(*here)) return Why::step;
    if (here->steep) return Why::steep;
    to.y = here->y;
    if (map.foe(to) < kFoe) return Why::foe;
    if (map.ally(to) < kAlly) return Why::ally;
    constexpr float d = .7071f;
    constexpr std::array<std::array<float, 2>, 8> round{{{1, 0}, {d, d}, {0, 1}, {-d, d}, {-1, 0}, {-d, -d}, {0, -1}, {d, -d}}};
    for (const auto& r : round) {
        const auto f = floor(to.x + r[0] * kRoom, to.z + r[1] * kRoom);
        if (!f || !level(*f)) return Why::edge;
    }
    if (!map.open(up(to, 1), up(to, kHead))) return Why::low;
    for (const auto& r : round) for (const float y : {2.f, kEye, 8.f})
        if (!map.open(up(to, y), up({to.x + r[0] * kRoom, to.y, to.z + r[1] * kRoom}, y))) return Why::tight;
    // Nothing between the two, also not at the shoulders, and floor all the way: the friends are on the same side of everything.
    const float wx = to.x - from.x, wz = to.z - from.z, way = std::hypot(wx, wz);
    for (const float side : {-3.f, 0.f, 3.f}) for (const float y : {2.f, kEye, 8.f}) {
        const float ox = -wz / way * side, oz = wx / way * side;
        if (!map.open(up({from.x + ox, from.y, from.z + oz}, y), up({to.x + ox, to.y, to.z + oz}, y))) return Why::wall;
    }
    for (float at = 2; at < way; at += 2) {
        const auto f = floor(from.x + wx * at / way, from.z + wz * at / way);
        if (!f || !level(*f)) return Why::gap;
    }
    // Not through a roof or a wall, where the way in to the start itself is free.
    const auto clear = [&](const Vec3& at) { return map.open(up(at, kEye), {at.x + in.x, at.y + in.y + kEye, at.z + in.z}); };
    if (catchup::apart(in, {}) > 1 && clear(from) && !clear(to)) return Why::arrival;
    return Why::good;
}
struct Choice {
    std::optional<Vec3> to;                                    // the floor of the place, on the map
    std::array<Why, 14> looked{};                              // the way that kSides is gone through, for the log
    unsigned looks{};
};
inline constexpr std::array<std::array<float, 2>, 7> kSides{{{1, 0}, {-1, 0}, {0, -1}, {1, -1}, {-1, -1}, {1, 1}, {-1, 1}}};   // right, front
inline constexpr std::array<const char*, 7> kSideNames{"right", "left", "behind", "right behind", "left behind", "right ahead", "left ahead"};
// The place of the pilot in the seat `seat` (0: the host, who stays). The same on every PC: from the start's floor alone.
template<class Probe> [[nodiscard]] Choice choose(const Vec3& from, float yaw, const Vec3& in, unsigned seat, Probe&& map) {
    Choice c;
    std::array<Vec3, kMost> taken{};
    unsigned had = 0;
    if (!seat || seat >= kMost) return c;
    for (const float away : kAway) for (const auto& side : kSides) {
        Vec3 to = beside(from, yaw, side[0], side[1], away);
        auto why = Why::taken;
        if (std::none_of(taken.begin(), taken.begin() + had, [&](const Vec3& t) { return std::hypot(t.x - to.x, t.z - to.z) < kApart; })) why = judge(from, to, in, map);
        c.looked[c.looks++] = why;
        if (why != Why::good) continue;
        taken[had++] = to;
        if (had == seat) { c.to = to; return c; }
    }
    return c;
}

// The map of this moment: the ground of the catching up, and everybody whom the mission has placed.
class Around {
public:
    Around(const mem::Memory& m, catchup::Ground::Ray ray) : ground(m, ray, false) {
        const coopplace::Origin origin(m);
        for (const auto& f : coopfoes::enemies(m)) {
            const auto p = origin.map(f.position);
            (f.active && coopfoes::hostile(f.team) ? foes : allies).push_back({p.x, p.y, p.z});
        }
    }
    [[nodiscard]] bool works() const noexcept { return ground.works(); }
    [[nodiscard]] std::optional<catchup::Floor> floor(const Vec3& top, float depth) const { return ground.floor(top, depth); }
    [[nodiscard]] bool open(const Vec3& a, const Vec3& b) const { return ground.open(a, b); }
    [[nodiscard]] float foe(const Vec3& at) const noexcept { return nearest(foes, at); }
    [[nodiscard]] float ally(const Vec3& at) const noexcept { return nearest(allies, at); }
    [[nodiscard]] unsigned rays() const noexcept { return ground.rays; }
private:
    [[nodiscard]] static float nearest(const std::vector<Vec3>& all, const Vec3& at) noexcept {
        float best = 1e6f;
        for (const auto& v : all) best = std::min(best, catchup::apart(v, at));
        return best;
    }
    catchup::Ground ground;
    std::vector<Vec3> foes, allies;                            // on the map
};

// The scene of the arrival that is in play or about to be, and the place it plays at. CSRemoIns +0xB0 -> its settings; in those a matrix,
// whose last row is the place, and whether there is one at all. The game itself moves it when the origin of the world moves (0x1412043C0).
struct Arrival {
    static constexpr uint32_t kSettings = 0xB0, kRow = 0x50, kPlace = 0x80, kThere = 0x90;
    uintptr_t at{};                                            // where the place is written
    int32_t number{};
    bool cut{};                                                // its picture is on
    mem::Vec3 place{};                                         // in memory
    [[nodiscard]] static std::optional<Arrival> of(const mem::Memory& m) noexcept {
        namespace s = ac6::scene;
        const auto owner = mem::ptr(m, m.base() + s::rva::Remo), man = owner ? mem::ptr(m, owner + s::off::Remo_Man) : 0;
        uintptr_t type{};
        uint32_t flags{};
        uint64_t count{};
        if (!man || !mem::get(m, man, type) || type != m.base() + s::rva::RemoVtable || !mem::get(m, man + s::off::Man_Flags, flags) ||
            !mem::get(m, man + s::off::Man_List + 8, count) || !count) return {};
        const auto head = mem::ptr(m, man + s::off::Man_List), node = head ? mem::ptr(m, head) : 0, one = node ? mem::ptr(m, node + 0x10) : 0;
        Arrival a;
        a.cut = flags & s::kSceneCamera;
        if (!one || !mem::get(m, one, type) || type != m.base() + s::rva::InsVtable || !mem::get(m, one + s::off::Ins_Number, a.number) ||
            !s::opening(a.number)) return {};
        const auto settings = mem::ptr(m, one + kSettings);
        std::array<std::array<float, 4>, 4> rows{};
        uint8_t there{};
        if (!settings || !mem::get(m, settings + kThere, there) || there != 1 || !mem::get(m, settings + kRow, rows)) return {};
        for (int i = 0; i < 3; ++i) if (std::fabs(rows[i][0] * rows[i][0] + rows[i][1] * rows[i][1] + rows[i][2] * rows[i][2] - 1) > .01f || rows[i][3]) return {};
        a.place = {rows[3][0], rows[3][1], rows[3][2]};
        a.at = settings + kPlace;
        return rows[3][3] == 1 && std::isfinite(a.place.x + a.place.y + a.place.z) ? std::optional(a) : std::nullopt;
    }
    // From where the AC comes, seen from the place, at the heading `yaw`: out of the sky, sliding from behind, or it stands there (docs/mission_start.md).
    [[nodiscard]] Vec3 way(float yaw) const noexcept {
        return number == 200000 ? Vec3{0, 230, 0} : number == 200010 ? Vec3{} : beside({}, yaw, 0, -1, 60);
    }
    [[nodiscard]] bool put(const mem::Memory& m, const mem::Vec3& to) const noexcept { return std::isfinite(to.x + to.y + to.z) && mem::put(m, at, to); }
};

struct Plan {
    uint32_t load{};                                           // another number for every world
    int mission{};                                             // 0: none, the garage
    unsigned seat{}, crew{};                                   // 0 the host; how many went out together, 0 or 1: alone
    bool looks{}, all{};                                       // test runs: everything is worked out, nothing is moved; and how many of three find a place
};
enum class End : uint8_t { none, aside, stays, midway, late, air, noScene, noRoom, refused, looked };
[[nodiscard]] constexpr const char* name(End e) noexcept {
    constexpr const char* all[]{"none", "begins aside", "the host stays", "from the checkpoint, stays", "its picture was on already, stays",
                                "no floor under the start, stays", "no scene of the arrival, stays", "no room, stays", "the game did not take it, stays", "only looked"};
    return all[size_t(e)];
}
struct Report {
    End end{};
    Plan plan;
    Vec3 from, to;                                             // on the map
    float yaw{}, floor{};
    Choice choice;
    unsigned rays{};
    int scene{};                                               // which one it is
    bool cut{};                                                // its picture was on when it was moved
    uint64_t waited{};                                         // ms from the map to the scene
    float off{-1};                                             // m from the place when the scene was over, -1: not yet known
    bool stands{};                                             // and there is a floor under it
    int places{-1};                                            // Plan::all
    unsigned looks{};                                          // how often it was asked from the map on, and the longest time between two of them in ms
    uint64_t pause{};
};

// Test runs: from one mission to the next, to see at which of them a squad finds places. go(): from the garage; home(): from the mission.
class Tour {
public:
    enum class Do : uint8_t { nothing, go, home, over };
    static constexpr uint64_t kRest = 3000, kLook = 2500;   // ms in the garage and in play before anything is asked for
    explicit Tour(std::vector<int> all) : list(std::move(all)) {}
    [[nodiscard]] int mission() const noexcept { return next && next <= list.size() ? list[next - 1] : 0; }
    // In every picture. `garage`: it stands there. `plays`: a mission is in the pilot's hands. `told`: the start of this one is in the log.
    [[nodiscard]] Do step(bool garage, bool plays, bool told, uint64_t ms) noexcept {
        if (garage != wasGarage || plays != wasPlaying) wasGarage = garage, wasPlaying = plays, since = ms;
        if (!asked) asked = ms;
        if (garage && ms - since >= kRest && (next == 0 || left || ms - asked >= 20000)) {      // the second: the garage did not let it go
            if (next > list.size()) return Do::nothing;
            left = false, asked = ms;
            return ++next > list.size() ? Do::over : Do::go;
        }
        if (!garage && next) left = true;
        if (plays && ms - since >= kLook && (told || ms - since >= 20000) && ms - homeAt >= 5000) { homeAt = ms; return Do::home; }
        return Do::nothing;
    }
private:
    std::vector<int> list;
    size_t next{};
    bool wasGarage{}, wasPlaying{}, left{};
    uint64_t since{}, asked{}, homeAt{};
};

class Starter {
public:
    static constexpr uint64_t kWatch = 90000, kNone = 20000;   // ms: the longest scene; from the map until there is none at all
    static constexpr uint64_t kFresh = 100, kHitch = 1000;     // ms from the last look without the scene; the longest single picture of the game
    static constexpr float kNear = 20, kThere = 5;             // m from the AC to the place of the scene; from that to where the AC is when it is over
    // Every picture, any thread.
    void plan(const Plan& p) noexcept { const std::scoped_lock hold(lock); wanted = p; }
    [[nodiscard]] std::optional<Report> report() { const std::scoped_lock hold(lock); return std::exchange(said, std::nullopt); }
    // With every picture of the game, also while it loads: at least once between the scene and its first picture.
    void work(const mem::Memory& m, catchup::Ground::Ray ray, uint64_t ms) {
        const auto p = [&] { const std::scoped_lock hold(lock); return wanted; }();
        if (p.crew < 2 || !start::isMission(p.mission)) { load = 0; return; }        // alone nothing is even read
        if (p.load != load) { load = p.load; stage = Stage::waits; r = {}; mapAt = 0; missing = 0; askedAt = 0; }
        if (stage == Stage::over) return;
        if (stage == Stage::waits) r.plan = p;                  // the picture's thread may have been a little behind with the mission
        const auto me = mem::localPlayer(m);
        if (!me) return;
        if (stage == Stage::waits) wait(m, ray, me, ms); else watch(m, ray, me, ms);
    }
private:
    enum class Stage : uint8_t { waits, there, over };
    void tell(End e) {
        r.end = e, stage = Stage::over;
        const std::scoped_lock hold(lock);
        said = r;
    }
    [[nodiscard]] static Vec3 onMap(const mem::Memory& m, const mem::Vec3& p) noexcept {
        const auto on = coopplace::Origin(m).map(p);
        return {on.x, on.y, on.z};
    }
    void wait(const mem::Memory& m, catchup::Ground::Ray ray, uintptr_t me, uint64_t ms) {
        const auto before = std::exchange(askedAt, ms);
        const auto g = start::game(m);
        const auto world = mem::worldChrMan(m);
        if (!g || g->mission != r.plan.mission || !world || mem::getOr(m, world + scene::off::World_Map, ~0u) == ~0u) {   // the map is still coming
            if (g && world && g->mission == r.plan.mission) missing = ms;
            return;
        }
        if (g->savedMap != -1 && g->savedMission == g->mission) { tell(End::midway); return; }
        if (!mapAt) mapAt = ms;
        ++r.looks;
        if (before >= mapAt) r.pause = std::max(r.pause, ms - before);
        const auto scene = Arrival::of(m);
        if (!scene) {
            const auto any = scene::remo(m);                    // some missions have a scene of the story first
            if (any && any->active()) mapAt = ms; else if (ms - mapAt > kNone) tell(End::noScene);
            missing = ms;
            return;
        }
        // Usually it is there some 80 ms before its picture. When that has only just come on, the loading picture still covers it.
        // So it does when the scene and its picture came in one long picture of the game, right after a look without them.
        const bool sudden = before && before == missing && ms - before <= kHitch;
        if (scene->cut && !sudden && ms - missing > kFresh) { tell(r.scene ? End::air : End::late); return; }
        const auto at = coopplace::now(m, me);
        const auto yaw = coopplace::heading(m, me);
        if (!at || !yaw || std::hypot(at->x - scene->place.x, at->y - scene->place.y, at->z - scene->place.z) > kNear) return;
        const Around map(m, ray);
        if (!map.works()) return;
        r.scene = scene->number, r.cut = scene->cut, r.waited = ms - mapAt;
        r.from = onMap(m, scene->place), r.yaw = *yaw;
        const auto floor = map.floor({r.from.x, r.from.y + kEye, r.from.z}, kEye + kStand);
        if (!floor) return;                                     // in the air, or its ground is still coming
        r.floor = floor->y;
        if (!r.plan.seat) { tell(End::stays); return; }
        const Vec3 foot{r.from.x, floor->y, r.from.z}, in = scene->way(*yaw);
        r.choice = choose(foot, *yaw, in, r.plan.seat, map);
        r.rays = map.rays();
        if (r.plan.all) for (r.places = 0; r.places < int(kMost) - 1 && choose(foot, *yaw, in, unsigned(r.places) + 1, map).to;) ++r.places;
        if (!r.choice.to) { tell(End::noRoom); return; }
        r.to = {r.choice.to->x, r.choice.to->y + (r.from.y - floor->y), r.choice.to->z};
        if (r.plan.looks) { tell(End::looked); return; }
        if (!scene->put(m, coopplace::Origin(m).here(mem::Vec3{r.to.x, r.to.y, r.to.z}))) { tell(End::refused); return; }
        putAt = ms, stage = Stage::there;
    }
    // Where is the AC when the scene is over?
    void watch(const mem::Memory& m, catchup::Ground::Ray ray, uintptr_t me, uint64_t ms) {
        const auto s = scene::remo(m);
        if ((!s || s->active()) && ms - putAt < kWatch) return;
        const auto p = coopplace::now(m, me);
        if (!p) return;
        const auto at = onMap(m, *p);
        r.off = std::hypot(at.x - r.to.x, at.z - r.to.z);
        r.stands = catchup::Ground(m, ray, false).floor({at.x, at.y + kEye, at.z}, kEye + kStand).has_value();
        tell(r.off < kThere ? End::aside : End::refused);
    }

    std::mutex lock;                                           // of the next two
    Plan wanted;
    std::optional<Report> said;
    // The game's thread alone.
    Stage stage{Stage::over};
    uint32_t load{};
    Report r;
    uint64_t mapAt{}, putAt{}, askedAt{}, missing{};                      // missing: the last look at which the scene was not there yet
};
[[nodiscard]] inline std::string text(const Report& r) {
    char b[400];
    std::string t;
    std::snprintf(b, sizeof b, "Co-op start: %s. mission=%d pilot=%u of %u", name(r.end), r.plan.mission, r.plan.seat + 1, r.plan.crew);
    t = b;
    std::snprintf(b, sizeof b, " looks=%u pause=%llu ms", r.looks, static_cast<unsigned long long>(r.pause));
    t += b;
    if (!r.scene) return t;
    std::snprintf(b, sizeof b, " scene=%d after=%llu ms cut=%d from=%.1f,%.1f,%.1f floor=%.2f yaw=%.1f", r.scene, static_cast<unsigned long long>(r.waited), r.cut,
                  double(r.from.x), double(r.from.y), double(r.from.z), double(r.floor), double(r.yaw * 57.29578f));
    t += b;
    if (r.choice.to) {
        std::snprintf(b, sizeof b, " to=%.1f,%.1f,%.1f off=%.1f m stands=%d", double(r.to.x), double(r.to.y), double(r.to.z), double(r.off), r.stands);
        t += b;
    }
    for (unsigned i = 0; i < r.choice.looks; ++i) {
        std::snprintf(b, sizeof b, "%s %s %.0f: %s", i ? "," : " |", kSideNames[i % kSides.size()], double(kAway[i / kSides.size()]), name(r.choice.looked[i]));
        t += b;
    }
    if (r.places >= 0) { std::snprintf(b, sizeof b, " | places for %d of 3", r.places); t += b; }
    if (r.rays) { std::snprintf(b, sizeof b, " (%u rays)", r.rays); t += b; }
    return t;
}
}  // namespace ac6::coopaside
