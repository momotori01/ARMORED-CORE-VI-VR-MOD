#pragma once
// Stereo or the flat panel, from what the game shows (scene_step.hpp's Reading). The permit is given once (F8, or
// the launcher by itself) and it holds: loading pictures, films and the garage's menus go to the panel fixed in the
// room, a mission comes back to stereo by itself. Pure decisions, as in scene_step.hpp. docs/body_camera.md, "平面と立体の切り替え".
//
// Until 41p only the camera decided: a change of map broke its stability, and 360 presents in a row (5 s at 75 Hz)
// brought stereo back. That is what is left when the game cannot be read. When it can, "the AC is there and no map
// is being loaded" is the condition ERVR uses alone (replay_stereo.cpp, worldSteady), so a short calm is enough. The
// opening scene of a sortie starts 1.8 s after the AC is handed over (AC TEST, 2026-12-22): with 360 presents most
// of it had passed on the flat panel.
#include "mission_start.hpp"
#include "scene_step.hpp"

namespace ac6::scene {

enum class Panel : uint8_t { none, film, load, garage };   // why the flat panel is held
[[nodiscard]] constexpr const char* name(Panel p) noexcept {
    return p == Panel::film ? "film" : p == Panel::load ? "load" : p == Panel::garage ? "garage" : "none";
}

struct Place { float x{}, y{}, z{}; };      // the game's camera, metres

struct View {
    Panel flat{Panel::none};
    unsigned calm{360};    // presents in a row with one steady camera before stereo starts
    bool keepSeat{};       // stereo returns by itself: forward stays where the pilot had it
};

class Switcher {
    bool permitted{};      // F8 in the present before
    bool overruled{};      // F8 pressed on while a film or a load held the panel: stereo, until that is over
    bool turned{};         // the permit was on before: on once more is the pilot's own F8
    bool asked{};          // F8 off and on in the garage: stereo there too, until a menu moves the camera or a map is loaded
    bool shown{};          // stereo has run under this permit
    bool hangar{};
    unsigned calm{360};    // View::calm of the present before
    bool cutting{}, unseen{};   // a cutscene's camera runs; it began with the panel in front of the pilot
    bool reel{};            // a cutscene without the own AC has shown a film: the rest of it is black, 1.5 and 2 s in the two there are
    uint64_t filmed{}, away{}, loaded{}, begun{};
    Ground ground;
    std::optional<Place> home;  // the garage's camera when stereo started there
public:
    struct Config {
        unsigned quick = 45;
        unsigned cut = 3;       // presents, in a cutscene. Each begins with one present of 7 or 8 cameras, then one again: with
                                // 45 every scene showed 0.6 s of the flat panel first (all runs 41u to 42a)
        uint32_t tail = 250;    // ms after a film: the next one may follow, and the first world frames are dark
        uint32_t gone = 100;    // ms without an AC before it is a load and not one bad reading
        uint32_t settle = 250;  // ms after a load: the opening scene follows 0.14 s later in mission 7920, and the cockpit
                                // showed up for just that long (41w, 2026-12-23)
        uint32_t lead = 1000;   // ms after a load, once a scene has the AC and its camera does not run yet: 0.12 to 0.48 s in
                                // seven sorties (42a), and the cockpit flashed up in five of them
        uint32_t onset = 80;    // ms from "the scene's camera runs" to its first own picture: 25 to 47 in all runs of 42a. From the
                                // panel the scene comes after that, or two frames of it, the panel and it again would follow
        float still = 1;        // m, the garage's camera stands still (2026-12-22: 17.5 m away, the same to the mm)
                                // until a page is opened. A camera that flies through the hangar is for the panel
    };
    // Once per present. `permit` = F8, `armed` = stereo ran in the present before, `camera` = the game's own, if known.
    View step(const Reading& r, bool permit, bool armed, uint64_t ms, std::optional<Place> camera = {}, Config c = {}) noexcept {
        if (r.known && r.film) filmed = ms;
        // Before its AC exists a mission may already show a scene: that is a picture for the cinema.
        if (const bool groundless = ground.missing(r, ms); !r.known || !(r.loading || groundless) || r.cut) away = 0;
        else if (!away) away = ms;
        if (r.known && (!r.cut || r.own)) reel = false;     // over, or one with the AC right behind it
        else if (r.known && r.film) reel = true;
        if (r.known && reel) filmed = ms;
        const bool film = filmed && ms - filmed < c.tail, load = away && ms - away >= c.gone;
        if (load) loaded = ms;
        if (const bool cut = r.known && r.cut; cut != cutting) {
            cutting = cut;
            unseen = cut && !armed;
            begun = ms;
        }
        const bool settling = !load && r.known && (r.cut ? unseen && ms - begun < c.onset
                                                         : loaded && ms - loaded < (r.scene ? c.lead : c.settle));
        // The number changes 0.7 s before the garage is taken down, and that is a load only after `gone`: it stays the
        // garage until then. Without the second part stereo flashed up for 0.18 s at every sortie (41u, 2026-12-23).
        if (!r.known || load || r.control || r.cut) hangar = false;
        else if (!r.loading && r.mission == start::garage) hangar = true;

        if (!permit) shown = asked = overruled = false;
        else {
            if (armed) shown = true;
            // The first time nobody asked for more than VR. Until 42b that was the hangar in stereo: a cabin without
            // power, dark, and the garage's menu nowhere to be seen until a page moved the camera.
            if (!permitted) {
                asked = turned && hangar;
                overruled = turned && (film || load);
                turned = true;
            }
            if (load) asked = false;
            if (!hangar || !armed) home.reset();
            else if (!home) home = camera;
            else if (camera) {
                const float x = camera->x - home->x, y = camera->y - home->y, z = camera->z - home->z;
                if (!(x*x + y*y + z*z < c.still*c.still)) asked = false;
            }
        }
        if (!film && !away && !settling) overruled = false;
        permitted = permit;

        View v;
        v.keepSeat = shown;
        // Quick only where the pilot sits: an AC under control, the scene around it, or a mission that has taken the
        // control away (shot down, the result).
        if (r.known && !film && !away && !hangar &&
            (r.control || r.scene || r.cut || r.mission.value_or(start::garage) != start::garage)) v.calm = r.cut ? c.cut : c.quick;
        // Stereo that runs is not stopped by a longer wait, only by the camera.
        if (armed && v.calm > calm) v.calm = calm;
        calm = v.calm;
        if (permit && !overruled)
            v.flat = film ? Panel::film : load || settling ? Panel::load : hangar && !asked ? Panel::garage : Panel::none;
        return v;
    }
};

}  // namespace ac6::scene
