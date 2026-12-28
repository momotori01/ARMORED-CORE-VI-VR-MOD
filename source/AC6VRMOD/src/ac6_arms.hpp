#pragma once
// AC6 1.09.0.0: the arms of the controlled AC, read from and written to its pose.
//
//   character update -> the game's own arm IK -> UpdatePose (exe+0x7EBAC0)
//     -> part models, vtable slot 5 (exe+0x10E2BA0): takes a copy of the local pose,
//        lets the parts move their armour bones, writes it back, builds the model pose
//
// Driver::update runs right before that function, on the thread that runs it: what it
// writes into the local rotations goes through the rest of the game's own chain once.
// Nothing is kept: the next frame starts from the game's animation again. Evidence for
// every offset, and the live check: docs/body_camera.md, "腕の骨".
//
// Written per driven arm, rotations only: upper arm, forearm, hand (straight on the
// forearm, whatever the weapon grip animation does). Never fingers, positions, scales.
// The skin also hangs on helper bones (twist, armour links) that only the animations move:
// nothing in the game updates them for a changed arm. They get the turn that goes with the
// arm, by the rule the animations themselves follow.
// An arm whose bones do not fit is left alone, the other one still works.
#include "ac6_body.hpp"
#include "arm_trace.hpp"
#include <array>
#include <atomic>
#include <mutex>

namespace ac6::arms {

using armtrace::Angles;

namespace rva {
    constexpr uint32_t PartModelsVtable = 0x39F8B10;  // object at [PlayerIns+0x47F8]
    constexpr uint32_t PartModelsPose   = 0x10E2BA0;  // its slot 5: (this, pose holder)
    constexpr uint32_t SyncLocal        = 0x1DA9030;  // hkaPose::syncLocalSpace
}
namespace off {
    constexpr uint32_t Chr_PartModels   = 0x47F8;
    constexpr uint32_t Models_VtPose    = 5 * 8;
}
constexpr std::array<mem::Signature, 2> kSignatures{{
    // test rdx,rdx ; je ; push r14 ; sub rsp,40
    {rva::PartModelsPose, 15, {0x48, 0x85, 0xD2, 0x0F, 0x84, 0xF9, 0x00, 0x00, 0x00, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x40}},
    // mov r11,rsp ; push rbx ; sub rsp,B0 ; cmp byte [rcx+39],0
    {rva::SyncLocal, 15, {0x4C, 0x8B, 0xDC, 0x53, 0x48, 0x81, 0xEC, 0xB0, 0x00, 0x00, 0x00, 0x80, 0x79, 0x39, 0x00}},
}};
// The image is the known build and the slot still holds the game's own function.
[[nodiscard]] inline bool hookable(const mem::Memory& m) noexcept {
    if (!mem::supported(m)) return false;
    for (const auto& s : kSignatures)
        if (!mem::matches(m, s)) return false;
    uintptr_t function{};
    return mem::get(m, m.base() + rva::PartModelsVtable + off::Models_VtPose, function) &&
           function == m.base() + rva::PartModelsPose;
}

// ---------------------------------------------------------------- angles
// Chest axes = model axes while the torso is at rest: +X left, +Y up, -Z forward.
// A hanging upper arm: bone X down, elbow hinge Y left, for both arms.
inline Rot about(Vec axis, float angle) noexcept {
    const float s = std::sin(angle/2);
    return {axis.x*s, axis.y*s, axis.z*s, std::cos(angle/2)};
}
inline Rot unit(Rot q) noexcept {
    const float n = std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w);
    return n > 0 ? Rot{q.x/n, q.y/n, q.z/n, q.w/n} : Rot{0, 0, 0, 1};
}
// Angle between two rotations, radians, 0..pi.
inline float between(Rot a, Rot b) noexcept {
    const Rot d = body::mul(inverse(a), b);
    return 2*std::atan2(std::sqrt(d.x*d.x + d.y*d.y + d.z*d.z), std::abs(d.w));
}
inline Rot slerp(Rot a, Rot b, float t) noexcept {
    float c = a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w;
    if (c < 0) { b = {-b.x, -b.y, -b.z, -b.w}; c = -c; }
    float p = 1 - t, q = t;
    if (c < .9995f) {
        const float angle = std::acos(c), s = std::sin(angle);
        p = std::sin(p*angle)/s;
        q = std::sin(q*angle)/s;
    }
    return unit({a.x*p + b.x*q, a.y*p + b.y*q, a.z*p + b.z*q, a.w*p + b.w*q});
}
// Rotation of the upper arm relative to the chest. side: 0 left, 1 right.
inline Rot upperArm(const Angles& a, unsigned side) noexcept {
    const float s = side ? -1.f : 1.f, angle = std::hypot(a[0], a[1]);
    Rot q = body::mul(about({0, 1, 0}, s*a[2]), about({0, 0, 1}, -armtrace::pi/2));
    // axis = down x (s*outward, 0, -forward)
    if (angle > 1.e-6f) q = body::mul(about({a[1]/angle, 0, s*a[0]/angle}, angle), q);
    return unit(q);
}
inline Rot forearm(const Angles& a) noexcept { return about({0, 1, 0}, a[3]); }
// Shortest rotation that takes direction a to direction b.
inline Rot shortest(Vec a, Vec b) noexcept {
    return unit({a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x, 1 + a.x*b.x + a.y*b.y + a.z*b.z});
}
// Angles of a pose. The elbow is one hinge; the forearm bone turns about it only.
inline std::optional<Angles> anglesOf(Rot upper, Rot fore, unsigned side, const Angles& previous = {}) noexcept {
    auto direction = [&](Rot q) {
        const Vec v = rotate(q, {1, 0, 0});
        return Vec{side ? -v.x : v.x, v.y, -v.z};
    };
    auto out = armtrace::anglesOf({direction(upper), direction(body::mul(upper, fore))}, previous);
    if (!out) return {};
    // Near a straight elbow the directions say little about flexion and twist. The bones do.
    (*out)[3] = 2*std::atan2(fore.w < 0 ? -fore.y : fore.y, std::abs(fore.w));
    auto flat = *out;
    flat[2] = 0;
    const Rot d = body::mul(inverse(upperArm(flat, side)), upper);
    (*out)[2] = (side ? 1.f : -1.f)*2*std::atan2(d.w < 0 ? -d.x : d.x, std::abs(d.w));
    return out;
}

