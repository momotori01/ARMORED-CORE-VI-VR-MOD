#pragma once
// Target markers placed from game memory (docs/marker_world.md).
//
// The lock point comes from LockTgtMan (ac6_targets.hpp), the same object the
// game's HUD positions its lock reticle on. The marker is drawn by this add-on
// into its own small atlas and projected per eye at that world point, so both
// eyes see it at the target's real depth. No pixel is taken from the flat HUD
// and no draw call is classified. While it is drawn, the game's own sight leaves
// the flat HUD (hud_sight_hide.hpp): the range box, the red ring and arcs, and the
// red of the cross. AC6VR_HIDE_FLAT_LOCK_SIGHT=0 keeps all of it, =2 also takes
// the target's own gauge off: AP, stagger and pulse armour, which this marker draws too,
// and what it does not draw: the damage numbers and the state icons.
//
// The game's FCS circle follows the lock point on the flat HUD, in a fast turn to the edge of the
// panel. Here it stays within 100 px (of 1920x1080) of the front (hud_sight_hold.hpp), whether or not
// the marker is drawn. AC6VR_HOLD_FCS_CIRCLE=0 leaves it to the game, 40..400 is another limit.
//
// Both are given back when the headset is no longer fed (stereo switched off, a cutscene): capture()
// stops then, and rehearse(), which runs with every camera write, does it.
//
// Threads: capture() where the game writes the camera of the frame (so the
// point and the picture belong to the same frame), everything else on the
// Present thread.
//
// Whether a marker reached the eye images is written to the log ("markers: ..."
// lines, see Source), because a run without a headset has no eye picture of a
// lock to look at. AC6VR_TEST_MARKER=<metres> adds a marker that needs no enemy
// (testMarker), for the garage with the simulated headset. Off by default.
//
// Enemies that are not locked get a smaller gauge at their lock point: the nearest of those the game's
// fire control knows (ac6_targets_all.hpp), and only what is not behind something (scene_depth.hpp). The HUD's own gauge list
// (hud_marker_lists.hpp) holds the locked one, and for a moment the one before. AC6VR_WORLD_GAUGES=0: none.
//
// The game's waypoints stand at their place in the world too, with the range under the same rule as the
// game's (hud_waypoints.hpp), and leave the flat HUD while they are drawn. On the flat HUD's edge the game
// shows an arrow for one that is out of its view: that stays until the marker itself can be seen.
// AC6VR_WORLD_WAYPOINTS=0 leaves them on the flat HUD.
//
// The locks of a multi-lock weapon are counted at the enemy (hud_multi_locks.hpp): a number, and a small circle that
// fills while the next lock is on its way. The game's own multi-lock sight for that enemy leaves the flat HUD.
// AC6VR_WORLD_MULTILOCK=0 leaves it there.
//
// Allies: while the pilot has let them into the lock (ally_lock.hpp, the striped button), what stands at an ally is blue and
// says ALLY, locked or not. With the button off nothing of ours stands there, nor does the game's own sight on the flat HUD
// for the moment that the game may need to let go.
//
// Friends in a co-op sortie: a mark with the name on the game's compass (marker_compass.hpp). Over an AC there is nothing, but for the
// seconds in which a scan of the pilot's own shows what it has found: then the name and the AP stand over each friend whom it has
// reached (ac6_scan.hpp, marker_sign.hpp), whether or not it may be locked, over the marks that are there already, and through walls as the
// game shows an enemy. Nobody flies with us: nothing.
#include "ac6_targets.hpp"
#include "ac6_scan.hpp"
#include "cabin_rim.hpp"
#include "gpu_wait.hpp"
#include "ac6_targets_all.hpp"
#if __has_include("ally_lock.hpp")
#include "ally_lock.hpp"
#endif
#include "hud_marker_lists.hpp"
#include "hud_multi_locks.hpp"
#include "hud_sight_hide.hpp"
#include "hud_sight_hold.hpp"
#include "hud_waypoints.hpp"
#include "marker_compass.hpp"
#include "marker_frame.hpp"
#include "marker_sign.hpp"
#include "scene_depth.hpp"
#include <d3d12.h>
#include <wrl/client.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <span>
#if __has_include("log.h")
#include "log.h"  // the add-on's log. Unit tests have none: the lines go to their own sink
#endif

namespace ac6::nativemarker {

// ---------------------------------------------------------------- widget
// What a tile shows. Quantised so that an unchanged widget costs no upload.
enum class Look : uint8_t {
    none,   // an empty tile
    lock,   // ring, ticks, centre dot and the arcs
    other,  // an enemy that is not locked: a small dot and the arcs
    goal,   // a waypoint: a wedge whose tip is the place, the range above it
    strike, // the warning at an enemy that is about to strike hard
    // Waypoints whose icon says what they are. The lowest point is the place, as the wedge's.
    target, place, caution, friendly, object,
};
struct Widget {
    int armor{-1};     // 0..1000 permille of the target's AP, -1 unknown (arc hidden)
    int distance{-1};  // whole metres, -1 unknown (label hidden)
    Look look{Look::lock};
    int stagger{-1};   // permille of the stagger arc in steps of 10, -1 unknown (arc hidden)
    int pulse{-1};     // permille of the pulse armour in steps of 10, -1 none (arc hidden)
    bool down{};       // staggered: the whole stagger arc is lit
    int locks{};       // multi-locks on it, 1..99, 0 none
    int next{-1};      // permille of the way to the next one in steps of 100, -1 none on its way
    bool ally{};       // the AC of an ally: blue, and the word under it
    bool operator==(const Widget&) const = default;
};
inline constexpr unsigned tile = 128;
// The atlas: the lock (or the test marker) in the first tile, other enemies in the rest of the
// first two rows, waypoints in the next two. The last two rows: what is written about friends, half a tile high and two wide each.
inline constexpr unsigned columns = 4, rows = 6, tiles = columns * rows, goalTile = 8, signTile = 16;
// Whose AC a lock point belongs to. `gone`: an ally's, and the pilot does not lock allies (any more).
enum class Side : uint8_t { enemy, ally, gone };
using Sides = Side (*)(uint64_t owner) noexcept;  // the owner's handle. Game thread, a few times a frame
struct Sheet {
    std::array<Widget, tiles> tile{};
    std::array<Sign, signs> sign{};     // of each friend, on the compass; and then of each, over the AC
    Sheet() noexcept { tile.fill({-1, -1, Look::none}); }
    Sheet(const Widget& first) noexcept : Sheet() { tile[0] = first; }
    bool operator==(const Sheet&) const = default;
};
[[nodiscard]] constexpr Rect tileRect(unsigned i) noexcept {
    const float x = float(i % columns), y = float(i / columns);
    return {x / float(columns), y / float(rows), (x + 1) / float(columns), (y + 1) / float(rows)};
}
// The columns `left` to `right` of a sign.
[[nodiscard]] constexpr Rect signRect(size_t slot, int left = 0, int right = signWide) noexcept {
    const float x = float(slot % 2 * signWide) + float(left), y = float(signTile / columns * tile) + float(slot / 2 * signTall);
    return {x / float(tile * columns), y / float(tile * rows), (x + float(right - left)) / float(tile * columns), (y + float(signTall)) / float(tile * rows)};
}
static_assert(signs <= 2 * size_t(tiles - signTile) / columns * 2 && 2 * signWide == int(tile * columns) && 2 * signTall == int(tile));
// The game's lock reticle is four arcs of radius 26 px (1080p, 45 degree view)
// with a tick across each gap and a centre dot. The same figure is drawn here
// at 0.84 of that size up close, with room for an AP arc above it.
// The stagger arc runs outside the AP arc, the pulse armour, while there is any, inside it.
inline constexpr float ringRadius = 36.f, armorRadius = 52.f, staggerRadius = 58.5f, pulseRadius = 47.f;

// The range stays on the forward FCS display. At the marker's size its digits
// would be about six headset pixels tall, so they are off unless asked for.
[[nodiscard]] inline Widget widget(const targets::Snapshot& s, const std::optional<targets::Armor>& armor,
                                   bool range = false) noexcept {
    Widget w;
    if (armor) w.armor = int(std::lround(armor->ratio() * 1000.f));
    if (range)
        if (const auto d = s.distance(); d && *d < 100000.f) w.distance = int(std::lround(*d));
    return w;
}
// Adds what the HUD's own gauge entry says about the same enemy.
inline void addGauge(Widget& w, const hudlist::Marker& g) noexcept {
    // Steps of 1 %: a value that creeps every frame does not repaint the tile every frame.
    const auto step = [](float v) { return v < 0 ? -1 : v > 0 ? std::max(10, int(std::lround(v * 100.f)) * 10) : 0; };
    if (w.armor < 0 && g.ratio >= 0) w.armor = int(std::lround(g.ratio * 1000.f));
    w.stagger = step(g.stagger);
    w.pulse = step(g.pulse);
    w.down = g.down;
}
// Adds the multi-locks on the same enemy.
inline void addLocks(Widget& w, std::span<const multilock::Lock> all, uint64_t key) noexcept {
    for (const auto& l : all) {
        if (l.key != key) continue;
        w.locks = std::min(l.locks, 99);
        w.next = l.next > 0 && l.next < 1.f ? std::max(100, int(l.next * 10.f) * 100) : -1;
        return;
    }
}

namespace detail {
struct Ink { float r, g, b, a; };  // straight colour, 0..1
// Source-over in premultiplied RGBA8 (R in the low byte, as R8G8B8A8_UNORM).
inline void blend(uint32_t& px, Ink ink, float coverage) noexcept {
    const float a = ink.a * std::clamp(coverage, 0.f, 1.f);
    if (!(a > 0)) return;
    const float keep = 1 - a;
    auto channel = [&](int shift, float colour) {
        const float old = float((px >> shift) & 255u);
        return uint32_t(std::clamp(std::lround(colour * a * 255.f + old * keep), 0l, 255l)) << shift;
    };
    const float oldA = float(px >> 24);
    const auto alpha = uint32_t(std::clamp(std::lround(a * 255.f + oldA * keep), 0l, 255l)) << 24;
    px = channel(0, ink.r) | channel(8, ink.g) | channel(16, ink.b) | alpha;
}
// 5x7 digits, 'M', the letters of ALLY, then T G O B J. Bit 4 is the left column.
inline constexpr std::array<std::array<uint8_t, 7>, 19> glyphs{{
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11},
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}, {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04},
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C},
}};
inline constexpr std::array<int, 4> allyWord{11, 12, 12, 13};
inline constexpr std::array<int, 3> targetWord{14, 15, 14}, objectWord{16, 17, 18};
}

