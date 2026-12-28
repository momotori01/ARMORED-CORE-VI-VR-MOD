#pragma once
// The own AC's head goes with the seat (docs/body_camera.md, "頭を座席に付いてこさせる").
//
// The seat does not take every shake of the torso along (DrawnEase, BobSoftener, NodSoftener), and it leans with the
// aim (AimFollow). The head stands over the pilot: whatever the seat leaves out, the head does against the seat, and
// its chin comes down into the view. So the head gets the same correction as the seat.
//
//   camera write (camera.cpp): seat against torso, seen from the bone Spine1 -> Link::put
//   next pose of the own AC, right before the part models take it (ac6_arms_hook.hpp) -> Link::update writes it into
//     the local transform of the bone Neck, which stands on Spine1 and carries Head
//
// One frame late: of 8 cm (rms, a fight) 1.4 cm are left. Only this PC's picture of the own AC changes, shadow included.
//
// Too late for one thing: at the end of an assault boost the game takes the swing of the drawn AC back in one frame, 20
// degrees with the aim that far up. The seat gives in at 2.6 radians a second (DrawnEase), so its correction jumps by
// as much, and the head of that one frame had the one before: the chin stood 28 degrees over the middle of the view.
// So the pose looks at the swing itself. Where the game has worked it out already, it is this frame's. Where it has not, the
// motion's events tell: they raise a flag in every frame of the boost, and the first frame without it takes the whole swing
// back (0x84D8CC).
// Nothing is kept: the game makes the local pose anew every frame, and where it does not, its own value is put back.
#include "ac6_body.hpp"
#include <chrono>
#include <mutex>

