#pragma once
// PITCH LOCK (BACKLOG 98, 114, 116, 177; docs/body_camera.md "ピッチロック"): against motion sickness, on while the lever in the cockpit is down.
//
// Since 177 it levels the pilot's view alone (view_level.hpp), and the seat goes on as it does without the lock. What follows is the seat that is locked itself,
// as it was until 42p: with kSeatToo it is so again, and STB takes its softness and its heading in a fall from here in any case.
//
// Locked, the seat never tilts, whatever the AC does: the aim up or down, a hit, a stagger, shot down on its knees, a boost of
// any kind. It is level, turns to the sides with the AC and goes where the torso goes. What makes the damage felt otherwise
// (sparks, noise, sound, light) does not come through here; neither do the aim, the shots and the marks.
//   To the sides: with the AC itself (its model matrix, always level). The torso stands straight on it but for the swings of a motion:
//     a hit throws it by 20 to 90 degrees at up to 1700 a second, a quick boost to the side by 53. None of that reaches the seat.
//     Only what the pilot does himself, a blade or a kick, turns the seat as well, and there STB has its say (seat_steady.hpp); and
//     shot down the seat turns to where the torso has come to lie, and back, but only while the screens are dark (Fallen).
//     In the wind-up of an assault boost the AC itself is turned aside, and comes back as it takes off: there the seat goes by the sight (windUp).
//     The model matrix may come round by 75 degrees in one frame, and the torso takes ten frames for the same turn: the seat then goes as fast as
//     the torso does and never faster than it (docs/body_camera.md).
//   The place: the torso's. While the AC is struck, only softly after it (Sway).
//
// The seat without the lock is worked out in every frame as well, and the lever goes over from the one to the other in half a second. With
// the lever up the seat is exactly the one it always was. What STB steadies then in a hit and a fall (BACKLOG 143) takes from here how softly the place goes, and where
// a seat looks to while the AC lies there (level()).
#include "seat_steady.hpp"