namespace detail {
// A few glyphs in blocks of `scale` texels, centred on column `middle`, from row `top` down.
inline void word(std::span<uint32_t, tile * tile> out, std::span<const int> text, int scale, int top, Ink ink, int grow = 0, int middle = int(tile / 2)) noexcept {
    const int count = int(text.size());
    const int advance = 6 * scale, left = middle - (count * advance - scale) / 2;
    std::array<bool, tile * tile / 2> once{};  // `grow` makes the blocks overlap: each texel takes the ink once
    for (int i = 0; i < count; ++i)
        for (int row = 0; row < 7; ++row)
            for (int column = 0; column < 5; ++column) {
                if (!(glyphs[text[i]][row] >> (4 - column) & 1)) continue;
                for (int sy = -grow; sy < scale + grow; ++sy)
                    for (int sx = -grow; sx < scale + grow; ++sx) {
                        const int x = left + i * advance + column * scale + sx, y = top + row * scale + sy;
                        if (x < 1 || y < 1 || x + 1 >= int(tile) || y + 1 >= int(tile)) continue;
                        if (grow) {
                            const int line = y - (top - grow);
                            if (line < 0 || line >= int(tile / 2) || once[size_t(line) * tile + x]) continue;
                            once[size_t(line) * tile + x] = true;
                        }
                        blend(out[y * tile + x], ink, 1.f);
                    }
            }
}
// Up to five digits, and 'M' for a range.
inline void digits(std::span<uint32_t, tile * tile> out, int value, int scale, int top, Ink ink, int grow = 0, bool range = true, int middle = int(tile / 2)) noexcept {
    std::array<int, 6> text{};
    int count = 0;
    value = std::clamp(value, 0, 99999);
    std::array<int, 5> digit{};
    int n = 0;
    do { digit[n++] = value % 10; value /= 10; } while (value && n < 5);
    while (n) text[count++] = digit[--n];
    if (range) text[count++] = 10;
    word(out, {text.data(), size_t(count)}, scale, top, ink, grow, middle);
}
// A word in a box with a small foot that stands on the tile's centre.
inline void tag(std::span<uint32_t, tile * tile> out, std::span<const int> text, Ink ink) noexcept {
    constexpr int scale = 2;
    constexpr float centre = tile * .5f, foot = 5.f, tall = 7.f * scale + 8.f;
    constexpr Ink rim{0, 0, 0, .50f}, back{0, 0, 0, .55f};
    const float half = float(int(text.size()) * 6 * scale - scale) * .5f + 5.f;
    for (int y = int(centre - foot - tall) - 3; y < int(centre) + 4; ++y)
        for (int x = int(centre - half) - 3; x < int(centre + half) + 3; ++x) {
            const float dx = std::abs(float(x) + .5f - centre), up = centre - (float(y) + .5f);
            const float box = std::min(half - dx, std::min(up - foot, foot + tall - up)), stand = std::min((up - dx) * .7071f, foot + 1.f - up);
            auto& px = out[y * int(tile) + x];
            blend(px, rim, std::max(box, stand) + 2.5f);
            blend(px, back, box + .5f);
            blend(px, ink, std::max(std::min(box + .5f, 2.5f - box), stand + .5f));
        }
    word(out, text, scale, int(centre - foot - tall) + 4, ink);
}
// A waypoint. Everything is above the tile's centre, which the wedge's tip touches. A dark rim, because
// the place is as often in front of a bright sky as of a dark wall.
inline void goal(std::span<uint32_t, tile * tile> out, const Widget& w) noexcept {
    // The colours are the game's: whoever plays it knows them.
    const bool strike = w.look == Look::strike, caution = w.look == Look::caution, place = w.look == Look::place;
    constexpr float centre = tile * .5f;
    constexpr Ink rim{0, 0, 0, .50f}, red{1.f, .16f, .10f, .95f}, white{1, 1, 1, .95f}, cyan{.16f, 1.f, 1.f, .98f}, yellow{1.f, .90f, .36f, .95f}, black{0, 0, 0, .90f};
    const Ink amber = place ? cyan : Ink{1.f, .74f, .20f, .98f}, body{amber.r, amber.g, amber.b, .22f};
    const bool boxed = w.look == Look::target || w.look == Look::object || w.look == Look::friendly;
    if (w.look == Look::target) tag(out, targetWord, {1.f, .20f, .14f, .98f});
    if (w.look == Look::object) tag(out, objectWord, cyan);
    if (w.look == Look::friendly) tag(out, allyWord, {.20f, .72f, 1.f, .98f});
    const float height = boxed ? 0.f : strike ? 30.f : caution || place ? 26.f : 24.f, half = strike ? 18.f : caution ? 15.5f : place ? 13.f : 14.f;
    const float slope = std::sqrt(height * height + half * half);
    if (!boxed)
    for (int y = int(centre - height) - 4; y < int(centre) + 5; ++y)
        for (int x = int(centre - half) - 5; x < int(centre + half) + 5; ++x) {
            const float dx = std::abs(float(x) + .5f - centre), up = centre - (float(y) + .5f);  // up from the tip
            // How far inside the nearest side: the two flanks, the top.
            // A place is a diamond on its corner.
            const float inside = place ? (half - dx - std::abs(up - half)) * .7071f : std::min((up * half - dx * height) / slope, height - up);
            auto& px = out[y * int(tile) + x];
            blend(px, rim, strike || caution ? inside + 2.5f : std::min(inside + 2.5f, 5.5f - inside));
            if (caution) {
                blend(px, yellow, inside + .5f);
                if (dx < 2.f && ((up > 12.f && up < 22.f) || (up > 6.f && up < 9.5f))) blend(px, black, 1.f);
            } else if (strike) {
                blend(px, red, inside + .5f);
                if (dx < 2.f && up > 13.f && up < 26.f) blend(px, white, 1.f);
                if (dx < 2.f && up > 7.f && up < 10.5f) blend(px, white, 1.f);
            } else {
                blend(px, body, inside + .5f);
                blend(px, amber, std::min(inside + .5f, 3.5f - inside));
                if (place) blend(px, amber, inside - half * .7071f + 3.f);  // the dot in the middle
            }
        }
    if (w.distance < 0) return;
    constexpr int scale = 3, top = 13;
    digits(out, w.distance, scale, top, rim, 2);
    digits(out, w.distance, scale, top, white);
}
}

// Draws the whole widget. The tile centre (64,64) is the world point. A fully
// transparent texel border is kept for bilinear filtering.
inline void paint(std::span<uint32_t, tile * tile> out, const Widget& w) noexcept {
    using detail::Ink;
    std::fill(out.begin(), out.end(), 0u);
    if (w.look == Look::none) return;
    if (w.look >= Look::goal) return detail::goal(out, w);
    const bool locked = w.look == Look::lock, ally = w.ally;
    constexpr float centre = tile * .5f;
    constexpr Ink blue{.20f, .72f, 1.f, 1.f};  // round and blue is a friend on every map, red is not
    const Ink sight = ally ? blue : Ink{1.f, .22f, .16f, 1.f}, spot = locked || ally ? sight : Ink{.72f, .90f, 1.f, .95f};
    constexpr Ink pale{.72f, .90f, 1.f, .95f}, rail{.72f, .90f, 1.f, .28f}, white{1, 1, 1, .95f};
    constexpr Ink amber{1.f, .72f, .18f, .95f}, amberRail{1.f, .72f, .18f, .22f}, lit{1.f, .95f, .70f, 1.f}, green{.35f, 1.f, .55f, .95f};
    constexpr Ink lockInk{1.f, .40f, .30f, 1.f}, lockRail{1.f, .40f, .30f, .28f}, lockRim{0, 0, 0, .55f};
    constexpr Ink rim{0, 0, 0, .40f};  // along both sides of an arc: pale blue on a bright sky is hard to see
    constexpr float pi = 3.14159265f;
    const float nextRadius = locked ? 13.f : 8.5f;  // the way to the next multi-lock, clockwise from the top
    // The arcs: 120 degrees across the top, filled from the left like the game's gauge.
    constexpr float half = pi / 3;
    struct Arc { float radius, width; int permille; Ink fill, rail; };
    const std::array<Arc, 3> arcs{{
        {armorRadius, 2.f, w.armor, pale, rail},
        {staggerRadius, w.down ? 2.5f : 2.f, w.down ? 1000 : w.stagger, w.down ? lit : amber, amberRail},
        {pulseRadius, 1.25f, w.pulse, green, {0, 0, 0, 0}},
    }};
    for (unsigned y = 1; y + 1 < tile; ++y)
        for (unsigned x = 1; x + 1 < tile; ++x) {
            const float dx = float(x) + .5f - centre, dy = float(y) + .5f - centre;
            const float r = std::sqrt(dx * dx + dy * dy);
            auto& px = out[y * tile + x];
            // Lock ring: an arc in each quadrant, open around the four axes.
            const float along = std::max(std::abs(dx), std::abs(dy)), across = std::min(std::abs(dx), std::abs(dy));
            const float ring = 1.25f + .5f - std::abs(r - ringRadius);
            if (locked && ring > 0) {
                const float offAxis = std::atan2(across, along);  // 0 on an axis, pi/4 on a diagonal
                detail::blend(px, sight, std::min(ring, (offAxis - .27f) * ringRadius));
            }
            // A tick across each gap, and the centre dot on the world point.
            // The word stands where the lowest one would be.
            if (locked && along > ringRadius - 8 && along < ringRadius + 9 && !(ally && dy > 0 && dy > std::abs(dx)))
                detail::blend(px, sight, std::min({2.f - across, along - (ringRadius - 8), ringRadius + 9 - along}));
            detail::blend(px, spot, 2.f + .5f - r);
            if (w.next >= 0 && std::abs(r - nextRadius) < 4.f) {
                const float line = 1.5f + .5f - std::abs(r - nextRadius);
                const float turn = std::atan2(-dx, dy) + pi;  // 0 straight up, clockwise
                detail::blend(px, rim, std::min(1.f - line, line + 1.5f));
                detail::blend(px, lockRail, line);
                detail::blend(px, lockInk, std::min(line, (2 * pi * float(w.next) / 1000.f - turn) * nextRadius));
            }
            if (!(dy < 0) || r < pulseRadius - 4) continue;
            const float angle = std::atan2(dx, -dy);  // 0 straight up, positive to the right
            const auto band = [&](const Arc& arc) { return arc.width + .5f - std::abs(r - arc.radius); };
            const auto edge = [&](const Arc& arc) { return (half - std::abs(angle)) * arc.radius; };
            float dark = 0;  // the rims first, so none of them lies over another arc
            for (const auto& arc : arcs)
                if (arc.permille >= 0) dark = std::max(dark, std::min({1.f - band(arc), band(arc) + 2.f, edge(arc)}));
            detail::blend(px, rim, dark);
            for (const auto& arc : arcs) {
                const float cover = std::min(band(arc), edge(arc));
                if (arc.permille < 0 || !(cover > 0)) continue;
                const float filled = std::clamp(float(arc.permille) / 1000.f, 0.f, 1.f);
                const float fill = ((2 * filled - 1) * half - angle) * arc.radius;
                detail::blend(px, arc.rail, cover);
                detail::blend(px, arc.fill, std::min(cover, fill));
            }
        }
    if (w.distance >= 0 && !ally) detail::digits(out, w.distance, 2, int(centre) + 47, white);  // centred under the ring
    if (w.locks > 0) {  // under the dot of an enemy that is not locked; the lock's ring leaves only the corner
        const int scale = locked || ally ? 3 : 5, top = int(centre) + (locked ? 36 : ally ? 10 : 14), middle = locked ? 108 : int(centre);
        detail::digits(out, w.locks, scale, top, lockRim, 2, false, middle);
        detail::digits(out, w.locks, scale, top, lockInk, 0, false, middle);
    }
    if (ally) {  // makes room for the number of multi-locks: aside of it in the lock's ring, below it otherwise
        const int top = int(centre) + (locked ? 40 : w.locks > 0 ? 36 : 12), middle = locked && w.locks > 0 ? 48 : int(centre);
        detail::word(out, detail::allyWord, 3, top, lockRim, 2, middle);
        detail::word(out, detail::allyWord, 3, top, blue, 0, middle);
    }
}

// ---------------------------------------------------------------- placement
// Full tile span in eye tangent space. The game draws its lock reticle at a
// constant screen size (ring radius 0.020 in tangent units). Here the ring is
// 0.017 up close and shrinks with range to 0.011, so a distant target is not
// buried under its own marker. Never larger than the frame's own cap.
[[nodiscard]] inline float span(float distance) noexcept {
    constexpr float nominal = .060f, floor = .040f;
    if (!(distance > 0) || !std::isfinite(distance)) return nominal;
    return std::clamp(.034f + 3.2f / distance, floor, nominal);
}
[[nodiscard]] inline std::optional<WorldMarker> marker(const targets::Snapshot& s, XrTime time) noexcept {
    if (!s.lock || time <= 0) return {};
    const auto& p = s.lock->point;
    WorldMarker m{MarkerKind::enemyLock, s.lock->owner | 1u, {p.x, p.y, p.z}, {time, tileRect(0), {true, true}}};
    const float size = span(s.distance().value_or(0.f));
    m.span = {size, size};
    return m;
}