namespace ac6::headfollow {

struct Turn {  // x -> q x + t, in the axes and from the origin of Spine1
    Rot q{0, 0, 0, 1};
    Vec t{};
};
// What the correction was made from, to make it again when the torso has swung on since.
struct Swing {
    uintptr_t at{};        // the game's Lean of this AC. 0: not known, nothing is made again
    float angle{};         // the swing that the drawn AC had when the camera was written, radians
    body::Bone spine{};
    Vec origin{};
    Camera plain{}, seat{};
    float units{1};
};
// A spring that never swings over: `omega` in 1/s, it is there in about 6/omega seconds. Exact for any step.
[[nodiscard]] inline float spring(float at, float& speed, float to, float omega, float dt) noexcept {
    const float off = at - to, k = speed + omega*off, e = std::exp(-omega*dt);
    speed = (speed - omega*k*dt)*e;
    return to + (off + k*dt)*e;
}
// The seat that goes after the torso on a soft spring, beside the AC (pitchlock::Sway): while the AC boosts, is struck or falls the torso moves on by up to
// half a metre within a frame, and the seat hardly.
struct Loose {
    Vec at{}, speed{}, was{};   // from the AC, in the axes of the world: the seat, how fast it goes, and the eye of the torso
    float stiff{};              // 1/s. 0: the seat goes with the torso
    // The eye of the torso is `by` further now: by how much that changes the place of the seat against it.
    [[nodiscard]] Vec on(Vec by, float dt) const noexcept {
        if (!(stiff > 0) || !(dt >= 0) || !finite(by)) return {};
        const Vec to = plus(was, by);
        Vec v = speed;
        const Vec next{spring(at.x, v.x, to.x, stiff, dt), spring(at.y, v.y, to.y, stiff, dt), spring(at.z, v.z, to.z, stiff, dt)};
        const Vec out = minus(minus(next, to), minus(at, was));
        return finite(out) ? out : Vec{};
    }
};
struct Order {
    body::Skeleton of{};   // holder 0: leave the head alone
    int64_t stamp{};       // steady clock, ns
    Turn turn{};
    Swing swing{};
    float step{};          // seconds since the order before
    bool fixed{};          // the seat keeps to the sight, or it is locked, whatever the torso does (seat_steady.hpp, pitch_lock.hpp)
    float still{};         // 0 to 1: how much of what the head does on the torso by itself is left out. 1: PITCH LOCK
    float reach{.32f};     // metres: kFar, and what the seat is kept beside the torso on purpose
    Loose loose{};
};
struct Applied {           // what is in the pose that the game shows now
    uintptr_t holder{};
    Turn turn{};
};
constexpr int64_t kStale = 150'000'000;  // no word from the camera for this long: the game's own head
constexpr uint32_t kLean = 0xF80;        // CSChrMovementModule: struct Lean
constexpr float kFar = .32f;             // metres between seat and torso. The leash holds .1, .2 in a boost, .3 at most
// And with the leash that is set: 40 cm since 175. Up to 20 it is kFar.
[[nodiscard]] constexpr float reachOf(float leash) noexcept { return leash > .2f ? leash + .12f : kFar; }
constexpr float kTurned = 1.5f;          // radians. The aim leans the seat by .79 at most, and the end of an assault boost adds up to .79

inline int64_t clockNow() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline Vec into(const body::Bone& b, Vec v) noexcept { return {dot(v, b.x), dot(v, b.y), dot(v, b.z)}; }
inline Vec outOf(const body::Bone& b, Vec v) noexcept { return plus(plus(scale(b.x, v.x), scale(b.y, v.y)), scale(b.z, v.z)); }
// The rotation that takes the axes to these three places.
inline Rot rotationOf(Vec x, Vec y, Vec z) noexcept {
    Rot q;
    if (const float t = x.x + y.y + z.z; t > 0) q = {y.z - z.y, z.x - x.z, x.y - y.x, 1 + t};
    else if (x.x > y.y && x.x > z.z) q = {1 + x.x - y.y - z.z, y.x + x.y, z.x + x.z, y.z - z.y};
    else if (y.y > z.z) q = {y.x + x.y, 1 + y.y - x.x - z.z, z.y + y.z, z.x - x.z};
    else q = {z.x + x.z, z.y + y.z, 1 + z.z - x.x - y.y, x.y - y.x};
    const float n = 1/std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w);
    return {q.x*n, q.y*n, q.z*n, q.w*n};
}
// How the seat went from `plain`, fixed to the torso, to `seat`. Nothing when that is no correction of a seat any more.
// `most`: radians. The seat that keeps to the sight (seat_steady.hpp) may look any way against the torso.
// `reach`: metres. More than kFar where the seat is kept away from the torso on purpose (steady::Place).
[[nodiscard]] inline std::optional<Turn> correction(const body::Bone& spine, Vec origin, const Camera& plain, const Camera& seat,
                                                    float units = Limits{}.unitsPerMetre, float most = kTurned, float reach = kFar) noexcept {
    if (!plain.usable() || !seat.usable() || !(units > 0)) return {};
    auto turned = [&](Vec v) {
        return plus(plus(scale(seat.right, dot(v, plain.right)), scale(seat.up, dot(v, plain.up))), scale(seat.forward, dot(v, plain.forward)));
    };
    const Vec moved = minus(seat.position, plain.position);
    if (!(dot(moved, moved) <= reach*reach*units*units)) return {};
    Turn out{rotationOf(into(spine, turned(spine.x)), into(spine, turned(spine.y)), into(spine, turned(spine.z))),
             into(spine, minus(plus(turned(minus(origin, plain.position)), seat.position), origin))};
    const float n = out.q.x + out.q.y + out.q.z + out.q.w;
    if (!std::isfinite(n) || !finite(out.t) || !(2*std::acos(std::min(1.f, std::abs(out.q.w))) <= most)) return {};
    return out;
}
constexpr float kLeap = 3.f;     // metres that the torso moves in the model within a frame: more is another pose, not a movement
constexpr float kSwung = .035f;  // radians, 2 degrees more than the seat goes along with: less is as good one frame late
// The order for a pose that is made now: `swing` is the game's value of this frame.
[[nodiscard]] inline Turn onward(const Order& o, float swing) noexcept {
    const float change = swing - o.swing.angle;                  // up is positive, as in the drawn AC
    const float left = std::abs(change) - (o.still < 1 ? body::DrawnEase::kTurn*std::clamp(o.step, 0.f, 1/30.f) : 0);   // the seat goes along with the rest, a locked one never
    if (!(left > kSwung) || !(left < kTurned)) return o.turn;
    // DrawnEase turns the seat about the eye, against the torso.
    const float a = -std::copysign(left, change), c = std::cos(a), s = std::sin(a);
    const Vec x = o.swing.plain.right;
    auto turned = [&](Vec v) { return plus(plus(scale(v, c), scale(cross(x, v), -s)), scale(x, dot(x, v)*(1 - c))); };
    const Camera seat{turned(o.swing.seat.right), turned(o.swing.seat.up), turned(o.swing.seat.forward), o.swing.seat.position};
    return correction(o.swing.spine, o.swing.origin, o.swing.plain, seat, o.swing.units, o.fixed ? 3.2f : kTurned, o.reach).value_or(o.turn);
}
// A blade turns the torso by 30 degrees within a frame, and the seat that keeps to the sight does not go along: with the correction
// of the frame before, the head would stand 30 degrees beside the seat. `now`: Spine1 in the model, in the pose that is made
// now. The seat stands in the world, so its correction goes back by what the torso has turned on since, about the eye. Where the seat goes beside the
// torso on its spring, it also stays behind by what the torso has moved on: 62 cm in one frame of an assault boost (docs/body_camera.md).
[[nodiscard]] inline Turn still(const Order& o, const Turn& turn, const body::Xform& now) noexcept {
    const Vec eye = into(o.swing.spine, minus(o.swing.plain.position, o.swing.origin));
    const Rot back = body::mul(inverse(now.q), o.of.turned);
    Vec off = minus(plus(rotate(turn.q, eye), turn.t), eye);      // the seat's place against the torso's
    const Vec by = plus(minus(now.t, o.of.placed), minus(rotate(now.q, eye), rotate(o.of.turned, eye)));      // the eye of the torso, in the model
    if (dot(by, by) < kLeap*kLeap)
        off = plus(off, into(o.swing.spine, o.loose.on(outOf(o.swing.spine, rotate(inverse(o.of.turned), by)), std::clamp(o.step, 0.f, .1f))));
    Turn out{body::mul(back, turn.q), {}};
    out.t = minus(plus(eye, rotate(back, off)), rotate(out.q, eye));
    const float n = out.q.x*out.q.x + out.q.y*out.q.y + out.q.z*out.q.z + out.q.w*out.q.w;
    return std::isfinite(n) && n > .98f && n < 1.02f && finite(out.t) ? out : turn;
}
// Between two turns, the shorter way.
[[nodiscard]] inline Rot part(Rot from, Rot to, float share) noexcept {
    if (from.x*to.x + from.y*to.y + from.z*to.z + from.w*to.w < 0) to = {-to.x, -to.y, -to.z, -to.w};
    const Rot q{from.x + (to.x - from.x)*share, from.y + (to.y - from.y)*share, from.z + (to.z - from.z)*share, from.w + (to.w - from.w)*share};
    const float n = 1/std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w);
    return {q.x*n, q.y*n, q.z*n, q.w*n};
}
// Spine1 in the model, from the local pose that the head's bone is in.
[[nodiscard]] inline std::optional<body::Xform> torsoNow(const mem::Memory& m, const body::Skeleton& of, uintptr_t local) noexcept {
    if (!of.deep) return {};
    body::Xform x;
    for (unsigned k = of.deep; k-- > 0;) {
        float r[12];     // hkQsTransform: place, turn, scale
        if (of.up[k] < 0 || uint32_t(of.up[k]) >= of.bones || !mem::get(m, local + 48*size_t(of.up[k]), r)) return {};
        body::Xform bone{{r[0], r[1], r[2]}, {r[4], r[5], r[6], r[7]}, {r[8], r[9], r[10]}};
        if (!body::sane(bone)) return {};
        x = body::compose(x, bone);
    }
    return x;
}
// CSChrMovementModule +0xF80, what the drawn AC is swung by in an assault boost (0x84D230 works it out, 0x708960 draws it).
struct Lean {
    uint8_t boost{}, a[0x38]{}, held{};  // +0, +0x39: raised by the events of the motion in every frame that swings, taken back when it is worked out
    uint8_t blend{}, blending{};         // +0x3A, +0x3B: it goes back over some frames instead
    float target{}, angle{};             // +0x3C, +0x40: radians
    [[nodiscard]] bool up() const noexcept { return boost || held; }
};
static_assert(sizeof(Lean) == 0x44 && offsetof(Lean, held) == 0x39 && offsetof(Lean, angle) == 0x40);
// Camera thread: where the swing is kept, and its value now.
[[nodiscard]] inline Swing swingOf(const mem::Memory& m, uintptr_t player, const body::Bone& spine, Vec origin, const Camera& plain,
                                   const Camera& seat, float units = Limits{}.unitsPerMetre) noexcept {
    Swing out{0, 0, spine, origin, plain, seat, units};
    const auto movement = player ? mem::module(m, player, mem::off::Mod_Movement) : 0;
    Lean lean;
    if (movement && mem::get(m, movement + kLean, lean) && std::abs(lean.angle) < kTurned) { out.at = movement + kLean; out.angle = lean.angle; }
    return out;
}
// How far the head in the pose of this frame is from where the seat of this frame wants it: metres at the joint of the neck, and degrees.
struct Slip { float metres{}, degrees{}; };
[[nodiscard]] inline Slip slip(const Turn& is, const Turn& wanted, Vec joint, float units = Limits{}.unitsPerMetre) noexcept {
    const Vec d = minus(plus(rotate(is.q, joint), is.t), plus(rotate(wanted.q, joint), wanted.t));
    const Rot q = body::mul(inverse(is.q), wanted.q);
    return {std::sqrt(dot(d, d))/units, 2*std::atan2(std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z), std::abs(q.w))*57.29578f};
}
// So far off that the chin or the inside of the head could stand before the eye. It happens for single frames, when the game tilts
// the AC after the pose was made; 5 degrees and 13 cm are usual around a blade. The pilot's picture goes without the head then.
// Under PITCH LOCK the head keeps to the seat within some centimetres; what is more is a frame in which the drawn AC has leapt, 23 cm as a boost begins from a slope.
[[nodiscard]] constexpr bool astray(Slip s, bool locked = false) noexcept { return s.degrees > 12 || s.metres > (locked ? .12f : .3f); }
// The worst of some seconds, for the log.
struct Slips {
    Slip most{};
    float pitch[2]{};              // of the seat against the ground, degrees
    unsigned frames{}, off{}, left{};  // `off`: more than 3 cm or 3 degrees; `left`: astray
    void add(Slip s, float seat, bool locked = false) noexcept {
        if (!std::isfinite(s.metres + s.degrees + seat)) return;
        most = {std::max(most.metres, s.metres), std::max(most.degrees, s.degrees)};
        pitch[0] = frames ? std::min(pitch[0], seat) : seat;
        pitch[1] = frames ? std::max(pitch[1], seat) : seat;
        ++frames;
        off += s.metres > .03f || s.degrees > 3;
        left += astray(s, locked);
    }
};
// The joints of the head as the game's own animation has them: the covers of the cockpit are built on those.
inline void restore(body::Reading& r, const Applied& a) noexcept {
    if (!a.holder || a.holder != r.skeleton.holder) return;
    for (Vec* p : {&r.neck, &r.head})
        *p = plus(r.spine.position, outOf(r.bone, rotate(inverse(a.turn.q), minus(into(r.bone, minus(*p, r.spine.position)), a.turn.t))));
}

