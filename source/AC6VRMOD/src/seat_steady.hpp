#pragma once
// The seat keeps to the lock sight while the own AC swings itself (BACKLOG 76, docs/body_camera.md "自分の動作で振られない座席"), and while it is hit or down
// (BACKLOG 143, "被弾とダウンで振られない座席").
//
// A blade turns the torso by 70 to 180 degrees, a stance shot by 30 to 50, the kick by 70, most of it within the first
// frames, and the seat is in that torso. While such a motion runs the seat stays where the core has the eye, but looks along the sight:
//   off     as the torso has it
//   low     of the torso's turn against the sight a part is left, 30 degrees at most
//   medium  20 degrees at most
//   high    none of it
// What the foe does to the AC is steadied by the same steps:
//   struck  a stagger, a broken guard, being thrown: along the sight as well. The game's camera trembles with the hit, the seat does not (Rest)
//   flinch  a light hit laid over what the AC is doing, 7 to 18 degrees and back in .6 s, many times a minute: the seat stays as it looked when it came,
//           against the sight. To level it out as well would be a swing of its own
//   down    shot down, until it stands again: nobody aims there. The seat is level and looks to where PITCH LOCK would (pitchlock::Lock, Fallen). With PITCH LOCK on it leans the
//           way the torso lies, by 20 degrees at most and with every step (191, pitchlock::Wreck): the view is level by itself then
//   leap    a jump: the crouch before it, the way up, the flight, the sinking in of the landing, 10 to 30 degrees forward and back (171). The seat turns with the AC as ever, but
//           it is held to the upright (upright()): against the AC's own heading, with the pitch that the aim gives it
//   foe     PITCH LOCK does it already, or STB is off: the seat goes back to the torso, softly, also in the middle of a blade
//
// How much is left: with the turn from the sight to the torso as an angle about an axis, 30 or 20 degrees * sin(angle) about the same axis. That is
// smooth for every turn of the torso, a whole spin included: there is no place where the axis flips, as with a cut-off angle at 180.
// It comes over a damper (kDamp): a blade is round in four frames, and 20 degrees in that time would be a blow.
// The sight itself may leap: an assault boost that passes the target the assist is on, 110 to 170 degrees in .3 s (tug-5). The seat goes after it at kSwift at most (Chase),
// the marks and the shots stay with the sight.
// In and out: what the seat was looking at, seen from the sight, is kept in the first frame and let go of evenly, so nothing jumps.
#include "ac6_body.hpp"
#include "head_follow.hpp"