// An enemy that is not locked.
struct Other {
    uint64_t id{};       // its lock point object: the same enemy keeps it from frame to frame
    mem::Vec3 point{};
    float distance{};    // metres from the player's AC, 0 unknown
    hudlist::Marker gauge{};  // entry 0: not in the HUD's list, only `ratio` is known
    Side side{};
    float body{};             // targets::girth
};
inline constexpr size_t maxOthers = goalTile - 1;
// `gauges` (the ones the HUD holds now) without the locked target. When there are more than fit, the nearest.
[[nodiscard]] inline size_t others(std::span<const hudlist::Marker> gauges, const targets::Snapshot& shot, std::span<Other, maxOthers> out) noexcept {
    size_t used = 0;
    for (const auto& g : gauges) {
        if (!g.key || (shot.lock && g.key == shot.lock->object)) continue;
        Other one{g.key, g.world, 0.f, g};
        if (shot.player) {
            const float x = g.world.x - shot.player->x, y = g.world.y - shot.player->y, z = g.world.z - shot.player->z;
            one.distance = std::sqrt(x * x + y * y + z * z);
        }
        if (used < out.size()) { out[used++] = one; continue; }
        auto farthest = std::max_element(out.begin(), out.end(), [](const Other& a, const Other& b) { return a.distance < b.distance; });
        if (one.distance < farthest->distance) *farthest = one;
    }
    // By identity, so that an enemy keeps its tile while the set stays the same.
    std::sort(out.begin(), out.begin() + used, [](const Other& a, const Other& b) { return a.id < b.id; });
    return used;
}
// Adds the enemies of the fire control's list (nearest first) that the HUD's list does not have, as far as there is room.
// `ratio(owner)`: AP left, 0..1, negative when it cannot be read; nothing is drawn for that, nor for a wreck.
template <class Ratio>
[[nodiscard]] size_t inSight(std::span<const targets::Candidate> seen, Ratio&& ratio, std::span<Other, maxOthers> out, size_t used) noexcept {
    const size_t listed = used;
    for (const auto& c : seen) {
        const auto end = out.begin() + listed;
        if (const auto same = std::find_if(out.begin(), end, [&](const Other& o) { return o.id == c.object; }); same != end) {
            same->point = c.point;  // of this frame; the HUD's is one behind
            same->distance = c.range;
            continue;
        }
        if (used == out.size()) continue;
        const float left = ratio(c.owner);
        if (!(left > 0)) continue;
        Other one{c.object, c.point, c.range, {}};
        one.gauge.key = c.object;
        one.gauge.ratio = left;
        out[used++] = one;
    }
    std::sort(out.begin(), out.begin() + used, [](const Other& a, const Other& b) { return a.id < b.id; });
    return used;
}
// A multi-lock weapon holds it.
[[nodiscard]] inline bool multiLocked(const Other& o, std::span<const multilock::Lock> locks) noexcept {
    return std::any_of(locks.begin(), locks.end(), [&](const auto& l) { return l.key == o.id; });
}
// The HUD keeps the enemy that was shot down in its list for some frames after the lock is gone. Its gauge stays off the flat
// HUD, and no empty one stands at the wreck.
[[nodiscard]] inline bool wreck(const Other& o, std::span<const multilock::Lock> locks) noexcept {
    return o.gauge.entry && o.gauge.ratio == 0.f && !multiLocked(o, locks);
}
// Every enemy with a multi-lock gets a place: the farthest without one makes room. Not the locked target, which has its own.
[[nodiscard]] inline size_t withLocks(std::span<const multilock::Lock> locks, const targets::Snapshot& shot, std::span<Other, maxOthers> out, size_t used) noexcept {
    const auto has = [&](const Other& o) { return multiLocked(o, locks); };
    for (const auto& l : locks) {
        if (shot.lock && l.key == shot.lock->object) continue;
        if (std::any_of(out.begin(), out.begin() + used, [&](const Other& o) { return o.id == l.key; })) continue;
        Other one{l.key, l.point, 0.f, {}};
        one.gauge.key = l.key;
        if (shot.player) {
            const float x = l.point.x - shot.player->x, y = l.point.y - shot.player->y, z = l.point.z - shot.player->z;
            one.distance = std::sqrt(x * x + y * y + z * z);
        }
        if (used < out.size()) { out[used++] = one; continue; }
        Other* farthest = nullptr;
        for (auto& o : out)
            if (!has(o) && (!farthest || o.distance > farthest->distance)) farthest = &o;
        if (farthest) *farthest = one;
    }
    std::sort(out.begin(), out.begin() + used, [](const Other& a, const Other& b) { return a.id < b.id; });
    return used;
}
// Three quarters of the locked one's size: there can be seven of them. Gone behind a wall (MarkerKind::health), but not
// with a multi-lock: its number is off the flat HUD, and the player has locked it, so it stays faintly like the lock.
[[nodiscard]] inline WorldMarker marker(const Other& o, unsigned tileIndex, XrTime time, std::span<const multilock::Lock> locks = {}) noexcept {
    WorldMarker m{multiLocked(o, locks) ? MarkerKind::distance : MarkerKind::health, o.id | 1u, {o.point.x, o.point.y, o.point.z}, {time, tileRect(tileIndex), {true, true}}};
    const float size = .75f * span(o.distance);
    m.span = {size, size};
    m.body = o.body;
    return m;
}
[[nodiscard]] inline Widget otherWidget(const Other& o, std::span<const multilock::Lock> locks = {}) noexcept {
    Widget w{-1, -1, Look::other};
    w.ally = o.side == Side::ally;
    addGauge(w, o.gauge);
    addLocks(w, locks, o.id);
    if (w.armor >= 0) w.armor = w.armor ? std::max(10, w.armor / 10 * 10) : 0;  // steps of 1 %: nobody reads more here
    return w;
}

// A waypoint of the game.
inline constexpr size_t maxGoals = signTile - goalTile;
static_assert(maxGoals == waypoints::kMost);
// The game's own digits are 9 px of 1080 high, .36 degrees on the HUD in the cockpit (measured again 2026-12-24; .88 was their
// box). These are .70, 21 of 128 texels of this span: smaller ones cannot be read in a headset.
inline constexpr float goalSpan = .075f, strikeSpan = .060f;
// The game draws a waypoint 90 px (of 1080) above its place. Here the tip is on the place itself, but the
// warning at an enemy stands clear of the arcs around the lock.
inline constexpr float strikeLift = .036f;
[[nodiscard]] constexpr Look goalLook(int icon) noexcept {
    switch (icon) {
    case waypoints::kTargetIcon: return Look::target;
    case waypoints::kStrikeIcon: return Look::strike;
    case waypoints::kPlaceIcon: return Look::place;
    case waypoints::kCautionIcon: return Look::caution;
    case waypoints::kAllyIcon: return Look::friendly;
    case waypoints::kObjectIcon: return Look::object;
    default: return Look::goal;  // none of the game's: waypoints::read() leaves those out
    }
}
[[nodiscard]] inline Widget goalWidget(const waypoints::Waypoint& w, const std::optional<mem::Vec3>& player) noexcept {
    Widget out{-1, -1, goalLook(w.icon)};
    if (w.range && player) {
        const float x = w.point.x - player->x, y = w.point.y - player->y, z = w.point.z - player->z;
        const float d = std::sqrt(x * x + y * y + z * z);
        if (d < 100000.f) out.distance = d < 1000.f ? int(d) : int(d) / 10 * 10;
    }
    return out;
}
[[nodiscard]] inline WorldMarker marker(const waypoints::Waypoint& w, unsigned tileIndex, const Pair& pair) noexcept {
    WorldMarker m{MarkerKind::goal, uint64_t(w.entry) | 1u, {w.point.x, w.point.y, w.point.z}, {pair.time, tileRect(goalTile + tileIndex), {true, true}}};
    const float size = w.strike() ? strikeSpan : goalSpan;
    m.span = {size, size};
    if (w.strike()) {
        const auto& a = pair.eye[0].optical;
        const auto& b = pair.eye[1].optical;
        const Vec ahead = plus(a.forward, b.forward), up = plus(a.up, b.up);
        const float depth = .5f * dot(minus(m.point, scale(plus(a.position, b.position), .5f)), ahead);
        if (depth > 0) m.point = plus(m.point, scale(up, .5f * depth * strikeLift));
    }
    return m;
}
// From the middle of a mark to the outside of its outermost arc.
[[nodiscard]] constexpr float clearance(const WorldMarker& m) noexcept { return m.span.y * .5f * (staggerRadius + 4.f) / (tile * .5f); }
// A waypoint at the locked target: its tip stands on the outermost arc, above the ring, as the game's stands clear of its own sight.
inline void standClear(WorldMarker& goal, const WorldMarker& lock, const Pair& pair) noexcept {
    const auto &a = pair.eye[0].optical, &b = pair.eye[1].optical;
    const Vec from = scale(plus(a.position, b.position), .5f), ahead = plus(a.forward, b.forward), up = plus(a.up, b.up), right = plus(a.right, b.right);
    const Vec to = minus(goal.point, from), at = minus(lock.point, from);
    const float far_ = .5f * dot(to, ahead), lockFar = .5f * dot(at, ahead);
    if (!(far_ > 0 && lockFar > 0)) return;
    const float x = .5f * dot(to, right) / far_ - .5f * dot(at, right) / lockFar, y = .5f * dot(to, up) / far_ - .5f * dot(at, up) / lockFar;
    const float clear = clearance(lock);
    if (!(std::abs(x) < clear && std::abs(y) < clear)) return;
    if (const float want = std::sqrt(clear * clear - x * x); y < want) goal.point = plus(goal.point, scale(up, .5f * far_ * (want - y)));
}
// The mark of the enemy that a waypoint is fixed to: the nearest one whose body it is in. Null for a place on the ground.
[[nodiscard]] inline const WorldMarker* markAt(Vec point, std::span<const WorldMarker> enemies) noexcept {
    const WorldMarker* best{};
    float nearest{};
    for (const auto& m : enemies) {
        const Vec v = minus(point, m.point);
        const float d = std::sqrt(dot(v, v));
        if (d <= std::max(scenedepth::body, m.body) && (!best || d < nearest)) { best = &m; nearest = d; }
    }
    return best;
}

// The warning at an enemy that has a sign as well: the warning keeps its place, the sign with its range goes above it. How high and how
// wide they are to either side of the tip is what goal() paints: 53 and 52 texels the sign, 30 and 18 the warning.
inline void standAbove(WorldMarker& sign, const WorldMarker& strike, const Pair& pair) noexcept {
    const auto &a = pair.eye[0].optical, &b = pair.eye[1].optical;
    const Vec from = scale(plus(a.position, b.position), .5f), ahead = plus(a.forward, b.forward), up = plus(a.up, b.up), right = plus(a.right, b.right);
    const Vec to = minus(sign.point, from), at = minus(strike.point, from);
    const float far_ = .5f * dot(to, ahead), strikeFar = .5f * dot(at, ahead);
    if (!(far_ > 0 && strikeFar > 0)) return;
    const float x = .5f * dot(to, right) / far_ - .5f * dot(at, right) / strikeFar, y = .5f * dot(to, up) / far_ - .5f * dot(at, up) / strikeFar;
    const float want = strikeSpan * 34.f / tile;  // 30 and a little air
    if (std::abs(x) < (goalSpan * 52.f + strikeSpan * 18.f) / tile && y > -goalSpan * 53.f / tile && y < want) sign.point = plus(sign.point, scale(up, .5f * far_ * (want - y)));
}

// A marker that needs no game data, for runs where nothing can be locked. Its
// point is taken once, `metres` straight ahead of the midpoint of the two eyes,
// and then stays there in the world (the coordinates the lock point comes in):
// when the head turns, the marker has to stay on the same piece of scenery. It
// goes through the same atlas, display and per-eye projection as a lock. Never
// drawn over a lock.
inline constexpr uint64_t testId = 0x7E57'0000'0000'0001ull;
inline constexpr float testDefault = 30.f, testNearest = 2.f, testFarthest = 5000.f;
[[nodiscard]] inline std::optional<Vec> testPoint(const Pair& pair, float metres) noexcept {
    const auto& a = pair.eye[0].optical;
    const auto& b = pair.eye[1].optical;
    if (!(metres >= testNearest && metres <= testFarthest) || pair.time <= 0 || !a.usable() || !b.usable()) return {};
    const Vec ahead = plus(a.forward, b.forward);
    const float length = std::sqrt(dot(ahead, ahead));
    if (!(length > 1.f)) return {};  // eyes more than 120 degrees apart: not a headset
    return plus(scale(plus(a.position, b.position), .5f), scale(ahead, metres / length));
}
// False once neither eye image holds the point: the view moved on, take a new one.
[[nodiscard]] inline bool inView(const Pair& pair, Vec point) noexcept {
    for (const auto& eye : pair.eye)
        if (const auto uv = eye.project(point); uv && uv->x > 0 && uv->x < 1 && uv->y > 0 && uv->y < 1) return true;
    return false;
}
// An eye has the point in its picture and the cabin is not in front of it. `before`: it was so in the last frame. Then the
// wedge that stands on the point may sink halfway behind the rim before it counts as gone, so that nothing flickers there.
inline constexpr float sunk = .02f;
[[nodiscard]] inline bool seen(const Pair& pair, Vec point, bool before) noexcept {
    for (const auto& eye : pair.eye)
        if (const auto uv = eye.project(point); uv && uv->x > 0 && uv->x < 1 && uv->y > 0 && uv->y < 1 && !cabinrim::hides(eye, point, before ? sunk : 0)) return true;
    return false;
}
[[nodiscard]] inline WorldMarker testMarker(const Pair& pair, Vec point, float metres) noexcept {
    WorldMarker m{MarkerKind::enemyLock, testId, point, {pair.time, tileRect(0), {true, true}}};
    const float size = span(metres);
    m.span = {size, size};
    return m;
}
// Its tile: the ring, a half AP arc and the distance in digits, which no lock shows by default.
[[nodiscard]] inline Widget testWidget(float metres) noexcept { return {500, int(std::lround(metres))}; }
// AC6VR_TEST_MARKER_GRID=<metres>, for the simulated headset: the same mark many times over, evenly spread over the left
// eye's picture, all at that distance. Which of them are dim is what scene_depth.hpp takes to be in front.
inline constexpr unsigned gridAcross = 9, gridDown = 7;
inline constexpr size_t gridMarks = size_t(gridAcross) * gridDown;
static_assert(gridMarks < MarkerFrame::maxTargets);
[[nodiscard]] inline size_t testGrid(const Pair& pair, float metres, std::span<WorldMarker, gridMarks> out) noexcept {
    const auto& e = pair.eye[0];
    if (!(metres >= testNearest && metres <= testFarthest) || pair.time <= 0 || !e.optical.usable()) return 0;
    for (unsigned i = 0; i < gridMarks; ++i) {
        const float x = std::lerp(e.l, e.r, (float(i % gridAcross) + .5f) / gridAcross), y = std::lerp(e.u, e.d, (float(i / gridAcross) + .5f) / gridDown);
        const Vec way = plus(plus(scale(e.optical.right, x), scale(e.optical.up, y)), e.optical.forward);
        // Not the lock's kind: of those only one may use a tile (marker_frame.hpp). Behind something it is dimmed as the lock.
        out[i] = {MarkerKind::distance, testId + 1 + i, plus(e.optical.position, scale(way, metres)), {pair.time, tileRect(0), {true, true}}};
        out[i].span = {.05f, .05f};
    }
    return gridMarks;
}