class Link {
    struct RawArray { uint64_t data; int32_t size, capacity; };
    struct RawPose {
        uint64_t skeleton;
        RawArray local, model, flags;
        uint8_t modelInSync, localInSync, pad[6];
    };
    struct Place { float t[4], q[4]; };  // the first two rows of a hkQsTransform
    static_assert(sizeof(RawPose) == 64 && sizeof(Place) == 32);
    std::mutex lock;
    Order order;
    Applied applied;
    // Game thread: the bone that was written last, with what, and what the game had there.
    struct { body::Skeleton of{}; uintptr_t address{}; Place ours{}, game{}; } last;
    struct { uintptr_t address{}; Place ours{}, game{}; } top;   // and the bone Head, while its own nodding is left out
    bool foreseen{};     // by the last pose
    uintptr_t raised{};  // game thread: the Lean whose flag was up in the last pose
    static bool alike(const Place& a, const Place& b) noexcept {
        float most = 0;
        for (unsigned i = 0; i < 4; ++i) most = std::max({most, std::abs(a.t[i] - b.t[i]), std::abs(a.q[i] - b.q[i])});
        return most < 2.e-6f;
    }
    void say(const Applied& now) noexcept { std::lock_guard guard(lock); applied = now; }
public:
    std::atomic<uint64_t> written{}, failed{};
    std::atomic<unsigned> swung{}, missed{}, wrong{};  // ends of a swing: foreseen, not foreseen, foreseen but not come
    void put(const Order& next) noexcept {
        std::lock_guard guard(lock);
        const float step = order.of.holder && next.stamp > order.stamp ? float(next.stamp - order.stamp)*1e-9f : 0;
        // Was the last pose right about the swing? For the log.
        const float was = std::abs(order.swing.angle), is = std::abs(next.swing.angle);
        if (order.swing.at && order.swing.at == next.swing.at && was > .1f) {
            if (is < .5f*was && !foreseen) ++missed;
            if (is > .5f*was && foreseen) ++wrong;
        }
        foreseen = false;
        order = next;
        if (!(order.step > 0)) order.step = step;
    }
    [[nodiscard]] Applied look() noexcept { std::lock_guard guard(lock); return applied; }