// What the stock animations do with either arm (degrees): recorded on a real AC, and read from the animation files of all
// four kinds of legs (movement, and raising, holding and firing every weapon of the arms; values kept for ten frames or more, no
// melee and no fall). The skeleton is the same for all arm parts. Until 42e only the recording counted, with the weapons it had: 6 to
// 29 outward, where a206_030021 holds 60. docs/body_camera.md.
constexpr Angles degrees(float a, float b, float c, float d) noexcept {
    constexpr float k = armtrace::pi/180;
    return {a*k, b*k, c*k, d*k};
}
constexpr Angles kLow  = degrees(0.f, -72.f, -48.f, 18.f);
// The farthest the armour links of the shoulder follow the arm (C^-1 T of Driver::follow).
// What the arm turns beyond that, the stock animations do at the root of the arm.
constexpr float kArmour = 80.f*armtrace::pi/180;    // a207_030021 (67.2 in the recording)
constexpr Angles kHigh = degrees(60.f, 101.f, 20.f, 132.f);
// No stock pose has all four at an end at once. An arm drawn back keeps its elbow bent and turned in; one stretched far back
// would go through the shoulder's armour. Far up in front or far back it stays closer to the core.
inline Angles stockLike(const Angles& a) noexcept {
    constexpr float d = armtrace::pi/180;
    const auto ramp = [&](float x0, float y0, float x1, float y1) {
        return d*(y0 + (y1 - y0)*std::clamp((a[1]/d - x0)/(x1 - x0), 0.f, 1.f));
    };
    return {std::min({a[0], ramp(-45, 45, -30, 60), ramp(60, 60, 85, 40)}), a[1], std::min(a[2], ramp(-45, 0, -25, 20)), std::max(a[3], ramp(-45, 85, -10, 18))};
}

