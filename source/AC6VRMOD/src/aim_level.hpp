#pragma once
// Right thumbstick, on or off the lever, once per push (99, 129 and 135):
//   to the left the aim goes up or down to the horizon (Level). Left and right of the aim, the flight and the weapons are not touched.
//   held to the right for three seconds the view goes to its place in the seat, as with F1 and the seat's lever let go at once (ViewBack). That also
//   with either grip state, in menus and during cutscenes. It never consumes game input.
// Neither while a stick is on its glove (LEVER DETACH, 233): that thumb flies the AC.
//
// The aim is led there by its own angle, 0.09 to 0.16 seconds from wherever it was (Turn, aim_turn.hpp); the stick of the pad stays
// still for up and down meanwhile. Where the game does not hold that angle as it was read to, the stick does it, as before 42n:
// Level answers with the value it gets, up and down only, until the aim is level. A full tilt turns the aim by 72 to 95
// degrees a second (own run of 12-24, 96 movements; the user's session of the same day); how fast it is here is found out on
// the way, so that a slow setting of the game is not slow at the end as well.
//
// It stops for good, until the next push, as soon as
//   the lever says something new about up and down or the stick is wanted for something else,
//   the aim is level or has gone past it (it never turns back: no swinging),
//   the aim does not follow (a fixed lock, a scene).
#include "aim_turn.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace ac6::aimlevel {
// How far the aim is up, radians. Nothing when there is no aim camera.
[[nodiscard]] inline std::optional<float> elevation(const mem::Memory& m) noexcept {
    uintptr_t manager{}, camera{};
    float forward[3]{};
    if (!m.base() || !mem::get(m, m.base() + mem::rva::LockTgtMan, manager) || !mem::plausible(manager) ||
        !mem::get(m, manager + mem::off::LockMgr_AimCamera, camera) || !mem::plausible(camera) ||
        !mem::get(m, camera + 0x30, forward)) return {};
    const float n = forward[0]*forward[0] + forward[1]*forward[1] + forward[2]*forward[2];
    if (!(n > .98f && n < 1.02f)) return {};
    return std::asin(std::clamp(forward[1], -1.f, 1.f));
}

// The thumbstick, vertical lever input (zero when released) and permission to start a new stroke.
struct Hand { float x{}, y{}, lever{}; bool canStart{true}; };
constexpr float kFar = .7f, kRest = .35f;                       // of the thumbstick's way to the side

// One push of the thumbstick to one side, more to that side than up or down. Again when the stick has been back; one that was
// begun while the stick was wanted for something else does not count.
class Side {
public:
    explicit constexpr Side(float way) noexcept : way(way) {}
    // `free`: the stick is there, and for this.
    constexpr bool step(bool free, float x, float y) noexcept {
        x *= way;
        if (!free || !(x >= -2 && x <= 2) || !(y >= -2 && y <= 2)) { ready = false; return false; }
        const bool aside = x > kFar && x > (y < 0 ? -y : y), push = aside && ready;
        if (x < kRest) ready = true;
        if (aside) ready = false;                               // held over: once
        return push;
    }
private:
    float way;
    bool ready{};
};
constexpr float kLeft = -1, kRight = 1;

// Read the physical right stick once per XR sample, before any mapping to the game.
// A missing action breaks continuity, but a new hold can begin on the very
// next sample. Once fired, only a real return to centre can arm it again.
class ViewBack {
public:
    static constexpr uint64_t duration=3'000'000, gap=120'000;  // microseconds
    constexpr bool step(uint64_t now, const std::optional<Hand>& thumb) noexcept {
        if (!thumb || !(thumb->x>=-2 && thumb->x<=2 && thumb->y>=-2 && thumb->y<=2)) {
            timing=false;
            return false;
        }
        if (thumb->x<kRest) fired=false;
        // Strong push to start. A small drift under the start threshold
        // while still pointing right should not restart a three-second hold.
        // Never carry this tolerance across a missing sample or a new attempt.
        const bool continuous=timing && now>=last && now-last<=gap;
        if (fired || !(thumb->x>(continuous?.60f:kFar) && thumb->x>std::abs(thumb->y))) {
            timing=false;
            return false;
        }
        if (!continuous) began=now;
        last=now;
        timing=true;
        if (now-began<duration) return false;
        timing=false;
        fired=true;
        return true;
    }
    // It is not for the view now: what was held is dropped, and the stick has to come back to the middle first.
    constexpr void wait() noexcept { timing=false; fired=true; }
    [[nodiscard]] constexpr bool holding() const noexcept { return timing; }
    [[nodiscard]] constexpr uint64_t elapsed(uint64_t now) const noexcept { return timing && now>=began ? now-began : 0; }
private:
    uint64_t began{},last{};
    bool timing{},fired{};
};

enum class End : uint8_t { none, level, lever, taken, stuck, late, held };
[[nodiscard]] constexpr const char* name(End e) noexcept {
    constexpr const char* names[]{"-", "level", "the lever took over", "not for it", "the aim does not follow", "too long", "the lock has the aim"};
    return names[unsigned(e)];
}