    // Game thread, for every AC, right before the part models take the local pose of `holder`.
    template<class SyncLocal> void update(const mem::Memory& m, uintptr_t holder, int64_t now, SyncLocal syncLocal) noexcept {
        Order asked;
        { std::lock_guard guard(lock); asked = order; }
        const bool wanted = asked.of.holder && holder == asked.of.holder && now - asked.stamp < kStale && asked.of.neck >= 0;
        if (!holder || (!wanted && holder != last.of.holder)) return;
        const auto of = wanted ? asked.of : last.of;  // given up: what was written is put back where it was written
        auto gone = [&] { last = {}; top = {}; say({}); };
        RawPose pose;
        uintptr_t vtable{};
        const auto at = holder + body::off::Holder_Pose;
        if (!mem::get(m, holder, vtable) || vtable != m.base() + body::rva::PoseHolderVtable || !mem::get(m, at, pose) ||
            !mem::plausible(uintptr_t(pose.local.data)) || of.neck < 0 || uint32_t(of.neck) >= uint32_t(pose.local.size) ||
            uint32_t(pose.local.size) != of.bones || uintptr_t(pose.skeleton) != of.skeleton) {
            if (wanted) ++failed;
            return gone();  // another AC or skeleton: nothing of ours is in it
        }
        if (!pose.localInSync) syncLocal(at);
        const auto address = uintptr_t(pose.local.data) + 48*size_t(of.neck);
        Place game;
        if (!mem::get(m, address, game)) { ++failed; return gone(); }
        // Not made anew since the last time: never on top of our own.
        const bool ours = last.address == address && last.of.holder == holder && alike(game, last.ours);
        if (ours) game = last.game;
        // The head on the neck. Not made anew: the game's own is back first.
        const auto headAt = of.head >= 0 && uint32_t(of.head) < of.bones ? uintptr_t(pose.local.data) + 48*size_t(of.head) : 0;
        Place nod;
        bool nods = headAt && mem::get(m, headAt, nod);
        if (nods && top.address == headAt && last.of.holder == holder && alike(nod, top.ours)) {
            nod = top.game;
            if (!wanted || !(asked.still > 0)) m.write(headAt, &nod, sizeof(nod));
        }
        top = {};
        if (!wanted) {
            if (ours) m.write(address, &game, sizeof(game));
            return gone();
        }
        Lean lean;
        const bool known = asked.swing.at && mem::get(m, asked.swing.at, lean);
        if (known) {
            // The flag was up in the pose before and is down now: this frame draws the AC without the swing.
            const bool over = raised == asked.swing.at && !lean.up() && !lean.blend && !lean.blending;
            const auto turn = onward(asked, over ? 0 : lean.angle);
            if (turn.q.w != asked.turn.q.w || turn.t.y != asked.turn.t.y) {
                ++swung;
                std::lock_guard guard(lock);
                foreseen = true;
            }
            asked.turn = turn;
        }
        raised = known && lean.up() ? asked.swing.at : 0;
        if (asked.fixed)
            if (const auto torso = torsoNow(m, asked.of, uintptr_t(pose.local.data))) asked.turn = still(asked, asked.turn, *torso);
        const Vec t = plus(rotate(asked.turn.q, {game.t[0], game.t[1], game.t[2]}), asked.turn.t);
        const float still = std::clamp(asked.still, 0.f, 1.f);
        Rot own{game.q[0], game.q[1], game.q[2], game.q[3]};
        if (still > 0) {
            own = part(own, of.rest[0], still);
            if (nods) {
                const Rot rests = part({nod.q[0], nod.q[1], nod.q[2], nod.q[3]}, of.rest[1], still);
                const Place kept{{nod.t[0], nod.t[1], nod.t[2], nod.t[3]}, {rests.x, rests.y, rests.z, rests.w}};
                if (std::isfinite(rests.x + rests.y + rests.z + rests.w) && m.write(headAt, &kept, sizeof(kept))) top = {headAt, kept, nod};
            }
        }
        const Rot q = body::mul(asked.turn.q, own);
        const Place next{{t.x, t.y, t.z, game.t[3]}, {q.x, q.y, q.z, q.w}};
        const float n = q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w;
        if (!finite(t) || !(n > .96f && n < 1.04f) || !m.write(address, &next, sizeof(next))) {
            ++failed;
            if (ours) m.write(address, &game, sizeof(game));
            if (top.address) m.write(top.address, &top.game, sizeof(top.game));
            return gone();
        }
        last = {of, address, next, game};
        ++written;
        say({holder, asked.turn});
    }
};
inline Link& link() noexcept { static Link value; return value; }
}  // namespace ac6::headfollow
