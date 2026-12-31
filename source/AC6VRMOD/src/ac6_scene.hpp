#pragma once
// What the game is showing right now, from game memory (AC6 1.09.0.0). Read only.
// Evidence and what is still unconfirmed: docs/body_camera.md, "場面の判定".
//
// Any thread: every value is a racy snapshot. A pointer or a vtable that does not
// fit makes the whole reading "unknown", and scene_step.hpp starts nothing on that.
#include "ac6_mem.hpp"
#include "mission_start.hpp"
#include "scene_step.hpp"
#include <algorithm>
#include <array>
#include <string_view>

namespace ac6::scene {

namespace rva {
    constexpr uint32_t Remo       = 0x4E17A80;  // CSRemo* (static): the real-time cutscenes
    constexpr uint32_t RemoVtable = 0x3A3E818;  // CSRemoMan
    constexpr uint32_t InsVtable  = 0x3A3D098;  // CSRemoIns: one cutscene in play
    constexpr uint32_t PlayVtable = 0x423E968;  // its RemoPlayerImpl, which goes through the cuts
    constexpr uint32_t ActVtable  = 0x3A216F0;  // what plays one character in one cut
    constexpr uint32_t YesNoVtable= 0x3A216A8;  // a setting of it that is yes or no
    constexpr uint32_t DataVtable = 0x38067B8;  // CSChrDataModule
    constexpr uint32_t Menu       = 0x4E15530;  // CSMenuMan* (static)
    constexpr uint32_t MenuVtable = 0x38F2E88;  // CSMenuMan
    constexpr uint32_t Movie      = 0x4F2ECF8;  // CSMovie* (static): the bk2 films
    constexpr uint32_t MovieVtable= 0x3B4A188;  // CSMovie
    constexpr uint32_t FilmVtable = 0x3B4B438;  // CSMovieIns
}
namespace off {
    constexpr uint32_t Remo_Man   = 0x08;       // CSRemoMan*
    constexpr uint32_t Man_Step   = 0x40;       // int, -1 none, 1 waiting for a scene, 4 playing
    constexpr uint32_t Man_List   = 0xB0;       // the cutscenes in play: a list, its head node first, then how many
    constexpr uint32_t Man_Last   = 0x14C;      // int, the number of the one before, -1 until one has run
    constexpr uint32_t Man_Flags  = 0x150;      // the two bits below
    constexpr uint32_t Ins_Number = 0xB8;       // int in CSRemoIns: s10_00_0020 is 10000020
    constexpr uint32_t Ins_Play   = 0xC0;       // RemoPlayer*, its +8 is the RemoPlayerImpl
    constexpr uint32_t Play_Cuts  = 0x260;      // the array of the cuts
    constexpr uint32_t Play_Count = 0x278;      // int, and the number of the cut in play behind it (exe+0x32443D0), -1 before the first
    constexpr uint32_t Play_First = 0x354;      // int, the cut it begins with (exe+0x3296FD4)
    constexpr uint32_t Cut_Acts   = 0x20;       // the array of its actors, camera and lights: begin, end
    constexpr uint32_t Cut_Number = 0x68;       // int
    constexpr uint32_t Act_Name   = 0xB0;       // -> the name of the resource, wide (exe+0x3241070)
    constexpr uint32_t Act_Itself = 0x3A8;      // its setting "useIngameIns" (exe+0x11B13FC): vtable, and the value at +0x21 (exe+0x11B880B)
    constexpr uint32_t Data_Ap    = 0x278;      // int
    constexpr uint32_t Menu_Pause = 0x70;       // bit 0 while the pause menu stands (7 on its first page, 1 below)
    constexpr uint32_t Movie_Film = 0xF0;       // CSMovieIns* playing on the screen or in a menu, null without one
    constexpr uint32_t Film_Step  = 0x40;       // int, the steps are named in the executable: 5 Init_Play, 6 Wait_Play, 7 Finish_Play
    constexpr uint32_t Film_Name  = 0xC8;       // wide string: +0x08 the text or its pointer, +0x18 length, +0x20 capacity
    constexpr uint32_t Film_Busy  = 0x168;      // byte, what the game itself asks for "is a film playing" (exe+0x16EE560)
    constexpr uint32_t World_Map  = 0xA5B4;     // the map the local AC stands in, -1 until 1 to 5 s after it was built
}
constexpr uint32_t kSceneActive = 1u << 0;  // from the prologue to the end of the epilogue (exe+0x11F12B0)
constexpr uint32_t kSceneCamera = 1u << 1;  // every camera getter returns the scene's camera (exe+0x11F0500)
constexpr int32_t kLastStep = 8;
// The garage's own map. GameMan's number of the mission is not enough: back from AC TEST it stays 9100
// (2026-12-23), and only the request, for half a second, says 9001. AC TEST is map 0x5A0000.
constexpr uint32_t kGarageMap = 0x000A0000;

// The cutscenes that show the player's own AC, 55 of 73, taken from the game's own cutscene files. In all others there is no seat to
// sit in; in these, only where the AC plays itself (OwnCut).
constexpr std::array<int32_t, 55> kOwnAc{
    100000, 200000, 200010, 200011, 200012, 210000, 210001, 220000, 220001, 230000, 230100, 240000, 240100, 240200,
    240300, 240400, 240500, 250000, 250010, 250020, 3200010, 3400010, 3400020, 3600040, 3600050, 10000010, 10000015,
    10000020, 10100010, 20200010, 20200020, 20200030, 20200040, 20200050, 20300000, 30000000, 30000010, 30000020,
    30000030, 30000040, 41000010, 41000020, 41000030, 41000050, 41000060, 41000070, 41100000, 41100010, 41100030,
    50300010, 50400010, 50400020, 50400030, 50400040, 50500000,
};
[[nodiscard]] constexpr bool showsOwnAc(int32_t cutscene) noexcept {
    return std::binary_search(kOwnAc.begin(), kOwnAc.end(), cutscene);
}
// The seconds in which the AC arrives for a sortie (200000 to 200012, scene::opening) are seen from the seat. false: from outside, as the game has them.
constexpr bool kOpeningsFromSeat = true;
// Which of them may be seen from the seat.
[[nodiscard]] constexpr bool fromSeat(int32_t cutscene, bool openings = kOpeningsFromSeat) noexcept {
    return showsOwnAc(cutscene) && (cutscene/100 != 2000 || openings);
}

// The garage launch always uses the original camera. Landing on the
// battlefield uses the real AC as before, independent of this option.
inline constexpr int32_t kGarageLaunch = 100000;
// Nothing to see from the seat in all its five cuts with the AC (236): the next part of the map stands 2.6 km away, and the game's
// camera looks the other way. scene_step.hpp, Stage, would find that out too, but 3 s later and in the middle of a cut.
inline constexpr int32_t kEmptyStage = 41100010;
[[nodiscard]] constexpr bool mayUseCopy(int32_t n) noexcept {
    return n!=kGarageLaunch && n!=kEmptyStage && n/100!=2000 && showsOwnAc(n);
}

// The state of the cutscene player. Empty when it cannot be read.
struct Remo {
    int32_t step{};
    uint32_t flags{};
    int32_t number{};       // of the cutscene in play, 0 without one or when it cannot be read
    [[nodiscard]] bool active() const noexcept { return flags & kSceneActive; }
    [[nodiscard]] bool camera() const noexcept { return flags & kSceneCamera; }
};
[[nodiscard]] inline std::optional<Remo> remo(const mem::Memory& m) noexcept {
    const auto owner = mem::ptr(m, m.base() + rva::Remo);
    const auto man = owner ? mem::ptr(m, owner + off::Remo_Man) : 0;
    uintptr_t vtable{};
    Remo r;
    if (!man || !mem::get(m, man, vtable) || vtable != m.base() + rva::RemoVtable ||
        !mem::get(m, man + off::Man_Step, r.step) || !mem::get(m, man + off::Man_Flags, r.flags) ||
        r.step < -1 || r.step > kLastStep) return {};
    // As the game itself looks it up (exe+0x11F0980).
    if (uint64_t count{}; r.active() && mem::get(m, man + off::Man_List + 8, count)) {
        if (!count) r.number = mem::getOr(m, man + off::Man_Last, 0);
        else {
            const auto head = mem::ptr(m, man + off::Man_List), node = head ? mem::ptr(m, head) : 0;
            const auto one = node ? mem::ptr(m, node + 0x10) : 0;
            if (one) r.number = mem::getOr(m, one + off::Ins_Number, 0);
        }
        if (r.number < 0 || r.number > 99999999) r.number = 0;
    }
    return r;
}
// Whether the own AC is in the cut that plays, itself. The game tells the actor by its name (exe+0x11B3D8F), and in the files it stays from the
// first to the last picture of every cut that has it. But only the openings of the sorties (200000 to 200012) let the character of the game play
// it: there the cutscene moves the PlayerIns, and the seat with it. In the other 51 it builds a copy, moves and draws that, and the PlayerIns stands
// where it was: seen from the seat, one's own arms and plates went past in front of a cabin that stood still (100000, 42o, 2026-12-25).
// A copy, or what cannot be read, is no AC to sit in, unless `fits` says that the pilot can sit in that copy (scene_copy.hpp).
class OwnCut {
public:
    using Fits = bool (*)(const mem::Memory&, uintptr_t act) noexcept;
    static constexpr unsigned kLost = 30;     // readings. A copy that does not fit any more for so long is not sat in; for less, the seat rests where it was
private:
    uintptr_t ins{}, me{};
    unsigned lost{};
    bool copied{};      // `me` moves a copy. Kept when it cannot be read any more: at the end of a cutscene the stage goes a moment before the view
    int32_t scene{}, number{-1};
    bool gone{true};
    static constexpr std::u16string_view kName = u"c0000_0000";
    [[nodiscard]] bool itself(const mem::Memory& m, uintptr_t act) noexcept {
        uintptr_t vtable{}, kind{};
        uint8_t yes{};
        if (!mem::get(m, act, vtable) || vtable != m.base() + rva::ActVtable || !mem::get(m, act + off::Act_Itself, kind) ||
            kind != m.base() + rva::YesNoVtable || !mem::get(m, act + off::Act_Itself + 0x21, yes) || yes > 1) return false;
        copied = !yes;
        return yes;
    }
    // Its actor in the cut, 0 without one. Empty: a list in the middle of a change, or not what it should be.
    [[nodiscard]] static std::optional<uintptr_t> actor(const mem::Memory& m, uintptr_t cut, int32_t n) noexcept {
        int32_t own{};
        std::array<uintptr_t, 2> span{};
        if (!cut || !mem::get(m, cut + off::Cut_Number, own) || own != n || !mem::get(m, cut + off::Cut_Acts, span) ||
            span[1] <= span[0] || (span[1] - span[0]) % 8 || span[1] - span[0] > 8*1024) return {};
        for (auto at = span[0]; at < span[1]; at += 8) {
            const auto act = mem::ptr(m, at);
            uintptr_t vtable{};
            if (!act || !mem::get(m, act, vtable)) return {};
            if (vtable != m.base() + rva::ActVtable) continue;
            std::array<char16_t, 11> name{};
            uintptr_t text{};      // into the loaded file, whose records are only aligned to 4 (exe+0x3250700): no mem::ptr
            if (!mem::get(m, act + off::Act_Name, text) || text < 0x10000 || !mem::get(m, text, name)) return {};
            if (!name[10] && std::u16string_view{name.data(), 10} == kName) return act;
        }
        return uintptr_t{0};
    }
    [[nodiscard]] bool still(const mem::Memory& m, Fits fits) noexcept {
        if (!me) return gone;
        if (itself(m, me)) lost = 0, gone = false;
        else if (fits && fits(m, me)) lost = 0, gone = false;
        else if (!gone && fits && ++lost > kLost) gone = true;
        return gone;
    }
public:
    // The actor of the cut that plays, if it moves a copy. 0: none, or the AC plays itself.
    [[nodiscard]] uintptr_t copy() const noexcept { return copied ? me : 0; }
    // While a cutscene plays; `which`, `own`: its number as the reader has it, 0 while it cannot be read, and whether it has the own AC at all.
    // The cut is looked through once, then only its number is read, and the setting of its actor until that says yes. What cannot be read leaves
    // the last answer: at the end the game takes the cutscene off its list (exe+0x11F1997) a moment before it lets go of the camera (exe+0x11F21FD).
    [[nodiscard]] bool away(const mem::Memory& m, int32_t which, bool own, Fits fits = nullptr) noexcept {
        const auto owner = mem::ptr(m, m.base() + rva::Remo), man = owner ? mem::ptr(m, owner + off::Remo_Man) : 0;
        if (!which || !man || !mem::getOr(m, man + off::Man_List + 8, uint64_t{0})) return gone;
        if (which != scene) {
            scene = which;
            ins = me = 0;
            lost = 0;
            copied = false;
            number = -1;
            gone = true;
        }
        if (!own) return gone = false;
        const auto head = mem::ptr(m, man + off::Man_List), node = head ? mem::ptr(m, head) : 0;
        const auto one = node ? mem::ptr(m, node + 0x10) : 0;
        uintptr_t vtable{};
        if (!one || !mem::get(m, one, vtable) || vtable != m.base() + rva::InsVtable) return gone;
        if (one != ins) {
            ins = one;
            me = 0;
            copied = false;
            number = -1;
            gone = true;
        }
        const auto box = mem::ptr(m, one + off::Ins_Play), play = box ? mem::ptr(m, box + 8) : 0;
        std::array<int32_t, 2> now{};      // how many, which
        if (!play || !mem::get(m, play, vtable) || vtable != m.base() + rva::PlayVtable || !mem::get(m, play + off::Play_Count, now)) return gone;
        if (now[1] < 0) now[1] = mem::getOr(m, play + off::Play_First, -1);
        if (now[0] <= 0 || now[0] > 64 || now[1] < 0 || now[1] >= now[0]) return gone;
        if (now[1] == number) return still(m, fits);
        const auto cuts = mem::ptr(m, play + off::Play_Cuts);
        if (const auto a = actor(m, cuts ? mem::ptr(m, cuts + 8*uintptr_t(now[1])) : 0, now[1])) {
            number = now[1];
            me = *a;
            lost = 0;
            copied = false;
            gone = !me || !(itself(m, me) || (fits && fits(m, me)));
        }
        return gone;
    }
};
// AP of a character. The value alone, for "it went down": 0 and below count as unread.
[[nodiscard]] inline std::optional<int> armour(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto data = mem::module(m, chr, mem::off::Mod_Data);
    uintptr_t vtable{};
    int32_t ap{};
    if (!data || !mem::get(m, data, vtable) || vtable != m.base() + rva::DataVtable ||
        !mem::get(m, data + off::Data_Ap, ap) || ap <= 0 || ap > 10000000) return {};
    return ap;
}

[[nodiscard]] constexpr std::u16string_view filmName(std::u16string_view path) noexcept {
    const auto slash = path.find_last_of(u"/\\:");
    return slash == path.npos ? path : path.substr(slash + 1);
}
[[nodiscard]] constexpr bool numberedFilm(std::u16string_view path) noexcept {
    const auto name = filmName(path), stem = name.substr(0, name.find(u'.'));
    return !stem.empty() && stem.find_first_not_of(u"0123456789") == stem.npos;
}
// Is this one of the story's films? They are named after their scene, "s10_00_0020_cut0010_00.bk2". All others
// (numbers: help, briefings, trailers; menu_monitor_noise) run inside a menu and are part of its picture. Group 00 is
// shared by all missions and lies over the real scene: the "COMBAT MODE ACTIVE" of every sortie. It stays in stereo.
// Two cutscenes fill the screen with a film that has only a number for a name: `cut`, the cutscene's camera is on.
[[nodiscard]] constexpr bool storyFilm(std::u16string_view path, bool shared = false, bool cut = false) noexcept {
    if (cut && numberedFilm(path)) return true;
    const auto name = filmName(path);
    return name.size() > 3 && (name[0] == u's' || name[0] == u'S') && name[1] >= u'0' && name[1] <= u'9' &&
           name[2] >= u'0' && name[2] <= u'9' && name[3] == u'_' && (shared || name[1] != u'0' || name[2] != u'0');
}
// What the film on the screen is: one of the story, or one of the help that plays in a window of a mission. Anything that
// cannot be read counts as "no film".
enum class Film : uint8_t { none, story, guide };
[[nodiscard]] inline Film playing(const mem::Memory& m, bool shared = false, bool cut = false) noexcept {
    const auto movie = mem::ptr(m, m.base() + rva::Movie);
    uintptr_t vtable{};
    if (!movie || !mem::get(m, movie, vtable) || vtable != m.base() + rva::MovieVtable) return Film::none;
    const auto one = mem::ptr(m, movie + off::Movie_Film);
    int32_t step{};
    if (!one || !mem::get(m, one, vtable) || vtable != m.base() + rva::FilmVtable ||
        !mem::getOr(m, one + off::Film_Busy, uint8_t{0}) || !mem::get(m, one + off::Film_Step, step) || step < 5 || step > 7) return Film::none;
    uint64_t length{}, capacity{};
    if (!mem::get(m, one + off::Film_Name + 0x18, length) || !mem::get(m, one + off::Film_Name + 0x20, capacity) ||
        length < 4 || length > capacity || capacity > 1024) return Film::none;
    const auto text = capacity < 8 ? one + off::Film_Name + 0x08 : mem::ptr(m, one + off::Film_Name + 0x08);
    // The end is enough: folder and extension vary, the longest name has 26 letters and ".bk2".
    std::array<char16_t, 48> tail{};
    const auto n = std::min<uint64_t>(length, tail.size());
    if (!text || !m.read(text + (length - n) * 2, tail.data(), n * 2)) return Film::none;
    const std::u16string_view name{tail.data(), size_t(n)};
    return storyFilm(name, shared, cut) ? Film::story : numberedFilm(name) ? Film::guide : Film::none;
}
[[nodiscard]] inline bool film(const mem::Memory& m, bool shared = false, bool cut = false) noexcept {
    return playing(m, shared, cut) == Film::story;
}

// The pause menu of a mission. Not set by the garage's menus. Unreadable counts as not paused.
[[nodiscard]] inline bool paused(const mem::Memory& m) noexcept {
    const auto menu = mem::ptr(m, m.base() + rva::Menu);
    uintptr_t vtable{};
    return menu && mem::get(m, menu, vtable) && vtable == m.base() + rva::MenuVtable &&
           (mem::getOr(m, menu + off::Menu_Pause, uint32_t{0}) & 1);
}

// What the reader gives: the reading, and what the game was asked for (mission_start.hpp). Kept apart, so that the
// display, which includes scene_step.hpp, stays free of game memory.
struct Sight : Reading {
    std::optional<start::Game> game;
};
[[nodiscard]] inline Sight read(const mem::Memory& m, bool sharedFilms = false) noexcept {
    Sight r;
    const auto scene = remo(m);
    uintptr_t world{};
    if (!scene || !mem::get(m, m.base() + mem::rva::WorldChrMan, world) || (world && !mem::plausible(world))) return r;
    r.known = true;
    r.scene = scene->active();
    r.cut = scene->camera();
    r.cutscene = scene->number;
    r.own = fromSeat(scene->number);
    r.paused = paused(m);
    const auto seen = playing(m, sharedFilms, r.cut);
    r.film = seen == Film::story;
    r.guide = seen == Film::guide;
    r.game = start::game(m);
    if (r.game && r.game->mission >= start::firstMission) r.mission = r.game->mission;
    const auto chr = mem::localPlayer(m);
    // The AC is taken down with its map and built again with the next one. Between two
    // maps, and before the first, there is no WorldChrMan either.
    r.loading = !chr;
    if (!chr) return r;
    // WorldChrMan has a map for the AC 1 to 5 s after it built the AC (2026-12-23, mission 2010: 4.6 s). Until then the
    // game shows its loading picture, and behind it is a sky without ground.
    const auto map = world ? mem::getOr(m, world + off::World_Map, 0u) : 0u;
    r.placed = map != ~0u;
    if (map == kGarageMap) r.mission = start::garage;
    r.control = mem::padDriven(m, mem::chrCtrl(m, chr)).value_or(false);
    r.ap = armour(m, chr);
    return r;
}

// The version check once, then one reading per call.
class Reader {
    int8_t version{-1};
    OwnCut cuts;
public:
    bool sharedFilms{};     // test runs only: the opening of AC TEST counts as a film of the story
    OwnCut::Fits fits{};    // set: a copy of the own AC is sat in as well, where this says that it can be
    [[nodiscard]] Sight read(const mem::Memory& m) noexcept {
        if (version < 0) version = mem::supported(m);
        if (!version) return {};
        auto r = scene::read(m, sharedFilms);
        if (r.scene) r.away = cuts.away(m, r.cutscene, r.own, mayUseCopy(r.cutscene) ? fits : nullptr);
        else if (r.known) cuts = {};       // over: the next one may stand at the same address, with the same number of its first cut
        return r;
    }
};

// The director, and for each sortie whether it begins in the dark (mission_start.hpp).
class Follower {
    Director director;
    start::Router router;
public:
    start::Decision last;   // of the last sortie, for the log
    [[nodiscard]] bool inCinema() const noexcept { return director.inCinema(); }
    [[nodiscard]] bool bare() const noexcept { return director.bare(); }
    [[nodiscard]] Step step(const Sight& r, uint64_t ms, const start::Table& table, Director::Config c = {}) {
        auto seen = r.game;
        if (seen && r.mission == start::garage) seen->mission = start::garage;   // also when the game's number is an old one
        router.watch(seen);
        auto s = director.step(r, ms, c);
        if (s.sortie) {
            last = router.at(r.game, table);
            s.cold = last.power == start::Power::cold;
        }
        return s;
    }
};

}  // namespace ac6::scene