// ---------------------------------------------------------------- skeleton
struct Bones {
    uint64_t generation{};  // 0 until a skeleton was read; a new one for every new AC or skeleton
    struct Arm {
        bool valid{};
        std::array<int16_t, 16> above{};  // bones between the chest and the upper arm, top first
        std::array<int16_t, 4> wrist{};   // between the forearm and the hand
        uint8_t aboveCount{}, wristCount{};
        int16_t upper{}, fore{}, hand{};
        Rot grip{0, 0, 0, 1};             // hand on the forearm in the reference pose
        // Helper bones. Not valid: the arm still moves, they keep the stock pose.
        // rest: reference rotation, for the first three and the clavicle links seen from the arm joint.
        struct Helper { int16_t bone{}; Rot rest{0, 0, 0, 1}; };
        struct {
            bool valid{};
            int16_t root{};               // between the arm joint and the upper arm
            Vec down{};                   // upper arm in the reference pose, seen from the arm joint
            Rot fore{0, 0, 0, 1};         // reference of the forearm
            Helper twist, upperA, upperB, clavicleA, clavicleB, elbow, foreTwist, handTwist;
        } helpers;
    } arm[2];
    Rot chest{0, 0, 0, 1};                // Spine1 in the model, reference pose
};

// ---------------------------------------------------------------- hand-over
// Present -> game thread: the pose to show. Game thread -> Present: the stock pose.
constexpr uint64_t binding(uint64_t generation, unsigned side) noexcept { return generation*2 + side; }
struct Order {
    uint64_t generation{};   // Bones::generation, one AC and one skeleton
    int64_t stamp{};         // steady clock, ns
    unsigned driven{};       // bit 0 left, bit 1 right
    std::array<Angles, 2> arm{};
};
struct Seen {
    uintptr_t player{};
    uint64_t generation{};
    int64_t stamp{};
    std::array<bool, 2> valid{};
    std::array<Angles, 2> stock{};     // before our write
    std::array<float, 2> weight{};     // how much of our pose is in, 0..1
    // Rigs for armtrace: bindings change with the skeleton.
    [[nodiscard]] armtrace::Rigs rigs() const noexcept {
        armtrace::Rigs out{};
        for (unsigned i = 0; i < 2; ++i) {
            if (!generation || !valid[i]) continue;
            out[i] = {binding(generation, i), kLow, kHigh, stock[i], stockLike};
            for (unsigned k = 0; k < 4; ++k) out[i].current[k] = std::clamp(stock[i][k], kLow[k], kHigh[k]);
        }
        return out;
    }
};
class Mailbox {
    std::mutex lock;
    Order order;
    Seen seen;
public:
    void put(const Order& next) noexcept { std::lock_guard guard(lock); order = next; }
    void put(const Seen& next) noexcept { std::lock_guard guard(lock); seen = next; }
    Order take() noexcept { std::lock_guard guard(lock); return order; }
    Seen look() noexcept { std::lock_guard guard(lock); return seen; }
};
struct Counters {
    std::atomic<uint64_t> updates{}, written{}, failed{}, resolved{}, unresolved{};
};

// ---------------------------------------------------------------- driver
constexpr int64_t kStale = 250'000'000;     // no word from Present for this long: let go
constexpr int64_t kAgain = 1'000'000'000;   // an unknown skeleton is looked at again after this long
constexpr float kShortest = .25f, kLongest = 2.f;  // seconds of a hand-over
constexpr float kHandOver = 2*armtrace::pi/3;      // 120 degrees/s: to and from the game's animation nobody waits for a hand

class Driver {
    struct RawArray { uint64_t data; int32_t size, capacity; };
    struct RawPose {
        uint64_t skeleton;
        RawArray local, model, flags;
        uint8_t modelInSync, localInSync, pad[6];
    };
    struct RawSkeleton { RawArray parents, bones, reference; };
    struct RawQs { float t[4], q[4], s[4]; };
    static_assert(sizeof(RawPose) == 64 && sizeof(RawSkeleton) == 48 && sizeof(RawQs) == 48);

    Bones bones;
    uintptr_t owner{};
    uint64_t skeleton{}, names{}, generations{}, broken{};
    uint32_t count{};
    int64_t last{}, tried{};
    struct Side {
        float progress{}, seconds{kShortest};  // 0 stock, 1 ours
        bool driven{};
        Rot upper{0, 0, 0, 1}, fore{0, 0, 0, 1};  // ours: relative to the chest, to the upper arm
    } side[2];

