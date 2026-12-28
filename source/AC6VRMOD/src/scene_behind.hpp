#pragma once
// The world behind a menu (125, 155; the user, 2026-12-24: "UI を開くときは外の景色とかの動きはそのままに"). AC6 1.09.0.0. docs/body_camera.md.
//
// When a menu opens over a mission the game blurs the picture more and more, and after 0.4 s it stops drawing the world: one blurred picture is all that is
// left. In both eyes that picture hangs on the head, while the cockpit turns as it should: the two came apart. The step of the map (exe+0x1277520) does it: in
// every update it grows a number of its own, +0x2BC, while a menu blurs the world, lets it fall otherwise, keeps it between 0 and 1, and stops drawing at 1.
// Here that number is put far below 0 with every picture seen from the cockpit, or in the game's own view in a headset: the game's own limit makes 0 of it, menu
// or none, and the world is drawn on, sharp, just as it stands. The menu itself and the pause stay the game's. Whether a menu stops the world is the step's
// byte +0x161: read here for the seat, which has to stand still with it.
//
// Only the step's own memory, never the game's code. 42n changed the answer in the code (a hook at exe+0x1277606), and the game puts its code back when it
// comes to look at it: within two minutes or after nineteen, in 3 of 9 runs of 2026-12-25, and from then on every menu was as before (155).
#include "stereo.hpp"
#include "world_ends.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>

namespace ac6::behind {
inline constexpr uint32_t kStops = 0x161, kBlur = 0x2BC;   // of the step that runs the map
inline constexpr float kNone = -1000.f;                    // no frame is long enough to come back above 0 from there (0.4 s are 1)
inline constexpr uint64_t kFresh = 1000;                   // ms: that long after the last picture from the cockpit a menu still opens over it

// The step that runs the map, while the map is in play. 0: none, or not what is expected.
[[nodiscard]] inline uintptr_t step(const mem::Memory& m) noexcept {
    const auto look = worldends::look(m);
    if (look.map != worldends::Map::lives || look.now != worldends::kPlay) return 0;
    uintptr_t at = m.base() + worldends::kMain;
    for (const auto& s : worldends::kWay) {
        at = mem::ptr(m, at);
        if (!at) return 0;
        at += s.next;
    }
    return mem::ptr(m, at);
}

// Whose picture this is. other: neither, for now (no picture from the headset, a world that loads).
enum class View { other, cockpit, game };
enum class Event { none, opened, closed };

// All of it on the game's thread, from its camera.
class Outside {
    uint64_t from{};           // the last picture from the cockpit, 0: it is the game's own
    bool holds{}, stood{};
public:
    bool on{true};             // false: as the game has it (AC6VR_BEHIND_MENU=0)
    unsigned menus{};          // that stopped the world. With friends none does, and nothing is counted
    unsigned blurred{};        // updates of the last one with any blur in them
    float most{};              // and how much
    [[nodiscard]] bool held() const noexcept { return holds; }
    // A menu holds the world. Not in a sortie with friends: there it goes on behind the menu (coop_pause_native.hpp).
    [[nodiscard]] bool stands(const mem::Memory& m) const noexcept {
        const auto s = on ? step(m) : 0;
        return s && mem::getOr<uint8_t>(m, s + kStops, 0);
    }
    Event picture(const mem::Memory& m, uint64_t now, View view) noexcept {
        if (view == View::cockpit) from = now;
        else if (view == View::game) from = 0;
        const auto s = on ? step(m) : 0;
        const bool is = s && mem::getOr<uint8_t>(m, s + kStops, 0);
        const auto event = is == stood ? Event::none : is ? Event::opened : Event::closed;
        stood = is;
        if (event == Event::opened) { ++menus; blurred = 0; most = 0; }
        // Once it is left out it stays so for as long as the menu stands: a slow moment must not take the world away.
        // Not a menu that opens long after the last picture from the cockpit.
        const bool leave = s && from && (now - from <= kFresh || (holds && is && event == Event::none));
        float blur{};
        if (is && mem::get(m, s + kBlur, blur) && blur > 0) { ++blurred; most = std::max(most, blur); }
        holds = leave && mem::put(m, s + kBlur, kNone);
        return event;
    }
};

// The time of the world: it does not go on while a menu holds it. Everything that eases, swings or glides in the seat goes by it, so that nothing
// of it comes to an end behind a menu, and nothing starts anew when the menu closes.
class Clock {
    XrTime last{}, away{};
public:
    [[nodiscard]] XrTime at(XrTime time, bool stands_) noexcept {
        if (stands_ && last && time > last) away += time - last;
        last = time;
        return time - away;
    }
};

// The seat while the world stands: exactly where it was in the last picture before, on the AC. Should the AC still move, by the last step before the
// menu holds the world, the seat goes with it.
class Still {
    std::optional<Camera> kept;
    Camera foot{};             // the AC under it
    uint64_t generation{};
    bool holds{};
public:
    // The place to use instead, or nothing: work it out. `ground`: the AC's model matrix. `source`: which AC it is.
    [[nodiscard]] std::optional<Camera> look(const Camera& ground, uint64_t source, bool stands_) noexcept {
        holds = stands_ && kept && source == generation && ground.usable();
        if (!holds) return {};
        const auto same = [](Vec a, Vec b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
        if (same(ground.position, foot.position) && same(ground.right, foot.right) && same(ground.up, foot.up) && same(ground.forward, foot.forward)) return kept;
        const auto with = [&](Vec v) {
            return plus(plus(scale(ground.right, dot(v, foot.right)), scale(ground.up, dot(v, foot.up))), scale(ground.forward, dot(v, foot.forward)));
        };
        return Camera{with(kept->right), with(kept->up), with(kept->forward), plus(ground.position, with(minus(kept->position, foot.position)))};
    }
    void put(const Camera& seat_, const Camera& ground, uint64_t source) noexcept { if (!holds) { kept = seat_; foot = ground; generation = source; } }
    void reset() noexcept { *this = {}; }
};
}  // namespace ac6::behind