namespace ac6::steady {

enum class Amount : uint8_t { off, medium, high, low };   // the numbers are those of STEADY: `low` came last, and a setting that was kept means what it meant
enum class Doer : uint8_t { unknown, none, own, foe, struck, flinch, down, leap };   // who moves the AC: ac6_action.hpp tells

constexpr float kMost = .34906585f, kMostLow = .52359878f;   // 20 and 30 degrees
constexpr float kDamp = .08f;         // seconds
constexpr float kLimit = body::AimFollow::Config{}.limit, kKnee = body::AimFollow::Config{}.knee;  // the seat pitches as far as it does otherwise
constexpr float kHold = .10f;         // seconds between two own motions that do not count as an end
constexpr float kBack = 1.f, kNear = .05235988f;  // and so long at most the torso is waited for, till it is within 3 degrees of the sight: the
                                      // game blends it back after the motion, and the seat would swing out to it and in again. A stance shot
                                      // keeps it for 0.75 s (measured 2026-12-24; with 0.6 s the seat swung out by 7 degrees)
constexpr float kRound = .10f;        // and so long the torso has to be there before a jump gets the seat from the sight
constexpr float kGap = .1f, kLost = .5f;   // seconds without a frame: a hitch, the time stands still over what is more than kGap; a pause
constexpr float kBlind = .1f;         // the last sight holds this long when the game's camera cannot be used
constexpr float kIn = .10f, kInMore = .30f, kOut = .25f, kOutMore = .30f;   // seconds, and more of them for every radian of the way
constexpr float kSlack = .0105f;      // .6 degrees: what the sight may tremble by in a hit. .2 to .4 to and fro ten times a second (tug-5, 2026-12-25)
constexpr float kLong = 1.f, kSettles = 1.f;   // seconds of one flinch upon the other, and then 1/s: over to the sight, for what the AC did as the first came may be long over
constexpr float kCalmIn = .10f, kCalmOut = .30f;   // seconds in which the own head gives up its own motion, and gets it back

constexpr float kSwift = 3.5f;        // radians a second that the seat goes after the sight at most, as under PITCH LOCK (pitchlock::Lock). A stick turns it by 2
constexpr float kCatches = 6.f;       // 1/s: the end of the way after it, softly

// An angle about an axis as one vector, and back.
[[nodiscard]] inline Vec vectorOf(Rot q) noexcept {
    if (q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
    const float s = std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z);
    return scale({q.x, q.y, q.z}, s > 1e-6f ? 2*std::atan2(s, q.w)/s : 2.f);
}
[[nodiscard]] inline Rot turnBy(Vec v) noexcept {
    const float a = std::sqrt(dot(v, v)), s = a > 1e-6f ? std::sin(a*.5f)/a : .5f;
    return {v.x*s, v.y*s, v.z*s, std::cos(a*.5f)};
}
[[nodiscard]] inline float angleOf(Rot q) noexcept { return 2*std::atan2(std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z), std::abs(q.w)); }
// The turn that takes the axes of `from` to those of `to`, in the axes of `from`; and the axes after a turn.
[[nodiscard]] inline Rot between(const Camera& from, const Camera& to) noexcept {
    auto in = [&](Vec v) { return Vec{dot(v, from.right), dot(v, from.up), dot(v, from.forward)}; };
    return headfollow::rotationOf(in(to.right), in(to.up), in(to.forward));
}
[[nodiscard]] inline Camera turned(const Camera& c, Rot q) noexcept {
    auto out = [&](Vec v) { v = rotate(q, v); return plus(plus(scale(c.right, v.x), scale(c.up, v.y)), scale(c.forward, v.z)); };
    return {out({1, 0, 0}), out({0, 1, 0}), out({0, 0, 1}), c.position};
}
// What is left of the torso's turn against the sight, as an angle about an axis.
[[nodiscard]] inline Vec left(Rot torso, Amount amount) noexcept {
    if (amount != Amount::medium && amount != Amount::low) return {};
    return scale({torso.x, torso.y, torso.z}, 2*torso.w*(amount == Amount::low ? kMostLow : kMost));   // 2 w (x y z) = axis * sin(angle)
}
// The seat that looks along the lock sight: the heading of the game's own camera, its pitch as far as the seat follows it
// (the ring moves on alone beyond that), level. `locked`: 0 to 1, how much of the pitch is left out (pitch_lock.hpp).
[[nodiscard]] inline std::optional<Camera> sight(Camera aim, const Camera& ground, float locked = 0) noexcept {
    if (!aim.usable() || !ground.usable()) return {};
    if (locked > 0) {   // a camera that is shaken by a hit rolls: not the seat
        aim.right = minus(aim.right, scale(ground.up, dot(aim.right, ground.up)*locked));
        const float r = std::sqrt(dot(aim.right, aim.right));
        if (!(r > .5f)) return {};
        aim.right = scale(aim.right, 1/r);
    }
    const Vec up = minus(ground.up, scale(aim.right, dot(aim.right, ground.up)));
    const float n = std::sqrt(dot(up, up));
    if (!(n > .5f)) return {};
    Camera out{aim.right, scale(up, 1/n), {}, aim.position};
    out.forward = cross(out.right, out.up);
    const float pitch = body::AimFollow::soft(std::atan2(dot(aim.forward, out.up), dot(aim.forward, out.forward)), kLimit, kKnee)*(1 - locked);
    const float c = std::cos(pitch), s = std::sin(pitch);
    const Vec ahead = out.forward;
    out.forward = plus(scale(ahead, c), scale(out.up, s));
    out.up = minus(scale(out.up, c), scale(ahead, s));
    if (!out.usable()) return {};
    return out;
}

// The seat as it stands on an AC that does not lean: the heading of `torso`, level, and pitched by `pitch` (what the aim gives the seat, up positive, radians).
[[nodiscard]] inline std::optional<Camera> upright(const Camera& torso, const Camera& ground, float pitch) noexcept {
    if (!torso.usable() || !ground.usable() || !std::isfinite(pitch)) return {};
    const Vec& up = ground.up;
    Vec flat = minus(torso.forward, scale(up, dot(torso.forward, up)));
    const float n = std::sqrt(dot(flat, flat));
    if (!(n > .2f)) return {};
    flat = scale(flat, 1/n);
    const float c = std::cos(pitch), s = std::sin(pitch);
    return Camera{cross(up, flat), minus(scale(up, c), scale(flat, s)), plus(scale(flat, c), scale(up, s)), torso.position};
}