class Level {
public:
    // Of the lever's way: more than a hand that holds it. The thumb that pushes shakes the lever along at first.
    static constexpr float kMoved = .2f, kShaken = .35f;
    static constexpr double kShakes = .15;                      // seconds
    static constexpr float kNear = .5f*kDegree;                 // level enough
    static constexpr double kFollows = .3, kLongest = 4;        // seconds
    static constexpr double kComes = .1, kTurns = .5;           // for Turn: no update of the game takes it up, or ends it

    // Once per presented frame. `hand`: nothing while the stick is not free for this. `up`: elevation().
    // `turn`: what leads the aim there, without it the stick does.
    // What the pad's stick gets, 1 = all the way up; nothing: it stays the lever's.
    std::optional<float> step(double now, const std::optional<Hand>& hand, std::optional<float> up, Turn* turn = nullptr) noexcept {
        const double dt = now - last;
        last = now;
        ended_ = End::none;
        started_ = false;
        const bool free = hand && std::isfinite(hand->x) && std::isfinite(hand->y) && std::isfinite(hand->lever);
        const bool push = side.step(free, free ? hand->x : 0, free ? hand->y : 0);
        if (!free) return stop(End::taken);
        if (!on && (!push || !hand->canStart)) { was = up; return {}; }
        if (!up || !std::isfinite(*up)) return stop(End::stuck);
        if (push && !on) {
            on = started_ = true;
            begun = moved = now;
            asked = 0;
            from = best = *up;
            sign = *up > 0 ? -1.f : 1.f;
            lever = hand->lever;
            shaken = true;
            rate = value = 0;
            was = up;
            led = nullptr;
            stick = false;
        }
        // A hand that lets the lever go back does not ask for anything. One that pushes it anywhere else does.
        if (shaken && now - begun >= kShakes) { shaken = false; lever = hand->lever; }
        if (std::abs(hand->lever - lever) > (shaken ? kShaken : kMoved) &&
            (std::abs(hand->lever) > std::abs(lever) || hand->lever*lever < 0)) return stop(End::lever);
        if (std::abs(hand->lever) < std::abs(lever)) lever = hand->lever;

        if (led) {
            using S = Turn::State;
            const auto s = led->state();
            if (s == S::level) return stop(End::level);
            if (s == S::held) return stop(End::held);
            if ((s == S::asked && now - begun <= kComes) || (s == S::going && now - begun <= kTurns)) return 0.f;
            let();                                              // the numbers do not fit: with the stick, from here
            sign = *up > 0 ? -1.f : 1.f;
            best = *up;
            was = up;
            begun = moved = now;
        }
        const float left = -*up*sign;                           // still to go; below 0 it is past
        if (left <= kNear) return stop(End::level);
        if (started_ && turn) {
            led = turn;
            led->ask();
            return 0.f;
        }
        if (now - begun > kLongest) return stop(End::late);
        const bool timed = dt > .001 && dt < .1;
        if (timed && was) {
            const float seen = (*up - *was)*sign/float(dt);     // radians a second towards the horizon
            rate += (seen - rate)*float(1 - std::exp(-dt/.02));
            // How fast this game turns at full tilt: the movement against what was asked for when it began.
            asked += (value - asked)*float(1 - std::exp(-dt/.045));
            if (asked > .5f && rate > 5*kDegree && now - begun > .07)
                fastest += (std::clamp(rate/asked, 15*kDegree, 400*kDegree) - fastest)*float(1 - std::exp(-dt/.05));
        }
        was = up;
        if ((*up - best)*sign > 1*kDegree) { best = *up; moved = now; }
        if (now - moved > kFollows) return stop(End::stuck);

        // The rest of the way takes `soft` seconds more than the way itself: as short as the frames allow, because what is
        // seen here is a picture or two old.
        const float frame = timed ? float(dt) : .011f, soft = std::max(.045f, 4*frame);
        value = std::clamp((left - rate*2*frame)/(fastest*soft), .05f, 1.f);
        stick = true;
        return sign*value;
    }
    [[nodiscard]] bool active() const noexcept { return on; }
    [[nodiscard]] bool byStick() const noexcept { return stick; }   // the last one, or this one
    // Of this step.
    [[nodiscard]] bool started() const noexcept { return started_; }
    [[nodiscard]] End ended() const noexcept { return ended_; }
    [[nodiscard]] float start() const noexcept { return from; }
    [[nodiscard]] double seconds() const noexcept { return last - begun; }
    [[nodiscard]] float fullTilt() const noexcept { return fastest; }

private:
    std::optional<float> stop(End why) noexcept {
        if (on) ended_ = why;
        on = false;
        let();
        return {};
    }
    void let() noexcept {
        if (led) led->drop();
        led = nullptr;
    }
    Side side{kLeft};
    Turn* led{};
    bool on{}, started_{}, shaken{}, stick{};
    End ended_{};
    double last{}, begun{}, moved{};
    float sign{}, from{}, best{}, lever{}, rate{}, value{}, asked{};
    float fastest{92*kDegree};                                  // radians a second at full tilt
    std::optional<float> was{};
};
}  // namespace ac6::aimlevel