// ---------------------------------------------------------------- log
// What became of the markers since the last line.
struct Counts {
    unsigned captured{}, locked{};  // game thread: snapshots taken, and those with a lock
    unsigned held{};                // game thread: snapshots with the FCS circle kept from following
    unsigned goals{};               // Present thread: frames with a waypoint
    unsigned shaded{};              // Present thread: eye images where the scene's depth was at hand
    // Present thread: frames offered, frames whose capture was found, frames with a lock
    // marker, with the test marker, with enemies that are not locked; then what became of them:
    // recorded into at least one eye image, taken by the display but not drawn after all,
    // without a texture to offer, turned down by the display.
    unsigned frames{}, matched{}, lock{}, test{}, others{}, drawn{}, lost{}, waiting{}, refused{};
    bool operator==(const Counts&) const = default;
};
// Where a drawn marker landed: UV in each eye's image (0..1, y down), nothing when it is
// behind that eye, and its depth along the eyes' common axis.
enum class Drawn : uint8_t { lock, test, other, goal, sign };
struct Placed {
    bool any{};
    Drawn kind{};
    std::array<std::optional<XrVector2f>, 2> uv{};
    float depth{}, span{};
};
[[nodiscard]] inline Placed placed(const Pair& pair, const WorldMarker& m, Drawn kind) noexcept {
    Placed p{true, kind};
    for (unsigned i = 0; i < 2; ++i) p.uv[i] = pair.eye[i].project(m.point);
    const Vec ahead = plus(pair.eye[0].optical.forward, pair.eye[1].optical.forward);
    const float length = std::sqrt(dot(ahead, ahead));
    const Vec from = scale(plus(pair.eye[0].optical.position, pair.eye[1].optical.position), .5f);
    p.depth = length > 0 ? dot(minus(m.point, from), ahead) / length : 0.f;
    p.span = m.span.x;
    return p;
}
namespace detail {
// "kind=test left=0.5005,0.5000 right=0.4995,0.5000 depth=30.0m"
inline int where(char* out, size_t size, const Placed& p) noexcept {
    if (!p.any) return std::snprintf(out, size, "none");
    char eye[2][24]{};
    for (unsigned i = 0; i < 2; ++i)
        if (p.uv[i] && std::isfinite(p.uv[i]->x) && std::isfinite(p.uv[i]->y))
            std::snprintf(eye[i], sizeof eye[i], "%.4f,%.4f", p.uv[i]->x, p.uv[i]->y);
        else std::snprintf(eye[i], sizeof eye[i], "off");
    return std::snprintf(out, size, "%s left=%s right=%s depth=%.1fm",
                         p.kind == Drawn::test ? "test" : p.kind == Drawn::other ? "other" : p.kind == Drawn::goal ? "goal" : p.kind == Drawn::sign ? "friend" : "lock", eye[0], eye[1], p.depth);
}
}
// Lines for the log. `seconds` is the time the counts cover.
inline void firstLine(char* out, size_t size, const Placed& p) noexcept {
    char at[96]{};
    detail::where(at, sizeof at, p);
    std::snprintf(out, size, "markers: first draw kind=%s span=%.3f", at, p.span);
}
// `flat`: a letter for each part of the game's own sight, null while it is left alone.
inline void countLine(char* out, size_t size, const Counts& c, double seconds, unsigned drawnTotal, const Placed& last, const char* why = nullptr, const char* flat = nullptr) noexcept {
    char at[96]{};
    detail::where(at, sizeof at, last);
    char held[72]{};
    int used = c.held ? std::snprintf(held, sizeof held, " held=%u", c.held) : 0;
    if (c.shaded) used += std::snprintf(held + used, sizeof held - used, " depth=%u", c.shaded);
    if (c.goals) std::snprintf(held + used, sizeof held - used, " goals=%u", c.goals);
    std::snprintf(out, size,
        "markers: %.1fs frames=%u captured=%u locked=%u matched=%u lock=%u test=%u others=%u drawn=%u lost=%u waiting=%u refused=%u drawn_total=%u last=%s%s%s%s%s%s",
        seconds, c.frames, c.captured, c.locked, c.matched, c.lock, c.test, c.others, c.drawn, c.lost, c.waiting, c.refused, drawnTotal, at,
        flat ? " flat=" : "", flat ? flat : "", held, why ? " lost_because=" : "", why ? why : "");
}
// Written the moment one of these changes, so that what somebody saw can be placed in time.
struct Now {
    bool lock{}, down{}, gauge{};       // something is locked, it is staggered, its gauge entry was found
    Side side{};                        // whose AC the locked one is
    std::array<char, lockhud::kParts + 1> flat{};  // as in countLine, empty while there is none
    bool operator==(const Now&) const = default;
};
inline void nowLine(char* out, size_t size, const Now& n, const Widget& w, unsigned long long tick) noexcept {
    std::snprintf(out, size, "markers: now lock=%d flat=%s gauge=%d ap=%d acs=%d pulse=%d down=%d%s tick=%llu", n.lock,
                  n.flat[0] ? n.flat.data() : "none", n.gauge, w.armor, w.stagger, w.pulse, n.down,
                  n.side == Side::ally ? " side=ally" : n.side == Side::gone ? " side=ally-off" : "", tick);
}
// Every time the set of waypoints changes, or what the game does with one: what they are is still to be learned.
// `raised`: how many of `away` are arrows that the pilot sees at a higher place.
inline void goalLine(char* out, size_t size, std::span<const waypoints::Waypoint> all, size_t away, const std::optional<mem::Vec3>& player, unsigned long long tick, size_t raised = 0) noexcept {
    int used = std::snprintf(out, size, "markers: waypoints n=%zu off=%zu tick=%llu", all.size(), away, tick);
    if (raised && used > 0 && size_t(used) + 20 < size) used += std::snprintf(out + used, size - size_t(used), " raised=%zu", raised);
    for (const auto& w : all) {
        if (used < 0 || size_t(used) + 100 > size) return;
        const mem::Vec3 o = player.value_or(w.point);
        const float x = w.point.x - o.x, y = w.point.y - o.y, z = w.point.z - o.z;
        used += std::snprintf(out + used, size - size_t(used), " [icon=%d kind=%d range=%d arrow=%d at=%.1f,%.1f,%.1f dist=%.0f]", w.icon,
                              w.kind == 255 ? -1 : int(w.kind), w.range, w.arrow, w.point.x, w.point.y, w.point.z, std::sqrt(x * x + y * y + z * z));
    }
}
// "markers: multi-lock n=2 off=1 tick=... [locks=3 next=0.40 at=1.0,2.0,3.0]"
inline void multiLine(char* out, size_t size, std::span<const multilock::Lock> all, size_t away, unsigned long long tick) noexcept {
    int used = std::snprintf(out, size, "markers: multi-lock n=%zu off=%zu tick=%llu", all.size(), away, tick);
    for (const auto& l : all) {
        if (used < 0 || size_t(used) + 80 > size) return;
        used += std::snprintf(out + used, size - size_t(used), " [locks=%d next=%.2f at=%.1f,%.1f,%.1f]", l.locks, l.next, l.point.x, l.point.y, l.point.z);
    }
}
using Sink = void (*)(const char* line) noexcept;
// Milliseconds of real time. Not the display time: the simulated headset counts that in frames.
using Clock = int64_t (*)() noexcept;
inline int64_t steadyClock() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
// The clock the AC TEST recording stamps its images with; 0 where there is no Windows.
inline unsigned long long tickNow() noexcept {
#ifndef AC6_MEM_NO_WINDOWS
    return GetTickCount64();
#else
    return 0;
#endif
}
inline void logLine(const char* line) noexcept {
    (void)line;
#ifdef LOGI
    LOGI("%s", line);
#endif
}

// ---------------------------------------------------------------- atlas
// A few textures of 4x2 tiles, rewritten only when a widget changes and only
// while nobody else holds them. Returned textures are in
// PIXEL_SHADER_RESOURCE state once the commands issued here have run on the
// given queue, which is the queue the eye blit uses.
class Atlas {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    struct Slot {
        Ptr<ID3D12Resource> texture, upload;
        Ptr<ID3D12CommandAllocator> allocator;
        uint64_t issued{};
        Sheet shown;      // what the texture holds; the upload buffer holds the same
        bool shader{}, filled{};
        uint32_t* mapped{};
    };
    std::array<Slot, 4> slots;
    // Every tile as last painted: four textures take turns, and each needs the same picture.
    struct Painted {
        Sheet shows;
        std::array<std::array<uint32_t, tile * tile>, tiles> pixels{};
        std::array<SignPainter::Picture, signs> sign{};
        SignPainter painter;
    };
    std::unique_ptr<Painted> painted;
    Ptr<ID3D12Device> device;
    Ptr<ID3D12CommandQueue> queue;
    Ptr<ID3D12GraphicsCommandList> list;
    Ptr<ID3D12Fence> fence;
    uint64_t issued{};
    int current{-1};
    size_t nextSign{};  // whose turn it is to be drawn
    bool broken{};

    bool create(ID3D12Device* d, ID3D12CommandQueue* q) noexcept {
        reset();
        if (!d || !q || q->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return false;
        if (!painted) painted.reset(new (std::nothrow) Painted);
        if (!painted) return false;
        Ptr<ID3D12Device> owner;
        if (FAILED(q->GetDevice(IID_PPV_ARGS(&owner))) || owner.Get() != d) return false;
        for (auto& s : slots) {
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
            D3D12_RESOURCE_DESC t{};
            t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            t.Width = tile * columns;
            t.Height = tile * rows;
            t.DepthOrArraySize = t.MipLevels = 1;
            t.SampleDesc.Count = 1;
            t.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            if (FAILED(d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_COPY_DEST,
                                                  nullptr, IID_PPV_ARGS(&s.texture)))) return false;
            heap.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC b{};
            b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            b.Width = tile * tile * tiles * 4;
            b.Height = b.DepthOrArraySize = b.MipLevels = 1;
            b.SampleDesc.Count = 1;
            b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                  nullptr, IID_PPV_ARGS(&s.upload)))) return false;
            D3D12_RANGE none{};
            void* p{};
            if (FAILED(s.upload->Map(0, &none, &p)) || !p) return false;
            s.mapped = static_cast<uint32_t*>(p);
            if (FAILED(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s.allocator)))) return false;
        }
        if (FAILED(d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slots[0].allocator.Get(), nullptr,
                                        IID_PPV_ARGS(&list))) || FAILED(list->Close()) ||
            FAILED(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) return false;
        device = d;
        queue = q;
        return true;
    }
    // Only this object holds the texture: no eye pass or display keeps it.
    static bool unshared(ID3D12Resource* r) noexcept {
        r->AddRef();
        return r->Release() == 1;
    }
    static constexpr unsigned patience = 500;      // ms