// The sight while the AC is being hit: upright, and it goes along only with what is more than kSlack. A stick turns it as ever, .6 degrees behind.
class Rest {
    float heading{}, pitch{};
    bool rests{};
public:
    [[nodiscard]] Camera apply(const Camera& to, const Camera& ground, bool on) noexcept {
        const Vec& up = ground.up;
        const float high = std::clamp(dot(to.forward, up), -1.f, 1.f), p = std::asin(high);
        Vec flat = minus(to.forward, scale(up, high));
        const float n = std::sqrt(dot(flat, flat)), h = std::atan2(to.forward.x, to.forward.z);
        if (!(n > .05f)) { rests = false; return to; }
        flat = scale(flat, 1/n);
        if (!on || !rests) { heading = h; pitch = p; }
        rests = on;
        const float by = std::clamp(std::remainder(heading - h, 6.2831853f), -kSlack, kSlack);
        heading = h + by;
        pitch = p + std::clamp(pitch - p, -kSlack, kSlack);
        flat = plus(scale(flat, std::cos(by)), scale(cross(up, flat), std::sin(by)));
        const float c = std::cos(pitch), s = std::sin(pitch);
        return {cross(up, flat), minus(scale(up, c), scale(flat, s)), plus(scale(flat, c), scale(up, s)), to.position};
    }
};

// The sight as the seat goes after it: heading and pitch, each at `swift` at most. Slower than that it is the sight itself, to the last bit.
class Chase {
    struct Way {
        float was{}, off{}, pace{}, went{};   // where the sight was; how far what the seat goes by is from it now, how fast that closes, and its way in this frame
        void apply(float is, float gap, float dt, float swift, bool on) noexcept {
            const float gone = std::remainder(is - was, 6.2831853f);
            was = is;
            if (!on) { off = pace = went = 0; return; }
            const float most = swift*gap, goes = std::clamp(gone, -most, most);
            off = std::remainder(off - (gone - goes), 6.2831853f);
            went = goes;
            if (off == 0 || !(dt > 0)) return;
            float speed = pace;
            float next = headfollow::spring(off, speed, 0, kCatches, dt);
            if (const float step = goes + next - off; std::abs(step) > most) {
                next = off + std::copysign(most, step) - goes;
                speed = (next - off)/dt;
            }
            const bool there = std::abs(next) < 1e-3f && std::abs(goes) < most;
            went += (there ? 0 : next) - off;
            off = there ? 0 : next;
            pace = there ? 0 : speed;
        }
    } heading, pitch;
    bool primed{};
public:
    // `gap`: seconds since the last frame; `dt`: those of them that count for what moves by itself. `on`: the seat is held to it; else it is the sight itself. `swift` 0: always.
    [[nodiscard]] Camera apply(const Camera& to, const Camera& ground, float gap, float dt, float swift, bool on) noexcept {
        const Vec& up = ground.up;
        const float high = std::clamp(dot(to.forward, up), -1.f, 1.f), p = std::asin(high);
        Vec flat = minus(to.forward, scale(up, high));
        const float n = std::sqrt(dot(flat, flat));
        if (!(n > .05f)) { primed = false; return to; }
        on = on && primed && swift > 0;
        heading.apply(std::atan2(to.forward.x, to.forward.z), gap, dt, swift, on);
        pitch.apply(p, gap, dt, swift, on);
        primed = true;
        if (heading.off == 0 && pitch.off == 0) return to;
        flat = scale(flat, 1/n);
        flat = plus(scale(flat, std::cos(heading.off)), scale(cross(up, flat), std::sin(heading.off)));
        const float c = std::cos(p + pitch.off), s = std::sin(p + pitch.off);
        return {cross(up, flat), minus(scale(up, c), scale(flat, s)), plus(scale(flat, c), scale(up, s)), to.position};
    }
    [[nodiscard]] float behind() const noexcept { return std::max(std::abs(heading.off), std::abs(pitch.off)); }   // radians
    [[nodiscard]] float went() const noexcept { return std::sqrt(heading.went*heading.went + pitch.went*pitch.went); }
};

