#pragma once
// What the game is showing (read by ac6_scene.hpp) turned into the few changes
// the display makes: cinema on and off at a cutscene, a cold cabin once per
// sortie, and whether the pilot has the AC in hand. Nothing here starts the
// cabin, neither the time nor a hit: that is the pilot's (BACKLOG 161).
// Pure decisions: no memory, no window, no clock of its own.
//
// "Unknown" never starts anything. It only ends a cinema that this class
// started, after a second, so a lost reading cannot leave the frame on.
#include <atomic>
#include <cstdint>
#include <optional>
#include <utility>

namespace ac6::scene {

constexpr int garage = 9001;    // its number in Reading::mission (mission_start.hpp)

// The few seconds the game puts before every sortie, AC TEST's too, once the AC is handed over: the own AC from outside as it
// arrives (the files s00_20_*; 200010 to 200012 in 131 sorties of 2026-12, 5.0 to 6.5 s each). No part of a story, and the first thing in the
// headset after the loading picture: the pilot sees it from the seat, whatever is chosen for the other cutscenes.
[[nodiscard]] constexpr bool opening(int cutscene) noexcept { return cutscene / 100 == 2000; }

// One racy snapshot per frame. `known` = every field below was read.
struct Reading {
    bool known{};
    bool scene{};    // a cutscene is in progress, its lead-in and lead-out included
    bool cut{};      // the cutscene's own camera draws the picture
    bool loading{};  // a map is being loaded or taken down
    bool paused{};   // the game's pause menu stands over the mission
    bool control{};  // the local AC exists and is driven by the pad (mission, AC TEST, arena)
    std::optional<int> ap;  // the local AC's AP, when it can be read
    bool film{};     // a film of the story (Game/movie/s*.bk2) fills the screen
    std::optional<int> mission;  // the game's number of the mission, 9001 in the garage
    bool placed{true};  // the AC stands in a map. false: it was built, but the map is still coming and the loading picture stands
    int cutscene{};  // the number of the cutscene in progress, 0 without one
    bool own{};      // that cutscene shows the player's own AC (ac6_scene.hpp, kOwnAc)
    bool away{};     // no seat in the cut in play: it is without the AC, its stage somewhere else; or a copy of it plays there, not the AC the seat is on
    bool guide{};    // a film of the help plays outside a cutscene: a tutorial window lies over the left of the HUD
    unsigned bare{}; // so many pictures in a row had no thing of the scene in them (camera_search.hpp). 0 as well when nobody knows
};

// Until the first picture in the eyes, addon.cpp waits for the garage's own field of view: its camera still moves when the
// garage opens. Only there. Whoever presses a button within those 5 s is out on a mission next, with another field of view,
// and stayed on the flat screen for good (41z, mission 7920). The scene of the departure still has the garage's number.
[[nodiscard]] constexpr bool awaitsGarageView(const Reading& r) noexcept {
    return !r.known || (!r.scene && !r.cut && r.mission.value_or(garage) == garage);
}

// The AC is there before its map is (1 to 5 s): the loading picture stands, the AP is not the sortie's yet.
class Ground {
    uint64_t since{};
public:
    static constexpr uint32_t limit = 30000;    // ms. An AC in no map for longer than that: play, whatever the map says
    [[nodiscard]] bool missing(const Reading& r, uint64_t ms) noexcept {
        if (!r.known) return false;
        if (r.loading || r.placed) since = 0;
        else if (!since) since = ms;
        return since && ms - since < limit;
    }
};

// The pilot has the AC in hand, or nobody knows: not shot down (no AP is left then), not moved by the game.
// `down`: shot down in a co-op sortie, where the game's own end is held off and 1 AP is left. The AP does not tell that:
// 1 is left as well while the pilot fights on (docs/coop_game_link.md).
class Hands {
    std::optional<uint64_t> lost;
public:
    static constexpr uint32_t kSure = 150;  // ms: one bad look is nothing
    [[nodiscard]] bool step(const Reading& r, uint64_t ms, bool down = false) noexcept {
        if (!down && (!r.known || (r.control && r.ap.value_or(0) > 0))) lost.reset();
        else if (!lost) lost = ms;
        return !lost || ms - *lost < kSure;
    }
};
// What it says, for the camera hook, which runs on the game's thread.
inline std::atomic<bool> piloted{true};

// Whether there is anything around the seat. The game sets the stage of a cutscene for its own camera, and in some cuts it draws nothing
// of the map near the AC: the pilot sat in an empty world (236, 2026-12-31; docs/cutscene_list.md). In what was measured that day, the
// stretches with a stage had at most 13 pictures without a thing in 5 s, the empty ones 327 to 376 of 376.
// One answer for a stretch, that is, for the cuts from the seat that follow each other: the game's picture, once taken, stays to its end.
class Stage {
    bool in{}, waits{}, gone{};
    unsigned from{};
public:
    static constexpr unsigned kBare = 40;   // pictures, half a second
    // wanted: this cut is one for the seat. bare: Reading::bare. camera: the game's own picture stands now.
    [[nodiscard]] bool step(bool wanted, unsigned bare, bool camera) noexcept {
        if (!wanted) { *this = {}; return false; }
        if (!std::exchange(in, true)) {
            from = bare;                    // what was empty before says nothing about this cut
            waits = camera && bare;         // but out of an empty picture nobody is put into the seat before there is something to see
        }
        if (bare < from) from = 0;
        if (!bare) waits = false;
        if (bare - from >= kBare) gone = true;
        return !gone && !waits;
    }
    [[nodiscard]] bool left() const noexcept { return gone; }
};

enum class Edge : uint8_t { none, on, off };

struct Step {
    Edge cinema{Edge::none};
    bool sortie{};  // once: the first frame of control after a map load. That is still behind the
                    // loading picture, so the cabin is dark before the pilot first sees it
    bool play{};    // held: the AC is the player's to fly. No load, no menu, no scene, no film
    bool cold{true};// with sortie: begin in the dark. false: the AC has been running all along, or the
                    // mission begins with it up (ac6_scene.hpp, Follower; docs/mission_start.md)
    bool riding{};  // held: this cut is seen from the seat (Config::ride). Never together with a cinema that is on
    bool opening{}; // with riding: it is the opening of a sortie. A cabin before its start stays dark, nothing is to be watched
    bool window{};  // held: a tutorial window hides the gauges of the HUD (Reading::guide)
};

class Director {
    bool cinema{}, riding{}, armed{};
    bool seat{};    // chosen for the cutscene `shown`: from the seat wherever the AC is in it
    int shown{};    // the cutscene the choice was made for
    bool begins{};  // it is the opening of a sortie
    uint64_t seenCut{}, seenKnown{}, seenGuide{};
    Ground ground;
    Stage stage;
public:
    struct Config {
        uint32_t hold = 120;      // ms without the cut camera before the cabin returns (cut to cut)
        uint32_t window = 250;    // ms, a tutorial's film begins again and again while its window is open
        uint32_t lost = 1000;     // ms without a reading before a started cinema ends
        bool ride = false;        // cutscenes with the player's own AC are seen from its cockpit
        bool open = true;         // the opening of a sortie is, without being asked. false: on a monitor
        bool cabin = true;        // there is a cockpit. false (the normal view): a ride ends at once, in the cinema
    };
    [[nodiscard]] bool inCinema() const noexcept { return cinema; }
    // A cut for the seat is the game's own picture, for nothing is drawn around the seat (Stage). For the log.
    [[nodiscard]] bool bare() const noexcept { return stage.left(); }