public:
    // Waits for what the queue still has to do here: a buffer, allocator or list that is freed before is read all the same, whatever is
    // there by then. What is not finished in time stays for good instead. Not in the way of a frame: the device or the queue has changed,
    // is being taken down, or failed.
    void reset() noexcept {
        bool over = !fence || fence->GetCompletedValue() >= issued;      // a device that was removed says UINT64_MAX
        if (!over) {
            if (const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
                (void)gpuWait(fence.Get(), issued, event, patience);
                CloseHandle(event);
            }
            over = fence->GetCompletedValue() >= issued;
        }
        for (auto& s : slots) {
            if (!over) { (void)s.texture.Detach(); (void)s.upload.Detach(); (void)s.allocator.Detach(); }
            else if (s.upload && s.mapped) s.upload->Unmap(0, nullptr);
            s = {};
        }
        if (!over) { (void)list.Detach(); (void)fence.Detach(); }
        list.Reset(); fence.Reset(); device.Reset(); queue.Reset();
        issued = 0; current = -1;
    }
    ~Atlas() { reset(); }
    // True once the device could not give what the atlas needs; it stays so until reset().
    [[nodiscard]] bool failed() const noexcept { return broken; }
    // Present thread. How wide what is said on the compass will be, texels.
    [[nodiscard]] int said(const Sign& s, size_t slot) noexcept {
        if (!painted) painted.reset(new (std::nothrow) Painted);
        return painted ? painted->painter.said(s, slot) : 0;
    }
    // After update(): what the texture that it gave holds there. A new sign may take some frames: until then nobody or the one before.
    [[nodiscard]] Sign holds(size_t slot) const noexcept { return current >= 0 ? slots[size_t(current)].shown.sign[slot] : Sign{}; }
    [[nodiscard]] SignPainter::Extent extent(const Sign& s, size_t slot) noexcept { return painted ? painted->painter.extent(s, slot) : SignPainter::Extent{}; }
    // Present thread. Null when no texture can be offered for this frame.
    [[nodiscard]] ID3D12Resource* update(ID3D12Device* d, ID3D12CommandQueue* q, const Sheet& w) noexcept {
        if (broken || !d || !q) return nullptr;
        if (device.Get() != d || queue.Get() != q) {
            if (!create(d, q)) { reset(); broken = true; return nullptr; }
        }
        if (current >= 0 && slots[current].shown == w) return slots[current].texture.Get();
        const auto done = fence->GetCompletedValue();
        int pick = -1;
        for (int i = 0; i < int(slots.size()); ++i) {
            const auto& s = slots[i];
            if (i != current && s.issued <= done && unshared(s.texture.Get())) { pick = i; break; }
        }
        // Everything is still in flight: keep the last picture for one more frame.
        if (pick < 0) return current >= 0 ? slots[current].texture.Get() : nullptr;
        auto& s = slots[pick];
        for (unsigned i = 0; i < tiles; ++i) {  // only what this slot does not show already
            if (s.filled && s.shown.tile[i] == w.tile[i]) continue;
            const auto& pixels = painted->pixels[i];
            if (painted->shows.tile[i] != w.tile[i]) {
                paint(painted->pixels[i], w.tile[i]);
                painted->shows.tile[i] = w.tile[i];
            }
            uint32_t* to = s.mapped + size_t(i / columns) * tile * tile * columns + size_t(i % columns) * tile;
            for (unsigned y = 0; y < tile; ++y) std::memcpy(to + size_t(y) * tile * columns, pixels.data() + size_t(y) * tile, tile * 4);
        }
        // Drawing a sign takes some tenths of a millisecond: one a frame, the friends in turn. The others stay as they are until then.
        for (size_t n = 0; n < w.sign.size(); ++n) {
            const size_t i = (nextSign + n) % w.sign.size();
            if (painted->shows.sign[i] == w.sign[i]) continue;
            painted->painter.paint(painted->sign[i], w.sign[i], i);
            painted->shows.sign[i] = w.sign[i];
            nextSign = i + 1;
            break;
        }
        for (size_t i = 0; i < w.sign.size(); ++i) {
            if (s.filled && s.shown.sign[i] == painted->shows.sign[i]) continue;
            const auto& pixels = painted->sign[i];
            uint32_t* to = s.mapped + (size_t(signTile / columns) * tile + i / 2 * signTall) * tile * columns + i % 2 * signWide;
            for (size_t y = 0; y < size_t(signTall); ++y) std::memcpy(to + y * tile * columns, pixels.data() + y * signWide, size_t(signWide) * 4);
        }
        s.filled = false;  // until the copy is on its way
        if (FAILED(s.allocator->Reset()) || FAILED(list->Reset(s.allocator.Get(), nullptr))) {
            reset(); broken = true; return nullptr;
        }
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {s.texture.Get(), 0, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
        if (s.shader) list->ResourceBarrier(1, &barrier);
        D3D12_TEXTURE_COPY_LOCATION from{}, to{};
        from.pResource = s.upload.Get();
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = {0, {DXGI_FORMAT_R8G8B8A8_UNORM, tile * columns, tile * rows, 1, tile * columns * 4}};
        to.pResource = s.texture.Get();
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(1, &barrier);
        if (FAILED(list->Close())) { reset(); broken = true; return nullptr; }
        ID3D12CommandList* lists[]{list.Get()};
        queue->ExecuteCommandLists(1, lists);
        s.shader = true;
        s.issued = ++issued;
        if (FAILED(queue->Signal(fence.Get(), s.issued))) { reset(); broken = true; return nullptr; }
        s.shown = w;
        s.shown.sign = painted->shows.sign;
        s.filled = true;
        current = pick;
        return s.texture.Get();
    }
};

// ---------------------------------------------------------------- source
// Joins a game-thread capture to the stereo pair that shows the same frame.
class Source {
    struct Entry {
        XrTime time{};
        targets::Snapshot shot;
        std::optional<targets::Armor> armor;
        std::optional<hudlist::Marker> gauge;  // the locked target's own entry in the HUD's gauge list
        Side side{};                           // of the locked target
        float body{};                          // targets::girth of it
        std::array<Other, maxOthers> other{};
        size_t others{};
        std::array<waypoints::Waypoint, maxGoals> goal{};
        size_t goals{};
        std::array<Sign, friendtags::kMost> sign{};        // of the friends, each in its place on the board: over the AC
        std::array<Sign, friendtags::kMost> tape{};        // on the compass
        std::array<float, friendtags::kMost> found{};      // how strongly the one over the AC is seen, after a scan
        std::array<mem::Vec3, friendtags::kMost> foot{};
        std::array<bool, friendtags::kMost> here{};        // whether its AC is in this game: only then something may stand over it
        std::array<multilock::Lock, multilock::kMost> multi{};
        size_t multis{};
        [[nodiscard]] std::span<const multilock::Lock> locks() const noexcept { return {multi.data(), multis}; }
    };
    std::mutex mutex;
    std::array<Entry, 8> ring{};
    unsigned next{};
    int state{-1};  // -1 not checked, 0 other game build, 1 supported
    targets::Resolver resolver{};
    waypoints::Placer placer{};
    Sides sides{};
    Atlas atlas;
    // The game's own sight leaves the flat HUD only while this marker is drawn, and "drawn" means
    // seen in an eye image: `proven` turns true with the first one and false with every one that was
    // wanted and did not get there. AC6VR_HIDE_FLAT_LOCK_SIGHT is read once, at the first capture;
    // hideFlatSight() overrides.
    lockhud::SightGate flat{flatParts};
    int flatMode{-1};  // -1 ask the environment, 0 leave the game's sight alone, 1 hide while drawing
    bool proven{};     // Present thread
    // The game's FCS circle stays near the front (AC6VR_HOLD_FCS_CIRCLE).
    lockhud::Hold hold;
    int holdMode{-1};  // -1 ask the environment, 0 the game's own way, 1 hold, 2 switched off: give it back
    int64_t fedAt{};   // clock() of the last capture()
    static constexpr int64_t idle = 500;  // ms without a capture(): the headset is not fed
    int trial{-1};     // rehearse(): -1 ask the environment, 0 off, 1 on
    bool trialHides{}, trialHolds{};
    std::optional<int64_t> trialFrom;
    // The log: a line at the first draw of each kind, then the counts every `busy` ms while a
    // marker is wanted and every `quiet` ms otherwise.
    Counts counts{};
    unsigned drawnTotal{};
    Placed last{};
    std::optional<Placed> given;  // taken by the display last frame: drawn only if the eye pass says so
    unsigned eyesBefore{};        // markerTally.eyes when it was given
    unsigned shadedBefore{};      // markerTally.shaded at the last count line
    const char* eyesSaid{};   // markerTally.refused since the last frame, before this one's display is asked
    const char* why{};            // why the eye pass did not draw, as of the last loss
    std::optional<int64_t> lineAt;
    bool begun[5]{};   // first draw seen, by Drawn
    int othersMode{-1};  // -1 ask the environment, 0 the locked target only, 1 the enemies in sight too
    int goalsMode{-1};   // -1 ask the environment, 0 waypoints stay on the flat HUD, 1 in the world
    int lists{-1};       // the HUD's marker lists: -1 not checked, 0 other code, 1 supported
    int sights{-1};      // the fire control's candidates, as `lists`
    int ways{-1};        // the waypoints, as `lists`
    int multiMode{-1};   // -1 ask the environment, 0 multi-locks stay on the flat HUD, 1 at the enemies
    int multis{-1};      // the multi-locks, as `lists`
    size_t goneMulti{};  // how many multi-lock sights are off the flat HUD
    bool goneGauges{};   // a gauge of another enemy is off the flat HUD, by the last capture()
    size_t goneGoals{};  // how many waypoints are, or stand higher than the game has them
    size_t raisedGoals{};  // how many of them stand higher: arrows
    float goalEnd{waypoints::kArrowEnd};  // arrowEnd() of the last picture
    hudaim::Follow aimed;  // for it (Present thread)
    markercompass::Order order;  // of the friends on the compass (Present thread)
    int tagMode{-1};     // ALLY TAG
    std::array<float, friendtags::kMost> tagLevel{};  // how far each name has come, 0 to 1 (Present thread)
    XrTime tagTime{};
    int scans{-1};       // the scan of the AC, as `lists`
    scan::Echo echo;     // what it has found of the friends (game thread)
    std::optional<int64_t> automatic;  // clock() when AUTO SCAN last asked for one
    char scanned[200]{}; // the line for the log about the scan that has begun, until capture() writes it
    unsigned saidScans{}, saidFriends{};
    static constexpr unsigned mostFriends = 300;
    struct SeenFriends { // the friends as last written to the log
        unsigned marks{}, names{}, down{}, ends{}, over{}, tags{};
        bool operator==(const SeenFriends&) const = default;
    } toldFriends{};
    std::array<uintptr_t, maxOthers> sightedLast{};  // game thread: the lock points of the enemies in sight last frame
    std::array<uintptr_t, maxGoals> inEyes{};  // the waypoints an eye saw last frame; 0 none
    struct Seen {        // the waypoints as last written to the log
        size_t count{}, away{}, raised{};
        std::array<uint64_t, maxGoals> each{};
        bool operator==(const Seen&) const = default;
    } toldGoals{};
    Now told{};          // game thread: as last written to the log
    unsigned said{};     // how many of those lines: no more than `most` in one run
    static constexpr unsigned most = 1000;
    unsigned saidGoals{};  // the lines about waypoints have their own limit: an arrow can come and go with every turn
    static constexpr unsigned mostGoals = 300;
    struct SeenLocks {     // the multi-locks as last written to the log
        size_t count{}, away{};
        int locks{};
        bool operator==(const SeenLocks&) const = default;
    } toldLocks{};
    unsigned saidLocks{};
    float ahead{-1};   // the test marker: -1 ask the environment, 0 off, else metres
    std::optional<Vec> anchor;  // where the test marker stands (Present thread)
    Sink out{logLine};
    Clock clock{steadyClock};
    enum class Result { none, taken, waiting, refused };
    static constexpr unsigned flatParts = lockhud::bit(lockhud::Part::box) | lockhud::bit(lockhud::Part::ring) |
                                          lockhud::bit(lockhud::Part::arcs) | lockhud::bit(lockhud::Part::cross);
    // box, ring, arcs, cross, gauge: h hidden, s shown, a not there now, f foreign, x a write failed.
    // Null when none of them is there (the garage, loading, another build).
    static const char* letters(const lockhud::States& s, char (&out)[lockhud::kParts + 1]) noexcept {
        for (size_t i = 0; i < s.size(); ++i)
            out[i] = s[i] == lockhud::State::hidden ? 'h' : s[i] == lockhud::State::shown ? 's' :
                     s[i] == lockhud::State::absent ? 'a' : s[i] == lockhud::State::foreign ? 'f' : 'x';
        out[s.size()] = 0;
        return std::strspn(out, "a") == s.size() ? nullptr : out;
    }