class Seat {
    enum class Base : uint8_t { sight, rest, level, upright };   // what the seat is held against
public:
    // One motion, for the log: seconds, and how far torso and seat were from the sight at most, in degrees. `by`: none of those for an own one.
    struct Seen { float seconds{}, torso{}, seat{}; bool struck{}; Doer by{Doer::own}; };
private:
    Amount path = Amount::off;     // off: the torso itself
    Base base = Base::sight;
    bool keeps{};                  // a flinch: the seat is held to `kept` against the base, not to the base itself
    Rot kept{0, 0, 0, 1};
    float flinched{};              // seconds
    Rest rest;
    Chase chase;
    Vec offset{};                  // what the path was changed over from, in the axes of the seat
    Vec part{};                    // what is left, behind the damper
    float since{}, lasts{}, quiet{}, round{}, blind{}, calms{};
    std::optional<Camera> seen_;   // the last sight
    Rot shown{0, 0, 0, 1};         // the seat of the last frame, from the base
    Camera stood{};                // and in the world
    Camera toWas{}, uprightWas{};  // the sight and the upright of the last frame
    XrTime last{};
    uint64_t generation{};
    bool primed{};
    Seen seen{};
    std::optional<Seen> over;
public:
    void reset() noexcept { *this = {}; }
    [[nodiscard]] bool active() const noexcept { return path != Amount::off || since < lasts; }
    // The seat keeps to the sight, whatever the torso does (head_follow.hpp).
    [[nodiscard]] bool fixed() const noexcept { return path != Amount::off; }
    // It is held to the upright, in a jump.
    [[nodiscard]] bool leaps() const noexcept { return fixed() && base == Base::upright; }
    // 0 to 1: it is held against a hit or a jump. The own head, which would nod through the view, is held with it, as under PITCH LOCK.
    [[nodiscard]] float calm() const noexcept { return calms*calms*(3 - 2*calms); }
    [[nodiscard]] std::optional<Seen> take() noexcept { return std::exchange(over, {}); }
    // Once for every frame, also when nothing is to do: the way the seat has to look, nothing = as the torso has it.
    // `aim`: the game's own camera of this frame. `torso`: the seat's axes without this. `may`: the pilot has the AC, or it is down. `level`: for Doer::down.
    // `swift`: radians a second that the seat goes after the aim at most; 0, on a monitor: as fast as it goes. `stands`: upright(), for Doer::leap, in every frame.
    [[nodiscard]] std::optional<Camera> apply(XrTime time, const Camera& aim, const Camera& ground, const Camera& torso, uint64_t source,
                                              Amount amount, Doer doer, bool may = true, float locked = 0, const std::optional<Camera>& level = {}, float swift = kSwift, const std::optional<Camera>& stands = {}) noexcept {
        const float gap = primed && time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : -1.f;
        const bool anew = !primed || source != generation || gap < 0 || gap > kLost;
        const float dt = std::min(gap, kGap);
        auto to = sight(aim, ground, locked);
        blind = to || anew ? 0 : blind + dt;
        if (!to && !anew && blind <= kBlind) to = seen_;
        seen_ = to;
        last = time;
        generation = source;
        const bool levels = level && level->usable();
        const bool upright = stands && stands->usable();
        if (doer == Doer::leap && !upright) doer = Doer::none;
        if (doer == Doer::down && !levels) doer = Doer::struck;
        if (!to && doer == Doer::down) to = level;        // nobody aims there
        if (!to || !torso.usable()) { path = Amount::off; base = Base::sight; keeps = false; since = lasts = calms = 0; primed = false; return {}; }
        // As long as it is held to the sight, also on the way back to the torso. Lying there it is held to the horizon, and the camera goes where it likes.
        to = chase.apply(*to, ground, gap, dt, swift, !anew && (path != Amount::off || since < lasts) && base != Base::level && base != Base::upright);
        const Camera even = rest.apply(*to, ground, base == Base::rest && !anew);
        const auto axes = [&](Base b) { return b == Base::sight ? *to : b == Base::upright && upright ? *stands : b == Base::level && levels ? *level : even; };
        const Camera from = axes(base);
        Rot torsoFrom = between(from, torso);
        // A jump out of a blade, a quick boost or a stagger, and the torso is still turned aside: the sight has the seat until it has come round, as it would without the jump, and has
        // stayed there for kRound: it swings through at up to 5 degrees a frame.
        round = doer == Doer::leap && !anew && !(angleOf(between(from, *stands)) > kNear) && !(chase.behind() > kNear) ? round + dt : 0;
        if (doer == Doer::leap && !anew && path != Amount::off && !keeps && (base == Base::sight || base == Base::rest) && quiet + dt < kBack && round < kRound) doer = Doer::none;
        // Between two swings of a combo nothing is let go of. The foe's doing ends it at once where PITCH LOCK has it.
        const bool holds = doer == Doer::own || doer == Doer::struck || doer == Doer::flinch || doer == Doer::down || doer == Doer::leap;
        quiet = holds ? 0 : quiet + std::max(dt, 0.f);
        const bool stays = !anew && path != Amount::off && doer != Doer::foe && (quiet < kHold || (!keeps && quiet < kBack && (angleOf(torsoFrom) > kNear || chase.behind() > kNear)));
        const bool wanted = may && amount != Amount::off && (holds || stays);
        const Amount next = wanted ? amount : Amount::off;
        const Base onto = !wanted || doer == Doer::own ? Base::sight : doer == Doer::down ? Base::level : doer == Doer::leap ? Base::upright :
                          holds || base == Base::level || (base == Base::upright && !upright) ? Base::rest : base;
        const bool keep = wanted && (doer == Doer::flinch || (!holds && keeps));
        if (onto != base) {                               // the same seat, seen from there. As the AC falls the game may cut to another camera: the seat does not
            const Camera now = axes(onto);
            const Camera& before = onto == Base::upright ? uprightWas : toWas;
            // Into a jump it comes with the torso, or from what it was held to before. Out of it the torso, whose heading the upright has, may leap aside in this very frame.
            const bool still = onto == Base::upright ? path == Amount::off : base == Base::upright && wanted;
            if (!anew) shown = onto == Base::level ? between(now, stood) : still ? between(before.usable() ? before : now, stood) : between(now, turned(from, shown));
            torsoFrom = between(now, torso);
        }
        if (keep && (!keeps || anew)) {
            kept = anew ? torsoFrom : shown;
            flinched = 0;
        } else if (keep) {
            flinched += dt;
            if (flinched > kLong) kept = turnBy(scale(vectorOf(kept), std::exp(-kSettles*dt)));
        }
        const bool changes = next != path || onto != base || keep != keeps;
        base = onto;
        keeps = keep;
        const Rot swing = keeps ? body::mul(inverse(kept), torsoFrom) : torsoFrom;
        const Vec goal = left(swing, next);
        Vec step = scale(minus(goal, part), 1 - std::exp(-dt/kDamp));
        if (chase.behind() > 0) {                         // both together at kSwift at most: the AC comes round as well, and what is left of its turn goes to and fro with that
            const float room = std::max(0.f, swift*dt - chase.went()), way = std::sqrt(dot(step, step));
            if (way > room) step = scale(step, room/way);
        }
        part = anew || changes ? goal : plus(part, step);
        if (anew) {                                       // a pause, another AC: nothing to come from
            path = next;
            since = lasts = 0;
            seen = {};
        } else if (changes) {
            if (path == Amount::off) { seen = {}; if (doer == Doer::leap) seen.by = doer; }
            else if (next == Amount::off) { seen.struck = doer == Doer::foe; over = seen; }
            const bool in = next != Amount::off;
            path = next;
            offset = vectorOf(body::mul(inverse(on(torsoFrom)), shown));
            const float way = std::sqrt(dot(offset, offset));
            since = 0;
            lasts = in ? kIn + kInMore*way : kOut + kOutMore*way;
        } else {
            since = std::min(since + dt, lasts);
        }
        primed = true;
        Rot now = on(torsoFrom);
        if (since < lasts) {
            const float x = since/lasts;
            now = body::mul(now, turnBy(scale(offset, 1 - x*x*(3 - 2*x))));
        }
        shown = now;
        const bool hit = path != Amount::off && base != Base::sight;
        calms = anew ? float(hit) : std::clamp(calms + (hit ? dt/kCalmIn : -dt/kCalmOut), 0.f, 1.f);
        if (path != Amount::off) {
            seen.seconds += std::max(dt, 0.f);
            seen.torso = std::max(seen.torso, angleOf(swing)*57.29578f);
            seen.seat = std::max(seen.seat, angleOf(keeps ? body::mul(inverse(kept), now) : now)*57.29578f);
            if (holds && doer != Doer::leap && (seen.by == Doer::leap || (doer != Doer::own && (seen.by == Doer::own || seen.by == Doer::flinch || doer == Doer::down)))) seen.by = doer;
        }
        stood = path == Amount::off && since >= lasts ? torso : turned(axes(base), now);
        toWas = *to;
        uprightWas = upright ? *stands : Camera{};
        if (path == Amount::off && since >= lasts) return {};
        auto out = stood;
        out.position = torso.position;
        if (!out.usable()) return {};
        return out;
    }
private:
    [[nodiscard]] Rot on(Rot torsoFrom) const noexcept {
        if (path == Amount::off) return torsoFrom;
        return keeps ? body::mul(kept, turnBy(part)) : turnBy(part);
    }
};

