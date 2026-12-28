#pragma once
// seat_start.hpp : the first seconds of a sortie from a seat that stands upright (BACKLOG 222, docs/body_camera.md "開幕の 5 秒").
//
// The game begins a sortie with the AC bowed down. For 2.4 s it stays so, its torso leaning ahead by 17 to 34 degrees, and then it gets up within 1.5 to 2.5 s (25 runs,
// scene::opening). The cabin has no power yet: all is black but the cockpit itself, which came up out of that lean before the pilot's eyes with nothing to tell where level is.
//
//   axes    level from the very first picture, turned to the sides with the AC and with nothing else, whatever STB and PITCH LOCK say.
//   place   where the AC had the eyes first, seen from the AC. A crouch or a sway does not reach it. Where the AC was bowed down already and stands up by more than kRises, the
//           seat comes after it softly, once, and never down again: it would sit in the hips of the AC otherwise.
//   until   kHolds seconds of play are over, and the opening is, and the cabin has its power. From there it goes over to what the settings make of it in kBack seconds: an AC
//           that stands leans by 1 degree, which makes .4 degrees a second at most. Shot down before that: at once (kFell), the fall has rules of its own (pitchlock::Wreck).
// Not on a monitor, where the picture turns with the aim and the cockpit has to go along.
#include "pitch_lock.hpp"
#include "scene_step.hpp"

namespace ac6::seatstart {

constexpr float kHolds = 5.f, kWaits = 10.f;   // seconds from the first picture that is played; and so long at most that one is waited for
constexpr float kBack = 4.f, kFell = .4f;      // seconds
constexpr float kRises = .3f, kFollows = 1.5f; // metres; 1/s
constexpr float kStep = .1f;                   // seconds: a hitch is no reason to let go by more than that

// What the frame knows of the game and the cabin, for the camera hook, which runs on the game's thread.
struct Now { uint32_t sortie{}; bool opening{}, plays{}, dark{}; };
class Said {
    std::atomic<uint32_t> sorties{};
    std::atomic<bool> opening{}, plays{}, dark{};
public:
    // Once for every frame. `unpowered`: the cabin of this sortie has not been started yet.
    void put(const scene::Step& s, bool unpowered) noexcept {
        opening.store(s.riding && s.opening, std::memory_order_relaxed);
        plays.store(s.play, std::memory_order_relaxed);
        dark.store(unpowered, std::memory_order_relaxed);
        if (s.sortie) sorties.fetch_add(1, std::memory_order_release);
    }
    [[nodiscard]] Now now() const noexcept {
        const uint32_t n = sorties.load(std::memory_order_acquire);
        return {n, opening.load(std::memory_order_relaxed), plays.load(std::memory_order_relaxed), dark.load(std::memory_order_relaxed)};
    }
};
inline Said said;

class Seat {
    uint32_t sortie{};             // the last one that was taken up
    bool on{}, plays{};            // it has a hand in the seat; the pilot has seen a picture of it
    float age{}, waited{};         // seconds
    float left{1}, lasts{kBack};   // how much of the way back there still is, 1 to 0, and how long all of it takes
    Vec goal{}, place{}, speed{};  // of the eyes, from the AC's own place: to its right, up, ahead
    XrTime last{};
public:
    struct Seen { float seconds{}, torso{}, seat{}, moved{}; bool began{}, over{}; };   // radians, metres
private:
    Seen seen;
    static float headingOf(const Camera& ground) noexcept { return std::atan2(ground.forward.x, ground.forward.z); }
    static Vec into(Vec v, float h) noexcept { const float c = std::cos(h), s = std::sin(h); return {v.x*c - v.z*s, v.y, v.x*s + v.z*c}; }
    static Vec outOf(Vec v, float h) noexcept { return into(v, -h); }
public:
    void reset() noexcept { *this = {}; }
    // 1: it alone makes the seat, 0: nothing of it is left.
    [[nodiscard]] float share() const noexcept { return on ? pitchlock::smooth(left) : 0.f; }
    // Once at its beginning, and once at its end with what it kept from the seat.
    [[nodiscard]] std::optional<Seen> take() noexcept {
        if (!seen.began && !seen.over) return {};
        const Seen out = seen;
        seen.began = false;
        if (out.over) seen = {};
        return out;
    }
    // Once for every frame. `ground`: the AC's model matrix, always level. `level`: the same turned to the sides as the seat is (pitchlock::Lock::level). `open`: the seat as it
    // would be, its position the eyes. `asked`: false on a monitor. `down`: shot down. The seat to have instead; nothing: as it would be.
    [[nodiscard]] std::optional<Camera> apply(XrTime time, const Now& now, const Camera& ground, const std::optional<Camera>& level, const Camera& open, bool asked, bool down,
                                              float units = 1.f) noexcept {
        const float dt = last && time > last ? float(uint64_t(time) - uint64_t(last))*1e-9f : 0.f;
        last = time;
        const bool fresh = std::exchange(sortie, now.sortie) != now.sortie;
        if (!asked || !ground.usable() || !open.usable()) {
            if (!asked) on = false;
            return {};
        }
        const float h = headingOf(ground);
        const Vec eyes = into(minus(open.position, ground.position), h);
        if (!down && (fresh || (now.opening && !on))) {
            on = true;
            plays = false;
            age = waited = 0;
            left = 1;
            lasts = kBack;
            goal = place = eyes;
            speed = {};
            seen = {};
            seen.began = true;
        }
        if (!on) return {};
        waited += dt;
        if (!plays) plays = now.plays || now.opening || waited > kWaits;
        else age += dt;
        if (now.opening && !down) left = 1;       // it may come late, after more than kHolds
        else if (down || (plays && age >= kHolds && !now.dark)) {
            if (down) lasts = kFell;
            left = std::max(0.f, left - std::min(dt, kStep)/lasts);
        }
        if (eyes.y > goal.y + kRises*units) goal = eyes;
        const float step = std::min(dt, kStep);
        place = {headfollow::spring(place.x, speed.x, goal.x, kFollows, step), headfollow::spring(place.y, speed.y, goal.y, kFollows, step),
                 headfollow::spring(place.z, speed.z, goal.z, kFollows, step)};
        seen.seconds += dt;
        if (left >= 1) seen.torso = std::max(seen.torso, pitchlock::lean(open, ground));
        if (!(left > 0)) {
            on = false;
            seen.over = true;
            return {};
        }
        Camera out = level && level->usable() ? *level : open;
        const float s = share();
        if (s < 1) out = steady::turned(open, steady::turnBy(scale(steady::vectorOf(steady::between(open, out)), s)));
        out.position = plus(open.position, scale(minus(plus(ground.position, outOf(place, h)), open.position), s));
        if (!out.usable()) return {};
        if (left >= 1) seen.seat = std::max(seen.seat, pitchlock::lean(out, ground));
        seen.moved = std::max(seen.moved, std::sqrt(dot(minus(out.position, open.position), minus(out.position, open.position)))/units);
        return out;
    }
};

}  // namespace ac6::seatstart