    // Present thread. AC6VR_TEST_MARKER: metres ahead, or 1 for the default distance.
    float testAhead() noexcept {
        char line[120]{};
        Sink to{};
        float metres{};
        {
            std::lock_guard lock(mutex);
            if (ahead < 0) {
                ahead = 0;
#ifndef AC6_MEM_NO_WINDOWS
                wchar_t value[8]{};
                const DWORD length = GetEnvironmentVariableW(L"AC6VR_TEST_MARKER", value, 8);
                unsigned number = 0;
                bool digits = length > 0 && length < 8;
                for (DWORD i = 0; digits && i < length; ++i) {
                    digits = value[i] >= L'0' && value[i] <= L'9';
                    number = number * 10 + unsigned(value[i] - L'0');
                }
                if (digits && number == 1) ahead = testDefault;
                else if (digits && float(number) >= testNearest && float(number) <= testFarthest) ahead = float(number);
#endif
                if (ahead > 0) {
                    std::snprintf(line, sizeof line, "markers: test marker on, %.0f m ahead of the eyes (AC6VR_TEST_MARKER)", ahead);
                    to = out;
                }
            }
            metres = ahead;
        }
        if (to && line[0]) to(line);
        return metres;
    }
    static float gridAhead() noexcept {
#ifndef AC6_MEM_NO_WINDOWS
        static const float metres = [] {
            wchar_t value[6]{};
            const DWORD length = GetEnvironmentVariableW(L"AC6VR_TEST_MARKER_GRID", value, 6);
            unsigned number = 0;
            for (DWORD i = 0; i < length && length < 5; ++i) {
                if (value[i] < L'0' || value[i] > L'9') return 0.f;
                number = number * 10 + unsigned(value[i] - L'0');
            }
            return float(number);
        }();
        return metres;
#else
        return 0;
#endif
    }
    // `mark`: the marker the line is about, null when nothing was wanted. `eyes`: markerTally.eyes
    // before it was offered. Being taken is not being drawn: the eyes are copied after prepare(),
    // so what became of a frame's markers is known, and logged, one frame later.
    void record(const Pair& pair, bool matched, const WorldMarker* mark, Drawn kind, size_t rest, Result result, unsigned eyes = 0) noexcept {
        char first[200]{}, line[420]{};
        Sink to{};
        {
            std::lock_guard lock(mutex);
            to = out;
            if (given) {
                if (markerTally.eyes != eyesBefore) {
                    ++counts.drawn;
                    ++drawnTotal;
                    last = *given;
                    proven = true;
                    if (auto& seen = begun[size_t(last.kind)]; !seen) {
                        seen = true;
                        firstLine(first, sizeof first, last);
                    }
                } else {
                    ++counts.lost;
                    why = eyesSaid ? eyesSaid : "the cockpit did not take them";
                    if (std::strcmp(why, markerOutside) != 0) proven = false;
                }
                given.reset();
            }
            ++counts.frames;
            if (matched) ++counts.matched;
            if (mark && (kind == Drawn::lock || kind == Drawn::test)) ++(kind == Drawn::test ? counts.test : counts.lock);
            if (rest) ++counts.others;
            if (result == Result::taken && mark) {
                given = placed(pair, *mark, kind);
                eyesBefore = eyes;
            } else if (result == Result::waiting) ++counts.waiting;
            else if (result == Result::refused) {
                ++counts.refused;
                if (!markerTally.refused || std::strcmp(markerTally.refused, markerOutside) != 0) proven = false;
            }
            const int64_t now = clock();
            if (!lineAt) lineAt = now;  // the first frame
            if (const int64_t passed = now - *lineAt; passed >= (counts.lock || counts.test || counts.others || counts.goals ? busy : quiet)) {
                char sight[lockhud::kParts + 1]{};
                counts.shaded = markerTally.shaded - shadedBefore;
                shadedBefore = markerTally.shaded;
                countLine(line, sizeof line, counts, double(passed) * 1e-3, drawnTotal, last, counts.lost ? why : nullptr, flatMode == 1 ? letters(flat.current(), sight) : nullptr);
                counts = {};
                lineAt = now;
            }
        }
        if (!to) return;
        if (first[0]) to(first);
        if (line[0]) to(line);
    }

    bool hidesFlat() noexcept {
        if (flatMode < 0) {
#ifndef AC6_MEM_NO_WINDOWS
            wchar_t value[2]{};
            const bool set = GetEnvironmentVariableW(L"AC6VR_HIDE_FLAT_LOCK_SIGHT", value, 2) == 1;
            flatMode = set && value[0] == L'0' ? 0 : 1;
            if (set && value[0] == L'2') flat.choose(lockhud::kEveryPart);
#else
            flatMode = 0;
#endif
        }
        return flatMode == 1;
    }

    bool holdsCircle() noexcept {
        if (holdMode < 0) {
#ifndef AC6_MEM_NO_WINDOWS
            wchar_t value[5]{};
            const DWORD length = GetEnvironmentVariableW(L"AC6VR_HOLD_FCS_CIRCLE", value, 5);
            unsigned number = 0;
            bool digits = length > 0 && length < 4;
            for (DWORD i = 0; digits && i < length; ++i) {
                digits = value[i] >= L'0' && value[i] <= L'9';
                number = number * 10 + unsigned(value[i] - L'0');
            }
            holdMode = digits && number == 0 ? 0 : 1;
            if (digits) hold.choose(float(number));  // out of range (also 1): the usual limit
#else
            holdMode = 0;
#endif
        }
        return holdMode == 1;
    }
    void tickHold(const mem::Memory& m) noexcept {
        if (holdsCircle()) {
            hold.tick(m, true);
            counts.held += hold.away();
        } else if (holdMode == 2) {
            hold.tick(m, false);
            if (!hold.holding()) holdMode = 0;
        }
    }
    [[nodiscard]] bool touched() const noexcept {
        for (const auto s : flat.current())
            if (s == lockhud::State::hidden) return true;
        return hold.holding() || goneGauges || goneGoals || goneMulti;
    }

    // On unless the environment says 0.
    static bool wants(int& mode, const wchar_t* name) noexcept {
        if (mode < 0) {
            mode = 1;
#ifndef AC6_MEM_NO_WINDOWS
            wchar_t value[2]{};
            if (GetEnvironmentVariableW(name, value, 2) == 1 && value[0] == L'0') mode = 0;
#else
            (void)name;
#endif
        }
        return mode == 1;
    }
    bool wantsOthers() noexcept { return wants(othersMode, L"AC6VR_WORLD_GAUGES"); }
    bool wantsGoals() noexcept { return wants(goalsMode, L"AC6VR_WORLD_WAYPOINTS"); }
    bool wantsMulti() noexcept { return wants(multiMode, L"AC6VR_WORLD_MULTILOCK"); }
    bool counted(const mem::Memory& m) noexcept {
        if (multis < 0) multis = multilock::supported(m) ? 1 : 0;
        return multis == 1;
    }
    bool listed(const mem::Memory& m) noexcept {
        if (lists < 0) lists = hudlist::supported(m) ? 1 : 0;
        return lists == 1;
    }
    bool sighted(const mem::Memory& m) noexcept {
        if (sights < 0) sights = targets::candidatesSupported(m) ? 1 : 0;
        return sights == 1;
    }
    bool scanning(const mem::Memory& m) noexcept {
        if (scans < 0) scans = scan::supported(m) ? 1 : 0;
        return scans == 1;
    }
    // Whom the pilot's own scan shows, of the friends in `e`.
    void search(const mem::Memory& m, Entry& e) noexcept {
        e.found = {};
        const auto player = scanning(m) ? mem::localPlayer(m) : 0;
        const auto now = player ? scan::read(m, player) : std::nullopt;
        std::array<bool, friendtags::kMost> near_{};
        if (now && now->shows())
            if (const auto own = mem::physicsPose(m, player))
                for (size_t i = 0; i < near_.size(); ++i) near_[i] = e.here[i] && scan::reaches(*now, *own, e.foot[i]);
        e.found = echo.step(now, clock(), automatic, near_);
        if (echo.begun() && now && saidScans < mostFriends) {
            ++saidScans;
            std::snprintf(scanned, sizeof scanned, "markers: scan by=%s range=%.0f cone=%d kind=%u wait=%.2f shows=%.1f friends=%zu tick=%llu", echo.own() ? "pilot" : "auto", now->range,
                          now->cone, now->kind, now->wait, now->left, size_t(std::count_if(e.sign.begin(), e.sign.end(), [](const Sign& s) { return s.there; })), tickNow());
        }
    }
    // They come and go in a fifth of a second. Who is not in this game any more has no name in the very next picture.
    void stepTags(const Entry* e, bool shown, XrTime time) noexcept {
        bool on{};
        {
            std::lock_guard lock(mutex);
            if (tagMode < 0) {
                tagMode = 0;
#ifndef AC6_MEM_NO_WINDOWS
                wchar_t value[2]{};
                if (GetEnvironmentVariableW(L"AC6VR_ALLY_TAG", value, 2) == 1 && value[0] == L'1') tagMode = 1;
#endif
            }
            on = tagMode > 0;
        }
        if (!e) return;                                     // one picture without what was read for it is no reason to begin again
        const float step = tagTime && time > tagTime ? std::min(float(double(time - tagTime) * 1e-9), .1f) / .2f : 0.f;
        tagTime = time;
        for (size_t i = 0; i < tagLevel.size(); ++i) {
            auto& l = tagLevel[i];
            if (!shown || !e->here[i] || !e->sign[i].there) l = 0;
            else l = std::clamp(on ? std::max(l + step, .01f) : l - step, 0.f, 1.f);
        }
    }
    bool guided(const mem::Memory& m) noexcept {
        if (ways < 0) ways = waypoints::supported(m) ? 1 : 0;
        return ways == 1;
    }
    // Everything that was taken off the flat HUD goes back, the FCS circle too.
    void giveBack(const mem::Memory& m, int64_t now) noexcept {
        flat.stopped();
        flat.tick(m, now);
        goneGauges = false;
        if (goneGoals) goneGoals = waypoints::hide(m, {}, goneGoals);
        if (goneMulti) goneMulti = multilock::hide(m, {}, goneMulti);
        hold.tick(m, false);
    }