// The place of the seat where an own motion begins. With the aim up or down a blade tilts the whole AC at once, about a point in its
// legs: 31 degrees in one frame, and the torso is 0.47 m from where it was (measured 2026-12-24, docs/body_camera.md). Seat takes the
// turn out; this keeps the place in that frame and lets go of it evenly. Whatever else moves the AC moves the seat as well.
class Place {
    Vec was{};            // the eye in the last frame, from the place of the AC itself (its model matrix)
    float tilt{};         // of the drawn AC against that matrix, radians
    Vec kept{};
    float since{}, lasts{};
    XrTime last{};
    uint64_t generation{};
    bool primed{};
    [[nodiscard]] Vec rest() const noexcept {
        if (!(since < lasts)) return {};
        const float x = since/lasts;
        return scale(kept, 1 - x*x*(3 - 2*x));
    }
public:
    static constexpr float kTilt = .1f;               // radians in one frame, 6 degrees
    static constexpr float kFrom = .12f, kMost = 1.f; // metres
    static constexpr float kLasts = .30f;             // seconds
    void reset() noexcept { *this = {}; }
    // Once for every frame: what to add to the place of the seat. `eye`: where the drawn torso has it. `foot`: the place of the model matrix.
    // `tilted`: body::DrawnEase::turned. `held`: Seat::fixed() of this frame.
    [[nodiscard]] Vec apply(XrTime time, Vec eye, Vec foot, float tilted, uint64_t source, bool held, float units = 1.f) noexcept {
        const float dt = primed && source == generation && time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : -1.f;
        const Vec here = minus(eye, foot);
        if (dt < 0 || dt > kGap) {
            since = lasts = 0;
        } else {
            since = std::min(since + dt, lasts);
            const Vec jump = minus(here, was);
            const float way = std::sqrt(dot(jump, jump))/units;
            if (held && std::abs(tilted - tilt) > kTilt && way > kFrom && way < kMost) {
                kept = minus(rest(), jump);
                since = 0;
                lasts = kLasts;
            }
        }
        was = here;
        tilt = tilted;
        last = time;
        generation = source;
        primed = true;
        return rest();
    }
};

// The sample with the seat looking along `axes`, turned about the eye: it stays where the torso has it. The covers of the arms stay with the AC.
[[nodiscard]] inline std::optional<BodySample> seated(const BodySample& in, const Camera& axes, float units = Limits{}.unitsPerMetre) noexcept {
    const auto seat = in.profile.mounted(in.model, in.torso, units);
    if (!seat || !axes.usable()) return {};
    BodySample out = in;
    out.torso.right = axes.right;
    out.torso.up = axes.up;
    out.torso.forward = axes.forward;
    const Vec arm = minus(seat->position, in.torso.position);
    const Vec local{dot(arm, in.torso.right), dot(arm, in.torso.up), dot(arm, in.torso.forward)};
    out.torso.position = minus(seat->position, plus(plus(scale(axes.right, local.x), scale(axes.up, local.y)), scale(axes.forward, local.z)));
    // From the seat's axes to those before, and from there to the AC's: the pitch that is already in the sample.
    const Rot pitch{-std::sin(in.tilt*.5f), 0, 0, std::cos(in.tilt*.5f)};
    out.turn = body::mul(in.turn.value_or(pitch), between(in.torso, axes));
    if (!out.torso.usable()) return {};
    return out;
}
}  // namespace ac6::steady