    static uintptr_t bone(uint64_t array, int index) noexcept { return uintptr_t(array) + sizeof(RawQs)*size_t(index); }
    static bool readRotation(const mem::Memory& m, uint64_t array, int index, Rot& out) noexcept {
        float q[4];
        if (!m.read(bone(array, index) + offsetof(RawQs, q), q, sizeof(q))) return false;
        const float n = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
        if (!(n > .96f && n < 1.04f)) return false;
        out = unit({q[0], q[1], q[2], q[3]});
        return true;
    }
    static bool writeRotation(const mem::Memory& m, uint64_t array, int index, Rot q) noexcept {
        const float raw[4]{q.x, q.y, q.z, q.w};
        return std::isfinite(q.x + q.y + q.z + q.w) &&
               m.write(bone(array, index) + offsetof(RawQs, q), raw, sizeof(raw));
    }
    static bool readName(const mem::Memory& m, uintptr_t address, char (&out)[17]) noexcept {
        std::memset(out, 0, sizeof(out));
        if (m.read(address, out, sizeof(out) - 1)) return true;
        for (unsigned i = 0; i + 1 < sizeof(out); ++i) {  // it may end right before an unmapped page
            if (!m.read(address + i, out + i, 1)) { out[i] = 0; return i > 0; }
            if (!out[i]) break;
        }
        return true;
    }
    // Product of the reference rotations of a chain of bones.
    template<class List> static bool product(const mem::Memory& m, uint64_t array, const List& list,
                                             unsigned n, Rot& q) noexcept {
        for (unsigned i = 0; i < n; ++i) {
            Rot r;
            if (!readRotation(m, array, list[i], r)) return false;
            q = body::mul(q, r);
        }
        q = unit(q);
        return true;
    }
    bool resolve(const mem::Memory& m, const RawPose& pose) noexcept {
        const auto n = uint32_t(pose.local.size);
        uintptr_t vtable{};
        RawSkeleton sk;
        if (!mem::plausible(uintptr_t(pose.skeleton)) || !mem::get(m, uintptr_t(pose.skeleton), vtable) ||
            vtable != m.base() + body::rva::SkeletonVtable ||
            !mem::get(m, uintptr_t(pose.skeleton) + body::off::Skel_Arrays, sk) ||
            uint32_t(sk.parents.size) != n || uint32_t(sk.bones.size) != n || uint32_t(sk.reference.size) != n ||
            !mem::plausible(uintptr_t(sk.parents.data)) || !mem::plausible(uintptr_t(sk.bones.data)) ||
            !mem::plausible(uintptr_t(sk.reference.data))) return false;
        std::array<int16_t, body::kMaxBones> parents;
        if (!m.read(uintptr_t(sk.parents.data), parents.data(), n*sizeof(int16_t))) return false;
        for (uint32_t i = 0; i < n; ++i)  // Havok orders parents first, which also excludes cycles
            if (parents[i] < -1 || parents[i] >= int(i)) return false;
        enum { Joint, Root, Upper, Fore, Hand, Elbow, Twist, ForeTwist, HandTwist, ClavicleA, ClavicleB, UpperA, UpperB, PerArm };
        static constexpr const char* wanted[1 + 2*PerArm] = {"Spine1",
            "L_ArmJoint", "Root_L_UpperArm", "L_UpperArm", "L_ForeArm", "L_Hand", "L_Elbow", "L_UpArmTwist", "L_ForeArmTwist",
            "L_HandTwist", "L_ClavicleEX_A", "L_ClavicleEX_B", "L_UpArmEX_A", "L_UpArmEX_B",
            "R_ArmJoint", "Root_R_UpperArm", "R_UpperArm", "R_ForeArm", "R_Hand", "R_Elbow", "R_UpArmTwist", "R_ForeArmTwist",
            "R_HandTwist", "R_ClavicleEX_A", "R_ClavicleEX_B", "R_UpArmEX_A", "R_UpArmEX_B"};
        int found[std::size(wanted)];
        bool twice[std::size(wanted)]{};
        std::fill(std::begin(found), std::end(found), -1);
        for (uint32_t i = 0; i < n; ++i) {
            uint64_t raw{};
            char name[17];
            if (!mem::get(m, uintptr_t(sk.bones.data) + 16*size_t(i), raw)) return false;
            const auto address = uintptr_t(raw) & ~uintptr_t(1);  // hkStringPtr keeps a flag in bit 0
            if (address < 0x10000 || !readName(m, address, name)) continue;
            for (unsigned k = 0; k < std::size(wanted); ++k)
                if (std::strcmp(name, wanted[k]) == 0) { twice[k] = found[k] >= 0; found[k] = int(i); }
        }
        const int spine = found[0];
        if (spine < 0 || twice[0]) return false;
        Bones next;
        std::array<int16_t, body::kMaxDepth> chain{};
        // Bones from below `top` down to `leaf`. 0 when `leaf` does not hang on `top`.
        auto path = [&](int top, int leaf) -> unsigned {
            unsigned depth = 0;
            int i = leaf;
            for (; i >= 0 && i != top; i = parents[i]) {
                if (depth == chain.size()) return 0;
                chain[depth++] = int16_t(i);
            }
            if (i != top) return 0;
            std::reverse(chain.begin(), chain.begin() + depth);
            return depth;
        };
        const unsigned depth = path(-1, spine);
        if (!depth || !product(m, sk.reference.data, chain, depth, next.chest)) return false;
        for (unsigned i = 0; i < 2; ++i) {
            auto& a = next.arm[i];
            const int* at = found + 1 + PerArm*i;
            const bool* more = twice + 1 + PerArm*i;
            const int upper = at[Upper], fore = at[Fore], hand = at[Hand];
            if (upper < 0 || fore < 0 || hand < 0 || more[Upper] || more[Fore] || more[Hand] || parents[fore] != upper) continue;
            const unsigned above = path(spine, upper);
            if (!above || above > a.above.size()) continue;
            a.aboveCount = uint8_t(above - 1);
            std::copy_n(chain.begin(), a.aboveCount, a.above.begin());
            const unsigned below = path(fore, hand);
            if (!below || below > a.wrist.size() + 1) continue;
            a.wristCount = uint8_t(below - 1);
            std::copy_n(chain.begin(), a.wristCount, a.wrist.begin());
            if (!product(m, sk.reference.data, chain, below, a.grip)) continue;
            a.upper = int16_t(upper);
            a.fore = int16_t(fore);
            a.hand = int16_t(hand);
            a.valid = true;

            auto& h = a.helpers;
            Rot root, arm, unused{0, 0, 0, 1};
            auto rest = [&](int k, int parent, Rot from, Bones::Arm::Helper& out) {
                Rot r;
                if (at[k] < 0 || more[k] || parents[at[k]] != parent || !readRotation(m, sk.reference.data, at[k], r)) return false;
                out = {int16_t(at[k]), unit(body::mul(from, r))};
                return true;
            };
            if (at[Joint] < 0 || more[Joint] || at[Root] < 0 || more[Root] || parents[upper] != at[Root] ||
                parents[at[Root]] != at[Joint] || !readRotation(m, sk.reference.data, at[Root], root) ||
                !readRotation(m, sk.reference.data, upper, arm) || !readRotation(m, sk.reference.data, fore, h.fore)) continue;
            arm = unit(body::mul(root, arm));
            h.root = int16_t(at[Root]);
            h.down = rotate(arm, {1, 0, 0});
            h.valid = rest(Twist, upper, arm, h.twist) && rest(UpperA, upper, arm, h.upperA) && rest(UpperB, upper, arm, h.upperB) &&
                      rest(ClavicleA, at[Joint], unused, h.clavicleA) && rest(ClavicleB, at[Joint], unused, h.clavicleB) &&
                      rest(Elbow, fore, unused, h.elbow) && rest(ForeTwist, fore, unused, h.foreTwist) &&
                      rest(HandTwist, fore, unused, h.handTwist);
        }
        if (!next.arm[0].valid && !next.arm[1].valid) return false;
        next.generation = ++generations;
        bones = next;
        skeleton = pose.skeleton;
        names = sk.bones.data;
        count = n;
        return true;
    }
    // Same skeleton object with the same bone table as the resolved one.
    bool known(const mem::Memory& m, uintptr_t player, const RawPose& pose) const noexcept {
        RawSkeleton sk;
        return bones.generation && player == owner && pose.skeleton == skeleton && uint32_t(pose.local.size) == count &&
               mem::get(m, uintptr_t(pose.skeleton) + body::off::Skel_Arrays, sk) &&
               sk.bones.data == names && uint32_t(sk.bones.size) == count;
    }
    // The helper bones for an upper arm that went from `was` to `now` and a forearm at `fore`.
    // Rule of the stock animations, all seen from the arm joint, as turns away from the
    // reference pose (T: the arm's swing without its twist, C: what the root bone adds):
    //   UpArmTwist T, UpArmEX_A half way from C to T, UpArmEX_B a quarter of it,
    //   ClavicleEX_A half of C^-1 T, ClavicleEX_B a quarter, Elbow half the bend back,
    //   ForeArmTwist and HandTwist at rest on a straight wrist.
    static bool follow(const mem::Memory& m, uint64_t local, const Bones::Arm& a, Rot was, Rot now, Rot fore, float w) noexcept {
        const auto& h = a.helpers;
        Rot root, twist, upperA, foreTwist, handTwist;
        if (!readRotation(m, local, h.root, root) || !readRotation(m, local, h.twist.bone, twist) ||
            !readRotation(m, local, h.upperA.bone, upperA) || !readRotation(m, local, h.foreTwist.bone, foreTwist) ||
            !readRotation(m, local, h.handTwist.bone, handTwist)) return false;
        using body::mul;
        constexpr Rot none{0, 0, 0, 1};
        const Rot u0 = unit(mul(root, was)), u1 = unit(mul(root, now)), back = inverse(u1);
        const Rot t0 = unit(mul(mul(u0, twist), inverse(h.twist.rest))), a0 = unit(mul(mul(u0, upperA), inverse(h.upperA.rest)));
        Rot c = unit(mul(mul(a0, inverse(t0)), a0));
        const Rot moved = mul(shortest(h.down, rotate(u1, {1, 0, 0})), inverse(shortest(h.down, rotate(u0, {1, 0, 0}))));
        const Rot t = unit(mul(moved, t0));
        Rot d = unit(mul(inverse(c), t));
        if (const float reach = between(none, d); reach > kArmour) {
            d = slerp(none, d, kArmour/reach);
            c = unit(mul(t, inverse(d)));
        }
        return writeRotation(m, local, h.twist.bone, unit(mul(mul(back, t), h.twist.rest))) &&
               writeRotation(m, local, h.upperA.bone, unit(mul(mul(back, slerp(c, t, .5f)), h.upperA.rest))) &&
               writeRotation(m, local, h.upperB.bone, unit(mul(mul(back, slerp(c, t, .25f)), h.upperB.rest))) &&
               writeRotation(m, local, h.clavicleA.bone, unit(mul(slerp(none, d, .5f), h.clavicleA.rest))) &&
               writeRotation(m, local, h.clavicleB.bone, unit(mul(slerp(none, d, .25f), h.clavicleB.rest))) &&
               writeRotation(m, local, h.elbow.bone, unit(mul(h.elbow.rest, slerp(none, mul(inverse(fore), h.fore), .5f)))) &&
               writeRotation(m, local, h.foreTwist.bone, slerp(foreTwist, h.foreTwist.rest, w)) &&
               writeRotation(m, local, h.handTwist.bone, slerp(handTwist, h.handTwist.rest, w));
    }
    static float smooth(float x) noexcept { return x*x*(3 - 2*x); }

public:
    Counters counters;
    [[nodiscard]] const Bones& skeletonBones() const noexcept { return bones; }