    Step step(const Reading& r, uint64_t ms, Config c = {}) noexcept {
        Step s;
        if (!r.known) {
            if (ms - seenKnown >= c.lost) {
                if (cinema) s.cinema = Edge::off;
                cinema = riding = false;
            }
            s.riding = riding;
            return s;
        }
        seenKnown = ms;
        if (r.guide) seenGuide = ms;
        s.window = seenGuide && ms - seenGuide < c.window;
        if (!c.cabin) seat = false;     // before the choice: the frame in which the normal view is taken is the cinema's at once
        if (r.cut) {
            seenCut = ms;
            // Chosen once per cutscene, seat or cinema, also when the setting is changed or the number cannot be read for a
            // moment. With the seat, a cut without the AC is the cinema's.
            const bool start = c.open && c.cabin && r.own && scene::opening(r.cutscene);
            if (!(cinema || riding) || (shown && r.cutscene && r.cutscene != shown)) {
                shown = r.cutscene;
                stage = {};
                begins = start;
                seat = start || (c.ride && c.cabin && r.own && r.cutscene!=100000); // garage departure always keeps its camera
            } else if (!shown) {
                shown = r.cutscene;
                if (start) begins = seat = true;    // its number came a picture or two late
            }
            const bool sits = seat && (begins || stage.step(!r.away, r.bare, cinema));
            if (sits != riding || cinema == sits) {
                riding = sits;
                if (cinema == riding) {
                    cinema = !riding;
                    s.cinema = cinema ? Edge::on : Edge::off;
                }
            }
        } else if ((cinema || riding) && ms - seenCut >= c.hold) {
            if (cinema) s.cinema = Edge::off;
            cinema = riding = false;
            stage = {};
        }
        if (riding && !c.cabin) {
            riding = false;
            cinema = true;
            s.cinema = Edge::on;
        }
        s.riding = riding;
        s.opening = riding && begins;
        // A map load arms the next sortie: whenever the AC is built again, so perhaps also after
        // a restart from a checkpoint (the game asks for a map there too) and in the next area of
        // a mission. `cold` then tells that the cabin stays up.
        if (r.loading) armed = true;
        const bool groundless = ground.missing(r, ms);
        const bool driven = r.control && !r.loading && !r.paused && !r.scene && !r.film && !cinema && !riding;
        s.play = driven && !groundless;
        // A ride may be the first thing of a sortie: the switches must not look worked before the pilot was there.
        const bool first = riding && !r.loading && r.mission != std::optional(garage);
        if (armed && (driven || first)) {
            armed = false;
            s.sortie = true;
        }
        return s;
    }
    void reset() noexcept { *this = {}; }
};

}  // namespace ac6::scene