    bool supported(const mem::Memory& m) noexcept {
        if (state < 0) state = targets::supported(m) ? 1 : 0;
        return state == 1;
    }
public:
    Source() = default;
    explicit Source(targets::Resolver r, waypoints::Placer p = nullptr, Sides s = nullptr) noexcept : resolver(r), placer(p), sides(s) {}
    // The handle lookup calls into the game, so it is supplied by the add-on
    // (targets::character) and absent in tests and other processes.
    void resolveWith(targets::Resolver r) noexcept {
        std::lock_guard lock(mutex);
        resolver = r;
    }
    // The same for the place of a waypoint that follows something (waypoints::placeOf).
    void placeWith(waypoints::Placer p) noexcept {
        std::lock_guard lock(mutex);
        placer = p;
    }
    // And for whose AC it is. Without it all are enemies.
    void sideWith(Sides s) noexcept {
        std::lock_guard lock(mutex);
        sides = s;
    }
    // ALLY TAG of the cabin (BACKLOG 220), every frame: the friends' names are always over their ACs. Off: only after a scan of the
    // pilot's own. Until somebody says it: AC6VR_ALLY_TAG=1.
    void allyTags(bool on) noexcept {
        std::lock_guard lock(mutex);
        tagMode = on;
    }
    // AUTO SCAN of the cabin has asked for a scan, now: what it finds writes no names over the friends.
    void autoScan() noexcept {
        std::lock_guard lock(mutex);
        automatic = clock();
    }
    // Game thread, where the game writes the camera for XR display time `time`.
    void capture(const mem::Memory& m, XrTime time) noexcept {
        if (time <= 0) return;
        char line[200]{}, goals[1000]{}, multi[700]{}, search_[200]{};
        Sink to{};
        {
            std::lock_guard lock(mutex);
            fedAt = clock();
            const auto* e = snap(m, time);
            if (scanned[0]) {
                std::memcpy(search_, scanned, sizeof scanned);
                scanned[0] = 0;
                to = out;
            }
            if (e && saidGoals < mostGoals) {
                Seen now{e->goals, goneGoals, raisedGoals, {}};
                for (size_t i = 0; i < e->goals; ++i)
                    now.each[i] = uint64_t(e->goal[i].entry) << 8 | uint64_t(uint8_t(e->goal[i].icon)) << 56 | uint64_t(e->goal[i].arrow) | uint64_t(e->goal[i].range) << 1;
                if (now != toldGoals) {
                    toldGoals = now;
                    ++saidGoals;
                    goalLine(goals, sizeof goals, {e->goal.data(), e->goals}, goneGoals, e->shot.player, tickNow(), raisedGoals);
                    to = out;
                }
            }
            if (e && saidLocks < mostGoals) {
                SeenLocks now{e->multis, goneMulti};
                for (const auto& l : e->locks()) now.locks += l.locks;
                if (now != toldLocks) {
                    toldLocks = now;
                    ++saidLocks;
                    multiLine(multi, sizeof multi, e->locks(), goneMulti, tickNow());
                    to = out;
                }
            }
            if (e && said < most) {
                Now fresh{bool(e->shot.lock), e->gauge && e->gauge->down, bool(e->gauge), e->side};
                char sight[lockhud::kParts + 1]{};
                if (const char* seen = flatMode == 1 ? letters(flat.current(), sight) : nullptr) std::memcpy(fresh.flat.data(), seen, sizeof sight);
                if (fresh != told) {
                    told = fresh;
                    ++said;
                    nowLine(line, sizeof line, told, lockTile(*e), tickNow());
                    to = out;
                }
            }
        }
        if (to && line[0]) to(line);
        if (to && goals[0]) to(goals);
        if (to && multi[0]) to(multi);
        if (to && search_[0]) to(search_);
    }
    // What the locked target's tile shows.
    [[nodiscard]] static Widget lockTile(const Entry& e) noexcept {
        Widget w = widget(e.shot, e.armor);
        w.ally = e.side == Side::ally;
        if (e.gauge) addGauge(w, *e.gauge);
        if (e.shot.lock) addLocks(w, e.locks(), e.shot.lock->object);
        return w;
    }
private:
    const Entry* snap(const mem::Memory& m, XrTime time) noexcept {
        const Entry* e = supported(m) ? &gather(m, time) : nullptr;
        if (hidesFlat()) {
            std::array<uintptr_t, maxOthers> gauge{};
            size_t gauges = 0;
            for (size_t i = 0; e && i < e->others; ++i)
                if (e->other[i].gauge.entry) gauge[gauges++] = e->other[i].gauge.entry;
            flat.tick(m, time, {gauge.data(), gauges});
            goneGauges = flat.hiding() && gauges;
            // The arrow on the edge says which way to turn: it stays until the marker itself is in view. At the lower edge it is behind
            // the instruments: there it stands higher.
            std::array<uintptr_t, maxGoals> goal{};
            std::array<waypoints::Waypoint, maxGoals> up{};
            size_t goals = 0, ups = 0;
            for (size_t i = 0; e && flat.hiding() && i < e->goals; ++i) {
                const auto& w = e->goal[i];
                if (!w.arrow || std::find(inEyes.begin(), inEyes.end(), w.entry) != inEyes.end()) goal[goals++] = w.entry;
                else if (waypoints::low(w)) up[ups++] = w;
            }
            raisedGoals = ups;
            if (goals || ups || goneGoals) goneGoals = waypoints::hide(m, {goal.data(), goals}, goneGoals, {up.data(), ups}, goalEnd);
            // Only those whose number is drawn: the locked target's and the others'.
            std::array<uintptr_t, multilock::kMost> multi{};
            size_t locks = 0;
            for (size_t i = 0; e && flat.hiding() && i < e->multis; ++i) {
                const auto& l = e->multi[i];
                const auto end = e->other.begin() + e->others;
                if ((e->shot.lock && e->shot.lock->object == l.key) || std::any_of(e->other.begin(), end, [&](const Other& o) { return o.id == l.key; })) multi[locks++] = l.entry;
            }
            if (locks || goneMulti) goneMulti = multilock::hide(m, {multi.data(), locks}, goneMulti);
        } else if (flatMode == 2) {  // switched off: restore once, then never touch the game again
            flat.stopped();
            flat.tick(m, time);
            goneGauges = false;
            if (goneGoals) goneGoals = waypoints::hide(m, {}, goneGoals);
            raisedGoals = 0;
            if (goneMulti) goneMulti = multilock::hide(m, {}, goneMulti);
            flatMode = goneGoals || goneMulti ? 2 : 0;
        }
        tickHold(m);
        return e;
    }
    const Entry& gather(const mem::Memory& m, XrTime time) noexcept {
        auto& e = ring[next++ % ring.size()];
        e.time = time;
        e.shot = targets::snapshot(m);
        e.armor.reset();
        e.body = 0;
        if (e.shot.lock && resolver)
            if (const auto chr = resolver(m, e.shot.lock->owner)) {
                e.armor = targets::armor(m, chr);
                e.body = targets::girth(m, chr);
            }
        e.gauge.reset();
        e.others = 0;
        if (const bool rest = wantsOthers(); (rest || e.shot.lock) && listed(m)) {
            std::array<hudlist::Marker, hudlist::kMost> all{};
            const std::span<const hudlist::Marker> found(all.data(), hudlist::read(m, hudlist::Kind::gauge, all));
            if (e.shot.lock)
                for (const auto& g : found)
                    if (g.key == e.shot.lock->object) e.gauge = g;
            if (rest) e.others = others(found, e.shot, e.other);
        }
        if (wantsOthers() && resolver && sighted(m)) {
            std::array<targets::Candidate, maxOthers> seen{};
            const size_t n = targets::candidates(m, e.shot.lock ? e.shot.lock->owner : mem::kNoHandle, seen, sightedLast);
            for (size_t i = 0; i < seen.size(); ++i) sightedLast[i] = i < n ? seen[i].object : 0;
            e.others = inSight({seen.data(), n}, [&](uint64_t owner) {
                const auto chr = resolver(m, owner);
                const auto ap = chr ? targets::armor(m, chr) : std::nullopt;
                return ap ? ap->ratio() : -1.f;
            }, e.other, e.others);
        }
        e.multis = wantsMulti() && counted(m) ? multilock::read(m, e.multi) : 0;
        if (e.multis && wantsOthers()) e.others = withLocks(e.locks(), e.shot, e.other, e.others);
        const auto whose = [&](uint64_t owner) { return sides && targets::characterHandle(owner) ? sides(owner) : Side::enemy; };
        e.side = e.shot.lock ? whose(e.shot.lock->owner) : Side::enemy;
        for (size_t i = 0; i < e.others; ++i) {
            uint64_t owner{};
            const bool known = mem::get(m, uintptr_t(e.other[i].id) + targets::off::Point_Owner, owner);
            e.other[i].side = known && sides ? whose(owner) : Side::enemy;
            e.other[i].body = known && resolver ? targets::girth(m, resolver(m, owner)) : 0;
        }
        e.goals = wantsGoals() && guided(m) ? waypoints::read(m, placer, e.shot.player, e.goal) : 0;
        e.sign = e.tape = {};
        e.here = {};
        try {
            const auto friends = friendtags::board().all();
            for (size_t i = 0; i < friends.size(); ++i)
                if (const auto at = friendtags::foot(m, friends[i])) {
                    e.sign[i] = sign(friends[i]);
                    e.tape[i] = onCompass(friends[i]);
                    e.foot[i] = *at;
                    e.here[i] = friends[i].chr != 0;
                }
        } catch (...) { e.sign = e.tape = {}; e.here = {}; }  // no memory for a name
        search(m, e);
        ++counts.captured;
        if (e.shot.lock) ++counts.locked;
        return e;
    }
public:
    // Game thread, every camera write, headset or not, before capture(). Gives the game's sight and
    // circle back when no capture() has come for `idle` ms: stereo switched off, or a cutscene. With
    // `flatOnly`, the game's own screen, they are back in the same frame.
    // With AC6VR_HIDE_FLAT_TEST=1 also a rehearsal: the circle is held as with a headset, and while something is locked, the game's sight is taken off and given back in turns of
    // `turn` ms by the same code as in capture(), with nothing drawn in its place. For an AC TEST
    // recording: the only way to see the add-on's own writes in a run without a headset.
    static constexpr int64_t turn = 6000;
    void rehearse(const mem::Memory& m, bool flatOnly = false) noexcept {
        char line[120]{}, circle[120]{};
        Sink to{};
        {
            std::lock_guard lock(mutex);
            if (trial < 0) {
                trial = 0;
#ifndef AC6_MEM_NO_WINDOWS
                wchar_t value[2]{};
                if (GetEnvironmentVariableW(L"AC6VR_HIDE_FLAT_TEST", value, 2) == 1 && value[0] == L'1') trial = 1;
#endif
            }
            const int64_t now = clock();
            if (trial != 1) {
                if ((flatOnly || now - fedAt > idle) && touched()) giveBack(m, now + 1);
                return;
            }
            if (!supported(m)) return;
            tickHold(m);
            if (hold.away() != trialHolds) {
                trialHolds = !trialHolds;
                std::snprintf(circle, sizeof circle, "markers: circle test held=%d front=(%.0f,%.0f) tick=%llu", trialHolds, hold.rest().x, hold.rest().y, tickNow());
                to = out;
            }
            if (!targets::snapshot(m).lock) trialFrom.reset();
            else if (!trialFrom) trialFrom = now;
            const bool hide = trialFrom && (now - *trialFrom) / turn % 2 == 1;
            const int64_t at = now + 1;  // the gate takes 0 as "never"
            if (hide) flat.drawing(at);
            else flat.stopped();
            const auto& parts = flat.tick(m, at);
            if (hide != trialHides) {
                trialHides = hide;
                char sight[lockhud::kParts + 1]{};
                const char* seen = letters(parts, sight);
                std::snprintf(line, sizeof line, "markers: flat sight test hide=%d flat=%s tick=%llu", hide, seen ? seen : "none", tickNow());
                to = out;
            }
        }
        if (!to) return;
        if (circle[0]) to(circle);
        if (line[0]) to(line);
    }
    void rehearsal(bool on) noexcept {  // tests
        std::lock_guard lock(mutex);
        trial = on ? 1 : 0;
    }
    [[nodiscard]] std::optional<Entry> take(XrTime time) noexcept {
        std::lock_guard lock(mutex);
        for (const auto& e : ring)
            if (e.time == time && time > 0) return e;
        return {};
    }
    // Present thread, before the first eye. False leaves the frame untouched. `compass`: where the game's compass is seen in this frame;
    // nothing: it is not, and no friend stands on it.
    template<class Display>
    bool prepare(Display& display, const Pair& pair, ID3D12Device* device, ID3D12CommandQueue* queue, const std::optional<markercompass::Plane>& compass = {}) noexcept {
        eyesSaid = markerTally.refused;
        const auto e = take(pair.ticket());
        // An ally that is not to be locked any more has no mark. For the game's sight that counts as nothing locked: it stays off.
        auto mark = e && e->side != Side::gone ? marker(e->shot, pair.time) : std::optional<WorldMarker>{};
        if (mark) mark->body = e->body;
        const bool locked = bool(mark);
        const size_t rest = !e ? 0 : size_t(std::count_if(e->other.begin(), e->other.begin() + e->others, [&](const Other& o) { return o.side != Side::gone && !wreck(o, e->locks()); }));
        const size_t goals = e ? e->goals : 0;
        const bool friends = e && std::any_of(e->sign.begin(), e->sign.end(), [](const Sign& s) { return s.there; });
        stepTags(e ? &*e : nullptr, compass.has_value(), pair.time);      // with the compass: not in a film, before the sortie or under a menu
        // The test marker stands in only where there is nothing else; the flat sight is not its business.
        const float metres = locked || rest || goals || friends ? 0.f : testAhead();
        if (metres > 0) {
            if (!anchor || !inView(pair, *anchor)) anchor = testPoint(pair, metres);
            if (anchor) mark = testMarker(pair, *anchor, metres);
        } else anchor.reset();
        Sheet sheet;
        std::array<WorldMarker, tiles> marks;
        size_t used = 0;
        if (mark) {
            sheet.tile[0] = locked ? lockTile(*e) : testWidget(metres);
            marks[used++] = *mark;
        }
        std::array<Round, 1 + maxOthers> rounds;  // what stands at friends already
        size_t round = 0;
        if (locked && e->side == Side::ally) rounds[round++] = {marks[0].point, clearance(marks[0])};
        for (size_t i = 0; e && i < e->others; ++i) {
            const auto& o = e->other[i];
            if (o.side == Side::gone || wreck(o, e->locks())) continue;
            sheet.tile[i + 1] = otherWidget(o, e->locks());
            marks[used++] = marker(o, unsigned(i + 1), pair.time, e->locks());
            if (o.side == Side::ally) rounds[round++] = {marks[used - 1].point, clearance(marks[used - 1])};
        }
        const size_t enemies = used;
        std::array<uintptr_t, maxGoals> visible{}, before{};
        {
            std::lock_guard lock(mutex);
            before = inEyes;
        }
        for (size_t i = 0; i < goals; ++i) {
            const auto& w = e->goal[i];
            sheet.tile[goalTile + i] = goalWidget(w, e->shot.player);
            marks[used++] = marker(w, unsigned(i), pair);
            if (!w.strike()) {  // its distance would stand on the arcs of the enemy it is fixed to, locked or not
                const auto* at = markAt(marks[used - 1].point, {marks.data(), enemies});
                if (locked) standClear(marks[used - 1], marks[0], pair);
                if (at && !(locked && at == marks.data())) standClear(marks[used - 1], *at, pair);
            }
            if (seen(pair, marks[used - 1].point, std::find(before.begin(), before.end(), w.entry) != before.end())) visible[i] = w.entry;
        }
        for (size_t i = 0; i < goals; ++i)      // only what is fixed to an enemy may leave its point: a place is where it is
            for (size_t k = 0; k < goals; ++k)
                if (e->goal[k].strike() && !e->goal[i].strike() && e->goal[i].kind == 0) standAbove(marks[used - goals + i], marks[used - goals + k], pair);
        const auto ring_ = goals || friends ? hudaim::place(aimed.step(pair.time, hudaim::seen(pair), true), pair.home) : hudaim::Spot{};
        const float end = goals ? waypoints::arrowEnd(ring_, pair.home) : waypoints::kArrowEnd;
        {
            std::lock_guard lock(mutex);
            goalEnd = end;
            inEyes = visible;
            if (goals) ++counts.goals;
        }
        std::array<markercompass::Mark, friendtags::kMost> on{};
        bool written = false;
        if (friends) {
            const bool dial = compass && pair.gameBase.usable();
            const Vec here = scale(plus(pair.eye[0].optical.position, pair.eye[1].optical.position), .5f);     // in the own AC
            for (size_t i = 0; i < on.size(); ++i) {
                if (!e->sign[i].there) continue;
                const Vec foot{e->foot[i].x, e->foot[i].y, e->foot[i].z}, to = minus(foot, here);
                if (dial) on[i] = {true, e->tape[i].down, markercompass::bearing(pair.gameBase, here, foot), std::sqrt(dot(to, to)), float(atlas.said(e->tape[i], i)) * SignPainter::fine};
                if (e->found[i] > 0 || tagLevel[i] > 0) sheet.sign[friendtags::kMost + i] = e->sign[i];
            }
            order(on);
            for (size_t i = 0; i < on.size(); ++i) {
                if (!on[i].shown) continue;
                sheet.sign[i] = e->tape[i];
                sheet.sign[i].end = on[i].end;
                sheet.sign[i].bare = !on[i].named;
            }
            written = std::any_of(sheet.sign.begin(), sheet.sign.end(), [](const Sign& s) { return s.there; });
        }
        const Drawn kind = locked ? Drawn::lock : mark ? Drawn::test : rest ? Drawn::other : goals ? Drawn::goal : Drawn::sign;
        if (const float distance = gridAhead(); distance > 0) {
            std::array<WorldMarker, gridMarks> grid;
            const size_t many = testGrid(pair, distance, grid);
            sheet = {};
            sheet.tile[0] = testWidget(distance);
            auto* texture = many ? atlas.update(device, queue, sheet) : nullptr;
            return texture && display.prepareMarkers(pair, texture, std::span<const WorldMarker>(grid.data(), many));
        }
        const auto nothing = [&] {
            record(pair, bool(e), nullptr, kind, 0, Result::none);
            if (e && proven) flat.drawing(pair.time);  // nothing locked: ready, so the flat sight never flashes when a lock begins
            return false;
        };
        if (!used && !written) return nothing();
        auto* texture = atlas.update(device, queue, sheet);
        if (!texture) {
            // Cannot draw ours: the game's sight comes back. A frame where every
            // slot is still in flight is not that; the grace time covers it.
            if (atlas.failed() || !device || !queue) { proven = false; flat.stopped(); }
            record(pair, bool(e), used ? &marks[0] : nullptr, kind, rest, Result::waiting);
            return false;
        }
        if (written) used = writeFriends(*e, on, compass, ring_, {rounds.data(), round}, pair, marks, used);
        if (!used) return nothing();
        const unsigned eyes = markerTally.eyes;
        markerTally.refused = nullptr;
        const bool taken = display.prepareMarkers(pair, texture, std::span<const WorldMarker>(marks.data(), used));
        // The headset's display turns down what neither eye sees, without a word. That is no fault either: the head
        // is turned away from the target, and the game's sight must not come back on the flat HUD for it.
        if (!taken && !markerTally.refused) {
            MarkerFrame none;
            none.build(pair, std::span<const WorldMarker>(marks.data(), used));
            if (none.current(pair.time) && none.draws(pair.time, 0).empty() && none.draws(pair.time, 1).empty()) markerTally.refused = markerOutside;
        }
        record(pair, bool(e), &marks[0], kind, rest, taken ? Result::taken : Result::refused, eyes);
        if (e && proven) flat.drawing(pair.time);  // the last one was drawn, and this one was taken
        return taken;
    }
private:
    // quiet() for a name where it stands now, among what is drawn already.
    static float quietAt(const WorldMarker& name, std::span<const WorldMarker> others, Vec foot, const hudaim::Spot& ring_, const Pair& pair) noexcept {
        const auto &a = pair.eye[0].optical, &b = pair.eye[1].optical;
        const Vec from = scale(plus(a.position, b.position), .5f), ahead = scale(plus(a.forward, b.forward), .5f), up = scale(plus(a.up, b.up), .5f), right = scale(plus(a.right, b.right), .5f);
        const Vec to = minus(name.point, from), way = minus(foot, from);
        const float z = dot(to, ahead), metres = std::sqrt(dot(way, way));
        if (!(z > 0)) return 0;
        const float x = dot(to, right) / z, y = dot(to, up) / z;
        float gap = 1;
        for (const auto& o : others) {
            const Vec at = minus(o.point, from), apart = minus(o.point, foot);
            const float far_ = dot(at, ahead);
            if (!(far_ > 0) || dot(apart, apart) < 15.f * 15.f) continue;       // at the friend itself: the name is over it already
            const float w = o.span.x > 0 ? o.span.x : .08f, h = o.span.y > 0 ? o.span.y : .06f;
            gap = std::min(gap, std::max(std::abs(dot(at, right) / far_ - x) - (w + name.span.x) * .5f, std::abs(dot(at, up) / far_ - y) - (h + name.span.y) * .5f));
        }
        // The circle is in the cabin, the name in the world: into the cabin by the eye that is known in both (hudaim::seen).
        const auto& e = pair.eye[0];
        const Vec in = plus(plus(scale(e.cabin.right, dot(to, e.optical.right)), scale(e.cabin.up, dot(to, e.optical.up))), scale(e.cabin.forward, dot(to, e.optical.forward)));
        const auto off = hudaim::between({ring_.at.side, std::atan(markercompass::circleUp) + ring_.at.up}, {std::atan2(in.x, in.z), std::atan2(in.y, std::hypot(in.x, in.z))});
        const float aim = std::hypot(std::max(std::abs(off.side) - name.span.x * .5f, 0.f), std::max(std::abs(off.up) - name.span.y * .5f, 0.f));
        return nativemarker::quiet(metres, gap, aim);
    }
    // The friends, by what the texture holds: a sign that waits for its turn to be drawn is where its picture fits, or not there yet.
    size_t writeFriends(const Entry& e, const std::array<markercompass::Mark, friendtags::kMost>& on, const std::optional<markercompass::Plane>& compass, const hudaim::Spot& ring_,
                        std::span<const Round> rounds, const Pair& pair, std::array<WorldMarker, tiles>& marks, size_t used) noexcept {
        SeenFriends now;
        const std::span<const WorldMarker> others(marks.data(), used);          // of the enemies and the waypoints, and of a friend's lock
        const Vec eyes = scale(plus(pair.eye[0].optical.position, pair.eye[1].optical.position), .5f);
        for (size_t i = 0; i < on.size() && compass; ++i) {
            const auto s = atlas.holds(i);
            if (!on[i].shown || !s.there || s.name != e.tape[i].name) continue;
            const float strength = compass->glass ? markercompass::clear(ring_, on[i].at) : 1.f;
            if (!(strength > .01f)) continue;
            const auto x = atlas.extent(s, i);
            constexpr float fine = SignPainter::fine;
            const Vec at = compass->point(on[i].at + (float(x.left + x.right) * .5f - x.anchor) * fine, (SignPainter::markLine - signTall * .5f) * fine - markercompass::falls(on[i].at));
            // Who matters more stands a little nearer, and so before the others.
            const float k = 1 - .01f * float(on.size() - size_t(on[i].rank));
            WorldMarker m{MarkerKind::distance, uint64_t(1) << 63 | (i + 1), plus(eyes, scale(minus(at, eyes), k)), {pair.time, signRect(i, x.left, x.right), {true, true}}};
            m.over = strength;
            m.across = scale(compass->across, float(x.width()) * fine * k);
            m.upright = scale(compass->up, float(signTall) * fine * k);
            m.span = {std::sqrt(dot(m.across, m.across)) / markercompass::away, std::sqrt(dot(m.upright, m.upright)) / markercompass::away};  // for the log
            marks[used++] = m;
            ++now.marks; now.names += !s.bare; now.down += s.down; now.ends += s.end != 0;
        }
        std::array<SignPlace, friendtags::kMost> all{};
        for (size_t i = 0; i < all.size(); ++i)
            if (const auto s = atlas.holds(friendtags::kMost + i); (e.found[i] > 0 || tagLevel[i] > 0) && s.there && s.name == e.sign[i].name)
                all[i] = {{e.foot[i].x, e.foot[i].y, e.foot[i].z}, atlas.extent(s, friendtags::kMost + i).width()};
        placeSigns(all, rounds, pair, std::any_of(tagLevel.begin(), tagLevel.end(), [](float l) { return l > 0; }) ? signSteady : 0.f);
        for (size_t i = 0; i < all.size(); ++i) {
            if (!all[i].placed) continue;
            const int left = (signWide - all[i].width) / 2;
            WorldMarker m{MarkerKind::distance, uint64_t(1) << 62 | (i + 1), all[i].point, {pair.time, signRect(friendtags::kMost + i, left, left + all[i].width), {true, true}}};
            m.span = all[i].span;
            // A scan shows through everything. The name that is always there is fainter behind a wall, near by, and where it is in the way.
            const float level = tagLevel[i] * (tagLevel[i] > 0 ? quietAt(m, others, all[i].foot, ring_, pair) : 0.f);
            if (e.found[i] > 0 && e.found[i] >= level) m.over = e.found[i];
            else if (level > .004f) m.dim = level;
            else continue;
            marks[used++] = m;
            ++(m.over > 0 ? now.over : now.tags);
        }
        if (now != toldFriends) {
            toldFriends = now;
            char line[160]{};
            Sink to{};
            {
                std::lock_guard lock(mutex);
                if (saidFriends < mostFriends) { ++saidFriends; to = out; }
            }
            std::snprintf(line, sizeof line, "markers: friends compass=%u names=%u down=%u ends=%u over=%u tags=%u tick=%llu", now.marks, now.names, now.down, now.ends, now.over, now.tags, tickNow());
            if (to) to(line);
        }
        return used;
    }
public:
    // Milliseconds between two lines of counts: while a marker is wanted, and otherwise.
    static constexpr int64_t busy = 5000, quiet = 60000;
    // Tests, and a switch for later: metres ahead of the eyes, 0 off. See testPoint().
    void showTestMarker(float metres) noexcept {
        std::lock_guard lock(mutex);
        ahead = metres >= testNearest && metres <= testFarthest ? metres : 0.f;
    }
    // Tests, and a switch for later: also draw the enemies that are not locked (AC6VR_WORLD_GAUGES).
    void showOthers(bool on) noexcept {
        std::lock_guard lock(mutex);
        othersMode = on ? 1 : 0;
    }
    // The same for the game's waypoints (AC6VR_WORLD_WAYPOINTS).
    void showGoals(bool on) noexcept {
        std::lock_guard lock(mutex);
        goalsMode = on ? 1 : 0;
    }
    // The same for the locks of multi-lock weapons (AC6VR_WORLD_MULTILOCK).
    void showLocks(bool on) noexcept {
        std::lock_guard lock(mutex);
        multiMode = on ? 1 : 0;
    }
    // Where the "markers: ..." lines go. The add-on's log unless a test takes them.
    void logTo(Sink sink, Clock ms = steadyClock) noexcept {
        std::lock_guard lock(mutex);
        out = sink;
        clock = ms;
    }
    // Overrides the environment: true hides the game's flat sight while this one is drawn.
    // Turning it off gives the sight back at the next capture().
    void hideFlatSight(bool allow) noexcept {
        std::lock_guard lock(mutex);
        if (!allow && flatMode == 1) flat.stopped();
        flatMode = allow ? 1 : 2;  // 2: off, but one more tick to put the pointer back
    }
    // Overrides the environment: true keeps the game's FCS circle near the front. Turning it off gives
    // the circle back at the next capture().
    void holdCircle(bool on) noexcept {
        std::lock_guard lock(mutex);
        holdMode = on ? 1 : 2;
    }
    [[nodiscard]] lockhud::State circle() noexcept {
        std::lock_guard lock(mutex);
        return hold.current();
    }
    // What a part of the flat HUD's lock sight is doing, as of the last capture().
    [[nodiscard]] lockhud::State flatSight(lockhud::Part part = lockhud::Part::box) noexcept {
        std::lock_guard lock(mutex);
        return flat.current()[size_t(part)];
    }
    void reset() noexcept {
        proven = false;
        flat.stopped();
        atlas.reset();
    }
};
#if __has_include("ally_lock.hpp")
inline Side sideOf(uint64_t owner) noexcept {
    const auto& allies = allylock::board();
    return !allies.friendly(owner) ? Side::enemy : allies.on() ? Side::ally : Side::gone;
}
#else
inline constexpr Sides sideOf = nullptr;
#endif
// The add-on's instance. Outside the game the lookup refuses to call anything.
#ifndef AC6_MEM_NO_WINDOWS
inline Source source{targets::character, waypoints::placeOf, sideOf};
#else
inline Source source;
#endif

}  // namespace ac6::nativemarker