namespace ac6::pitchlock {

// Since 177 PITCH LOCK levels the pilot's view (view_level.hpp) and the seat leans as it does without it. true: the seat as well, as until 42p.
inline constexpr bool kSeatToo = false;

constexpr float kLever = .5f;     // seconds from the one seat to the other
constexpr float kGap = .1f;       // seconds without a frame: nothing to come from
// STB in a boost (116): how softly the place goes after the torso, 1/s. A quick boost throws the torso by 2 m and 75 degrees within 0.3 s.
[[nodiscard]] constexpr float rushes(steady::Amount a) noexcept { return a == steady::Amount::low ? 7.f : a == steady::Amount::medium ? 5.f : a == steady::Amount::high ? 2.5f : 0.f; }
// And while the AC is hit (143): the torso is thrown by 2 to 5 m in a stagger, by .25 m in a flinch.
[[nodiscard]] constexpr float hits(steady::Amount a) noexcept { return a == steady::Amount::low ? 4.f : a == steady::Amount::medium ? 3.f : a == steady::Amount::high ? 1.5f : 0.f; }
// A quick boost, an assault boost, its start and end and its dodge; by the kind of the state of the whole body or by its motion (ac6_action.hpp). The kick
// out of an assault boost is an attack of its own.
[[nodiscard]] constexpr bool rush(int kind, int motion) noexcept {
    const int m = motion >= 100000 && motion < 200000 ? motion - 100000 : motion;
    if (m == 26830) return false;
    return kind == 9 || kind == 103 || kind == 127 || kind == 130 || kind == 134 || kind == 139 || kind == 140 ||
           (m >= 22700 && m < 22720) || (m >= 26800 && m < 26860);
}
// A jump: the crouch and the push (22900, 22910), whatever the whole body does in the air (+100000: up on the boosters, falling, boosting there), and the landing (4200 and on, 25030, 25200).
// The kinds 4 and 5 are the jump, 6 a boost in the air, 7 the flight and 8 the landing. The torso leans forward by 22 degrees in the crouch, by 10 to 18 on the way up, by 30 in a hard landing.
// A blade, a hit and an assault boost in the air are none: ask for those first.
// `kind` and `motion` are what the game's table says of the state the AC is in, `plays` is the motion that plays. The states of the crouch say nothing of themselves there, kind 0 and
// motion -1 (2026-12-26), and its first frame tips the torso by 9 degrees at once: who asks the table alone lets that through to the seat.
[[nodiscard]] constexpr bool leap(int kind, int motion, int plays) noexcept {
    return (plays >= 22900 && plays < 23000) || (kind >= 4 && kind <= 8) || (motion >= 100000 && motion < 200000) || (motion >= 22900 && motion < 23000) ||
           (motion >= 4200 && motion < 4300) || (motion >= 25030 && motion < 25040) || (motion >= 25200 && motion < 25210);
}
// The wind-up of an assault boost, half a second (136). The game turns the AC towards the target in it, by up to 12 degrees within a frame; what holds the AC to
// the sight may turn it back in the next one. In 7 of 9 boosts of the user's run of 2026-12-24 it went to and fro 19 times a second until it took off, and the
// seat with it. Also without that the AC stands up to 25 degrees beside the sight from its first frames on, waits so for up to 0.65 s more (26801), and is back on the
// sight within 0.1 s of the take-off (26820), with the target held (strafe-windup-4, tug-5, 2026-12-25). The sight itself, the game's camera, hardly moves meanwhile. So
// the seat goes by the sight: what the two were apart before fades out at kWindUp, 1/s. Nobody knows the sight: softly after the AC, with a spring of kWindUp.
// Soon after the take-off the AC may fly past the target, and the sight and the AC go round by 160 degrees at up to 1800 a second: the seat does kSwift of it, and the rest softly.
constexpr float kWindUp = 6.f;
[[nodiscard]] constexpr bool windUp(int motion) noexcept {
    const int m = motion >= 100000 && motion < 200000 ? motion - 100000 : motion;
    return m == 26800 || m == 26801;
}
// Where the game's camera looks to the side, as the headings of Lock. Nothing when it looks almost straight up or down.
[[nodiscard]] inline std::optional<float> headingOf(Vec forward) noexcept {
    if (!finite(forward) || !(forward.x*forward.x + forward.z*forward.z > .03f*dot(forward, forward))) return {};
    return std::atan2(forward.x, forward.z);
}
// Shot down, until the AC stands again. It gets up with a motion that also ends a jump: only right after it has lain there.
class Down {
    bool lay{};
public:
    static constexpr int kGetsUp = 25200;
    void reset() noexcept { lay = false; }
    [[nodiscard]] bool apply(bool felled, std::optional<int> motion) noexcept { return lay = felled || (lay && motion && *motion == kGetsUp); }
};
enum class Heading : uint8_t { hold, slow, with };   // the swings of the torso to the sides: none of them, softly, all

// The motion that plays is one of being struck: a stagger, a hit on the ground or in the air, a flinch. By the number itself, also for the states that choose
// their motion only when they begin (5200, the long stagger: 15 times and 53 s in the user's run of 2026-12-24). +100000 = in the air.
[[nodiscard]] constexpr bool struck(int motion) noexcept {
    const int m = motion >= 100000 && motion < 200000 ? motion - 100000 : motion;
    return (m >= 5000 && m < 5700) || (m >= 6000 && m < 6200) || (m >= 7000 && m < 7400);
}
using headfollow::spring;
[[nodiscard]] constexpr float smooth(float x) noexcept { return x*x*(3 - 2*x); }
[[nodiscard]] inline Rot sideways(float angle) noexcept { return {0, std::sin(angle*.5f), 0, std::cos(angle*.5f)}; }
// How far `torso` is turned to the side against the level AC: what is left when it is set upright the shortest way. Radians, nothing for one
// that stands on its head.
[[nodiscard]] inline std::optional<float> side(const Camera& ground, const Camera& torso) noexcept {
    const Rot q = steady::between(ground, torso);
    if (!(q.y*q.y + q.w*q.w > .03f)) return {};
    return std::remainder(2*std::atan2(q.y, q.w), 6.2831853f);
}
// How far axes lean from upright, any way. Radians.
[[nodiscard]] inline float lean(const Camera& c, const Camera& ground) noexcept {
    return std::atan2(std::hypot(dot(c.up, ground.right), dot(c.up, ground.forward)), dot(c.up, ground.up));
}

class Lock {
    float lever{}, turned{}, speed{}, seen{};
    float shown{}, before{}, stood{}, paced{};   // headings in the world in the last frame: the seat, the torso, the AC; how fast the seat turned, 1/s
    float led{}, pace{}, soft{};                 // the heading that the seat goes by: the AC's own, or in a wind-up softly after it; its speed; how softly, 1/s, 0: the AC's own
    float sight{}, goal{}, off{}, offPace{}, left{};   // where the sight was in the last frame; what the seat goes by: the sight, and then over to the AC; how far `led` is beside that, and how fast that goes; seconds left
    bool sighted{}, leads{};                     // the sight was known in the last frame; the seat goes by `goal`
    [[nodiscard]] float sighting() const noexcept { return smooth(std::clamp((left - kEases)/kOver, 0.f, 1.f)); }   // how much of `goal` is the sight
    XrTime last{};
    uint64_t generation{};
    bool primed{};
public:
    static constexpr float kHold = 6.f, kSlow = 3.f, kWith = 40.f;   // 1/s
    static constexpr float kCalm = 1.05f;    // radians a second that the seat may turn while the torso stands still, for the AC to come round to
    static constexpr float kTurns = 6.3f;    // radians a second: an AC that turns faster than that has jumped
    static constexpr float kGrows = 2.f, kDone = 400.f;   // after a wind-up: e^2 times as stiff in a second; and then it is as good as fixed
    static constexpr float kStays = .15f, kOver = .25f, kEases = .4f;   // seconds after the take-off: still by the sight; over to the AC's own heading; by that, but no leaps
    static constexpr float kSwift = 3.5f;    // radians a second that the seat goes along with at once then: a stick turns the sight by 2
    void reset() noexcept { *this = {}; }
    [[nodiscard]] float share() const noexcept { return smooth(lever); }     // 0: as without the lock, 1: locked
    [[nodiscard]] float turning() const noexcept { return paced; }           // radians a second
    // The locked seat of this frame, whether the lever is up or down. After apply().
    [[nodiscard]] std::optional<Camera> level(const Camera& ground) const noexcept {
        if (!primed || !ground.usable()) return {};
        return steady::turned(ground, sideways(std::remainder(shown - stood, 6.2831853f)));
    }
    // What to add to the place of the seat: it sits as if the AC stood along the heading it goes by. `eye`: where it would be. The eye is up to 2 m before or behind the
    // axis of the AC in a wind-up: 25 degrees aside are .8 m to the side.
    [[nodiscard]] Vec beside(Vec eye, const Camera& ground) const noexcept {
        if (!(soft > 0) && !leads) return {};
        const float a = std::remainder(led - stood, 6.2831853f)*share(), c = std::cos(a), s = std::sin(a);
        const Vec v = minus(eye, ground.position), out{v.x*c + v.z*s - v.x, 0, v.z*c - v.x*s - v.z};
        return finite(out) ? out : Vec{};
    }
    // Once for every frame, also with the lever up. `ground`: the AC's model matrix. `torso`: as it is drawn. `open`: the seat's axes without
    // the lock. `calm`: it is a wind-up, 1/s, 0 = it goes with the AC. `aim`: the heading of the sight, asked for in every frame. The axes the seat has to have;
    // nothing: as without.
    [[nodiscard]] std::optional<Camera> apply(XrTime time, const Camera& ground, const Camera& torso, const Camera& open, uint64_t source, Heading heading, bool on, float calm = 0,
                                              std::optional<float> aim = {}) noexcept {
        const float dt = primed && source == generation && time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : -1.f;
        const bool anew = dt < 0 || dt > kGap;
        if (ground.usable() && torso.usable()) if (const auto s = side(ground, torso)) seen = *s;
        const float to = heading == Heading::hold ? 0 : seen;
        const float way = ground.usable() ? std::atan2(ground.forward.x, ground.forward.z) : shown - turned, body = way + seen;
        float was = turned;
        const auto near_ = [](float a) { return std::remainder(a, 6.2831853f); };
        if (anew) {
            lever = on;
            turned = to;
            speed = paced = 0;
            shown = way + turned;
            led = way;
            pace = soft = left = 0;
            leads = false;
        } else {
            lever = std::clamp(lever + (on ? dt : -dt)/kLever, 0.f, 1.f);
            const float swing = near_(way - stood);
            const bool jumped = std::abs(swing) > kTurns*dt;
            if (jumped && heading != Heading::hold) {
                turned = was = turned - swing;    // it goes after the torso, which has not jumped
                if (soft > 0 || leads) led += swing;
                if (leads) {
                    const float share_ = sighting();
                    goal += swing*(1 - share_);
                    off += swing*share_;
                }
            }
            const float ledWas = led;
            const bool winds = calm > 0 && heading == Heading::hold;
            if (aim && dt > 0) {
                if (winds && left < kOver + kEases) {     // it begins, or begins anew on the way over
                    goal = sighted ? sight : *aim;
                    off = near_(led - goal);
                    offPace = (leads || soft > 0 ? pace : std::clamp(pace, -kCalm, kCalm)) - std::clamp(near_(*aim - goal)/dt, -kSwift, kSwift);
                    leads = true;
                }
                left = winds ? kStays + kOver + kEases : std::max(0.f, left - dt);
            } else if (dt > 0 && leads) {                 // it has lost the sight: softly after the AC
                leads = false;
                left = 0;
                soft = kWindUp;
            }
            if (leads) {
                if (dt > 0) {
                    const float to_ = way + near_(*aim - way)*sighting(), goes_ = near_(to_ - goal);
                    if (left > 0) off -= goes_ - std::clamp(goes_, -kSwift*dt, kSwift*dt);
                    goal = to_;
                    off = spring(near_(off), offPace, 0, kWindUp, dt);
                    led = goal + off;
                    pace = near_(led - ledWas)/dt;
                    soft = 0;
                    if (!(left > 0) && std::abs(off) < 1e-4f) leads = false;
                }
            } else if (winds) {
                if (!(soft > 0)) pace = std::clamp(pace, -kCalm, kCalm);     // it went with the AC until now
                soft = calm;
            } else if (soft > 0) {
                soft *= std::exp(kGrows*dt);
            }
            if (soft > 0) {
                led = spring(way + near_(led - way), pace, way, soft, dt);
                if (!(calm > 0) && (soft > kDone || (std::abs(led - way) < 1e-4f && std::abs(pace) < 1e-3f))) soft = 0;
            }
            if (!(soft > 0) && !leads) {
                led = way;
                if (dt > 0) pace = swing/dt;
            }
            const float turns = soft > 0 || leads ? std::abs(near_(led - ledWas)) : jumped ? 0.f : std::abs(swing);
            // The shorter way round.
            turned = to + std::remainder(turned - to, 6.2831853f);
            turned = spring(turned, speed, to, heading == Heading::hold ? kHold : heading == Heading::slow ? kSlow : kWith, dt);
            const float step = near_(led + turned - shown);
            const float most = std::max({std::abs(near_(body - before)), kCalm*dt, turns}) + std::abs(near_(turned - was));
            const float goes = std::clamp(step, -most, most);
            shown = near_(shown + goes);
            if (dt > 0) paced = std::abs(goes)/dt;
        }
        before = body;
        stood = way;
        sighted = aim.has_value();
        if (aim) sight = *aim;
        last = time;
        generation = source;
        primed = true;
        if (!(lever > 0) || !ground.usable() || !open.usable()) return {};
        Camera out = steady::turned(ground, sideways(near_(shown - way)));
        if (lever < 1) out = steady::turned(open, steady::turnBy(scale(steady::vectorOf(steady::between(open, out)), share())));
        out.position = open.position;
        if (!out.usable()) return {};
        return out;
    }
};

// Shot down, the AC stays as it stood and its torso comes to lie turned to the side by up to 90 degrees. The seat has to look along it by the time the emergency camera
// shows, or an arm of the AC stands before it, and along the AC again when the pilot has it back. Both are done while nothing is seen outside: the screens are black
// 1.4 seconds after the fall and until the emergency camera (EmergencyCamera::delay, 10 s), and again .2 seconds after the restart has begun, for 1.7 seconds.
class Fallen {
    float lies{}, runs{}, other{};// seconds since the fall, since the restart began, and since another motion broke into it
    float rising{};               // seconds left that the own arms stay out of the picture
    XrTime last{};
    bool primed{};
public:
    static constexpr float kDark = 1.5f, kShut = .25f;
    static constexpr float kAgain = 2.f;     // a hit breaks the pose of an AC that lies there, and it is asked for again within a second
    static constexpr float kStands = .5f;    // the arm that lay before the seat is out of the view .3 s after the AC begins to get up
    // The seat is along the AC and the AC lies beside it yet: an arm of it stands in the view. From the black of the restart until it stands.
    [[nodiscard]] bool rises() const noexcept { return rising > 0; }
    void reset() noexcept { *this = {}; }
    // Once for every frame. `felled`: the motion that plays is one of lying. `piloted`: the pilot has the AC in hand, also when it has yet to get up. Nothing: it is not down.
    [[nodiscard]] std::optional<Heading> apply(XrTime time, bool felled, bool piloted) noexcept {
        const float dt = primed && time >= last ? std::min(float(uint64_t(time) - uint64_t(last))*1e-9f, kGap) : 0.f;
        last = time;
        primed = true;
        other = felled ? 0 : other + dt;
        rising = std::max(0.f, rising - dt);
        if (!felled && (piloted || !(lies > 0) || other > kAgain)) {
            lies = runs = 0;
            return {};
        }
        lies += dt;
        runs = piloted && lies > kDark ? runs + dt : 0;
        if (!(runs < kShut)) rising = kStands;
        return lies > kDark && runs < kShut ? Heading::slow : Heading::hold;
    }
};

// Shot down with PITCH LOCK on (BACKLOG 191, docs/body_camera.md "倒れている間の操縦席"): the cockpit leans the way the torso lies, by 20 degrees at most, with every step of STB, and only the
// view stays level. The seat of STB's Doer::down looks along Lock::level() as before, and that is the way the view looks as well: here it is laid over by the lean of the torso alone, the
// shortest way, which the view takes off again (viewlevel::lean). So the picture outside is the one it was, and the swings of the fall to the side are none of the view's.
//   the fall     the bones of it turn by up to 45 degrees in one frame, and the limit is a corner: the lean goes after both on a spring
//   lying        the torso leans by 13 to 64 degrees there (measured 2026-12-26). At 44 the start button would be under the pilot's thighs: 20 is the word of the user
//   a hit        breaks the pose for up to a second: the lean waits for it to come back
//   getting up   the cockpit comes up with the torso
class Wreck {
    enum class Is : uint8_t { up, lies, broken, rises } is{Is::up};
    Vec lay{0, 1, 0};             // the up of the torso as it lay last, in the world
    Vec shown{0, 1, 0}, speed{};  // the up of the cockpit, and the turn it makes, radians a second
    Vec about{1, 0, 0};           // the last axis of the lean, for a torso upside down
    float other{}, way{}, step_{};   // seconds since the motion of lying was broken; 0 to 1, evenly: how much of all this there is (the lever); the last step
    bool primed{}, fresh{true};
    XrTime last{};
    uint64_t generation{};
    [[nodiscard]] bool leans() const noexcept { return std::hypot(shown.x, shown.z) > 1e-4f; }   // yet, with the lever just thrown
    [[nodiscard]] static Vec unit(Vec v) noexcept { const float n = dot(v, v); return n > 1e-12f ? scale(v, 1/std::sqrt(n)) : Vec{0, 1, 0}; }
    // The turn from one direction to another, as an axis times the angle; and a direction after one.
    [[nodiscard]] Vec turn(Vec from, Vec to) const noexcept {
        const Vec n = cross(from, to);
        const float s = std::sqrt(dot(n, n)), angle = std::atan2(s, dot(from, to));
        return s > 1e-5f ? scale(n, angle/s) : dot(from, to) > 0 ? n : scale(about, angle);
    }
    [[nodiscard]] static Vec after(Vec v, Vec by) noexcept {
        const float angle = std::sqrt(dot(by, by));
        if (!(angle > 1e-7f)) return unit(plus(v, cross(by, v)));
        const Vec k = scale(by, 1/angle);
        const float c = std::cos(angle);
        return unit(plus(plus(scale(v, c), scale(cross(k, v), std::sin(angle))), scale(k, dot(k, v)*(1 - c))));
    }
public:
    static constexpr float kMost = .34906585f;    // radians, 20 degrees: the cockpit leans no further (the word of the user, 2026-12-26)
    static constexpr float kFollows = 12.f;       // 1/s
    static constexpr float kEase = .5f;           // seconds, the lever: as the view (viewlevel::kEase)
    void reset() noexcept { *this = {}; }
    // It has the seat: down with PITCH LOCK on, until the AC stands.
    [[nodiscard]] bool lies() const noexcept { return is != Is::up && way > 0; }
    // The torso for Lock: in a hit nothing, and the view keeps its heading.
    [[nodiscard]] Camera seen(Camera torso) const noexcept { if (is == Is::broken && way > 0) torso.up = {}; return torso; }
    [[nodiscard]] float lean() const noexcept { return std::acos(std::clamp(shown.y, -1.f, 1.f)); }   // radians
    // Once for every frame, first. `felled`: the motion that plays is one of lying. `on`: PITCH LOCK, in the headset, and no film.
    void step(XrTime time, uint64_t source, bool felled, std::optional<int> motion, bool on) noexcept {
        const float gap = primed && source == generation && time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : 1.f;
        const bool anew = gap >= 1.f;
        if (anew) reset();        // fresh: the cockpit is where it belongs at once
        step_ = anew ? 0.f : std::min(gap, kGap);
        last = time;
        generation = source;
        primed = true;
        way = anew ? float(on) : std::clamp(way + (on ? step_ : -step_)/kEase, 0.f, 1.f);
        other = felled ? 0 : other + step_;
        const int m = motion.value_or(-1);
        is = felled ? Is::lies : is == Is::up ? Is::up : m == Down::kGetsUp ? Is::rises : is != Is::rises && struck(m) && other < Fallen::kAgain ? Is::broken : Is::up;
    }
    // And after Lock: the seat of STB's Doer::down. `level`: Lock::level(). Without PITCH LOCK that itself.
    [[nodiscard]] std::optional<Camera> seat(const std::optional<Camera>& level, const Camera& torso, const Camera& ground) noexcept {
        if ((!(way > 0) && !leans()) || !level || !level->usable() || !ground.usable()) { shown = lay = ground.usable() ? unit(ground.up) : Vec{0, 1, 0}; speed = {}; fresh = false; return level; }
        const Vec up = unit(ground.up);
        if (torso.usable() && is != Is::broken) lay = unit(torso.up);
        const Vec whole = turn(up, lay);
        const float angle = std::sqrt(dot(whole, whole));
        if (angle > 1e-4f) about = scale(whole, 1/angle);
        const Vec to = after(up, scale(about, angle > 1e-4f ? std::min(angle, kMost)*smooth(way) : 0.f));
        if (std::exchange(fresh, false)) { shown = to; speed = {}; }
        const Vec off = turn(to, shown);
        shown = after(to, {spring(off.x, speed.x, 0, kFollows, step_), spring(off.y, speed.y, 0, kFollows, step_), spring(off.z, speed.z, 0, kFollows, step_)});
        const Vec n = cross(up, shown);
        const float c = dot(up, shown);
        const auto laid = [&](Vec v) { return plus(plus(scale(v, c), cross(n, v)), scale(n, dot(n, v)/(1 + c))); };
        const Camera out{laid(level->right), laid(level->up), laid(level->forward), level->position};
        return out.usable() ? std::optional<Camera>(out) : level;
    }
};

// The place of the seat while the AC is knocked about: it goes after the torso on a soft spring, beside the AC, so that what the AC itself
// flies and falls comes through at once. Afterwards the spring grows stiffer until the seat is in the torso again.
class Sway {
    Vec was{}, at{}, speed{};     // in the last frame, from the AC, in the axes of the world: the eye of the torso, the seat, and how fast the seat goes
    float stiff{};                // 1/s, 0: the seat is in the torso
    XrTime last{};
    uint64_t generation{};
    bool primed{};
public:
    static constexpr float kStruck = 1.5f, kDown = 4.f;   // 1/s: struck; shot down, when it has to sink
    static constexpr float kGrows = 2.f, kDone = 400.f;   // e^2 times as stiff in a second; and then it is as good as fixed
    static constexpr float kEntry = 1.5f;                 // metres a second: faster than that is the blow itself
    static constexpr float kMost = 5.f;                   // metres beside the torso: a fall onto the knees is 4.7
    void reset() noexcept { *this = {}; }
    // For the head, which is posed before the seat of its frame is known.
    [[nodiscard]] headfollow::Loose loose() const noexcept { return stiff > 0 && primed ? headfollow::Loose{at, speed, was, stiff} : headfollow::Loose{}; }
    // Once for every frame: what to add to the place of the seat. `eye`: where it would be. `omega`: 0 = nothing to calm.
    [[nodiscard]] Vec apply(XrTime time, Vec eye, const Camera& ground, uint64_t source, float omega, float units = 1.f) noexcept {
        const float dt = primed && source == generation && time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : -1.f;
        const Vec is = minus(eye, ground.position);
        Vec off{};
        if (dt < 0 || dt > kGap || !finite(is)) {
            stiff = 0;
        } else {
            if (omega > 0) {
                if (!(stiff > 0) && dt > 0) {             // it went with the torso until now
                    at = was;
                    speed = scale(minus(is, was), 1/dt);
                    if (const float n = std::sqrt(dot(speed, speed)); n > kEntry*units) speed = scale(speed, kEntry*units/n);
                }
                if (stiff > 0 || dt > 0) stiff = omega;
            } else if (stiff > 0) {
                stiff *= std::exp(kGrows*dt);
            }
            if (stiff > 0) {
                at = {spring(at.x, speed.x, is.x, stiff, dt), spring(at.y, speed.y, is.y, stiff, dt), spring(at.z, speed.z, is.z, stiff, dt)};
                off = minus(at, is);
                const float n = std::sqrt(dot(off, off));
                if (n > kMost*units) { off = scale(off, kMost*units/n); at = plus(is, off); }
                if (!(omega > 0) && (stiff > kDone || n < 1e-3f*units)) { stiff = 0; off = {}; }
            }
        }
        was = finite(is) ? is : Vec{};
        last = time;
        generation = source;
        primed = finite(is);
        return off;
    }
};

// How fast the seat that is shown turns to the side, radians a second, with everything that has its say after the lock. Nothing in the first frame, after a gap
// and in another scene.
class Facing {
    float was{};
    XrTime last{};
    uint64_t generation{};
    bool primed{};
public:
    [[nodiscard]] float apply(XrTime time, const Camera& seat, uint64_t source) noexcept {
        const float is = std::atan2(seat.forward.x, seat.forward.z);
        const float dt = primed && source == generation && time > last ? float(uint64_t(time) - uint64_t(last))*1e-9f : 0.f;
        const float speed = dt > 0 && dt <= kGap && std::isfinite(is) ? std::abs(std::remainder(is - was, 6.2831853f))/dt : 0.f;
        was = is;
        last = time;
        generation = source;
        primed = std::isfinite(is);
        return speed;
    }
};

// For the log, once in some seconds: the most the seat leaned, and the torso under it, degrees; the most the seat turned, degrees a second: before STB
// has held it (`turn`), and as it was shown.
struct Watch {
    float seat{}, torso{}, beside{}, turn{}, shown{};
    unsigned frames{};
    void add(float seatLean, float torsoLean, float metres, float turning, float facing) noexcept {
        if (!std::isfinite(seatLean + torsoLean + metres + turning + facing)) return;
        seat = std::max(seat, seatLean*57.29578f);
        torso = std::max(torso, torsoLean*57.29578f);
        beside = std::max(beside, metres);
        turn = std::max(turn, turning*57.29578f);
        shown = std::max(shown, facing*57.29578f);
        ++frames;
    }
};
}  // namespace ac6::pitchlock