    // Game thread, right before the part models take the local pose of `holder`.
    // `models` and `holder` are the two arguments of that call. syncLocal(pose) brings the
    // local pose up to date; the game's function starts with the same call.
    template<class SyncLocal> void update(const mem::Memory& m, uintptr_t models, uintptr_t holder,
                                          Mailbox& box, int64_t now, SyncLocal syncLocal) noexcept {
        // Every AC in the mission comes through here. Only the controlled one is ours.
        updateOf(mem::localPlayer(m), m, models, holder, box, now, syncLocal);
    }
    // The same for another AC, with a driver and a mailbox of its own (coop_partner_arms.hpp).
    template<class SyncLocal> void updateOf(uintptr_t player, const mem::Memory& m, uintptr_t models, uintptr_t holder,
                                            Mailbox& box, int64_t now, SyncLocal syncLocal) noexcept {
        uintptr_t mine{}, own{}, vtable{};
        if (!player || !holder || !mem::get(m, player + body::off::Chr_PoseHolder, mine) || mine != holder ||
            !mem::get(m, player + off::Chr_PartModels, own) || own != models) return;
        ++counters.updates;
        RawPose pose;
        const auto address = holder + body::off::Holder_Pose;
        if (!mem::get(m, holder, vtable) || vtable != m.base() + body::rva::PoseHolderVtable ||
            !mem::get(m, address, pose) || pose.local.size < 8 || pose.local.size > int(body::kMaxBones) ||
            !mem::plausible(uintptr_t(pose.local.data))) { ++counters.failed; return; }
        if (!known(m, player, pose)) {
            bones = {};
            side[0] = side[1] = {};
            // Not the same unknown skeleton every frame. Not never either: another one may come to the same address.
            if (broken == pose.skeleton && now >= tried && now - tried < kAgain) return;
            if (!resolve(m, pose)) { broken = pose.skeleton; tried = now; ++counters.unresolved; return; }
            broken = 0;
            owner = player;
            ++counters.resolved;
        }
        if (!pose.localInSync) syncLocal(address);

        const float dt = last && now > last ? std::min(float(now - last)*1.e-9f, .1f) : 0.f;
        last = now;
        const auto order = box.take();
        const bool fresh = order.generation == bones.generation && order.stamp > 0 && now - order.stamp < kStale;
        Seen seen;
        seen.player = player;
        seen.generation = bones.generation;
        seen.stamp = now;
        bool wrote = false;
        for (unsigned i = 0; i < 2; ++i) {
            const auto& a = bones.arm[i];
            auto& s = side[i];
            if (!a.valid) continue;
            const auto local = pose.local.data;
            Rot above = bones.chest, wrist{0, 0, 0, 1}, upper, fore, hand;
            if (!product(m, local, a.above, a.aboveCount, above) || !product(m, local, a.wrist, a.wristCount, wrist) ||
                !readRotation(m, local, a.upper, upper) || !readRotation(m, local, a.fore, fore) ||
                !readRotation(m, local, a.hand, hand)) { ++counters.failed; continue; }
            const Rot stock = unit(body::mul(above, upper));
            const auto angles = anglesOf(stock, fore, i);
            if (!angles) { ++counters.failed; continue; }
            seen.stock[i] = *angles;
            seen.valid[i] = true;

            const bool drive = fresh && (order.driven & (1u << i)) && armtrace::detail::valid(order.arm[i]);
            if (drive) {
                s.upper = upperArm(order.arm[i], i);
                s.fore = forearm(order.arm[i]);
            }
            if (drive != s.driven) {
                // Hand-over: as long as the arm needs at that speed.
                const float turn = std::max(between(stock, s.upper), between(body::mul(stock, fore), body::mul(s.upper, s.fore)));
                s.seconds = std::clamp(1.5f*turn/kHandOver, kShortest, kLongest);
                s.driven = drive;
            }
            s.progress = std::clamp(s.progress + (drive ? dt : -dt)/s.seconds, 0.f, 1.f);
            const float w = seen.weight[i] = smooth(s.progress);
            if (!(w > 0)) continue;
            const Rot goal = unit(body::mul(inverse(above), s.upper)), straight = unit(body::mul(inverse(wrist), a.grip));
            const Rot nextUpper = slerp(upper, goal, w), nextFore = slerp(fore, s.fore, w);
            const bool done = writeRotation(m, local, a.upper, nextUpper) && writeRotation(m, local, a.fore, nextFore) &&
                              writeRotation(m, local, a.hand, slerp(hand, straight, w)) &&
                              (!a.helpers.valid || follow(m, local, a, upper, nextUpper, nextFore, w));
            if (done) wrote = true; else ++counters.failed;
        }
        if (wrote) ++counters.written;
        box.put(seen);
    }
};

}  // namespace ac6::arms
