#pragma once
// AC6 1.09.0.0: the controlled AC's torso, read from game memory.
//
//   PlayerIns -> assembled hkaPose (Spine1, Neck, Head, both shoulders)
//             -> ChrCtrl model matrix (model space to world)
//             -> equipped core model number (parts table, "parts:/bd_m_8070.partsbnd")
//
// The result feeds the cockpit camera: Spine1 gives the seat basis and origin,
// the other joints place the neck and shoulder covers. Evidence for every
// offset is in docs/body_camera.md (live check against the game screen).
//
// Rules
//  - Read only. Nothing here writes to the game.
//  - Call from a game thread after the character update of the same frame
//    (the render camera write hook). From any other thread the pose may be
//    half written.
//  - Any doubt (pointer, vtable, count, norm) yields nullopt and a reason.
//    The caller then keeps the ordinary game camera.
#include "ac6_mem.hpp"
#include "body_feed.hpp"
#include <algorithm>
#include <cstring>
#include <utility>

namespace ac6::body {

namespace rva {
    constexpr uint32_t PoseHolderVtable = 0x3A7BA58;  // object at [PlayerIns+0x41B0]
    constexpr uint32_t SkeletonVtable   = 0x3DD5F00;  // hkaSkeleton
    constexpr uint32_t PartsVtable      = 0x39F7210;  // object at [PlayerIns+0x47E8]
    constexpr uint32_t PartEntryVtable  = 0x3731B88;  // one loaded part (0xE0 bytes)
}
namespace off {
    // PlayerIns
    constexpr uint32_t Chr_PoseHolder   = 0x41B0;  // owner of the assembled hkaPose
    constexpr uint32_t Chr_Parts        = 0x47E8;  // equipped parts table
    // parts table: head, core, arms, legs, then weapons
    constexpr uint32_t Parts_First      = 0xB0;    // part entry* of slot 0
    constexpr uint32_t Parts_Stride     = 0x70;
    constexpr uint32_t Entry_Path       = 0x18;    // const wchar_t*, "parts:/bd_m_8070.partsbnd"
    // pose holder
    constexpr uint32_t Holder_Pose      = 0x78;    // embedded hkaPose
    // hkaSkeleton
    constexpr uint32_t Skel_Arrays      = 0x20;    // parents, bones, reference pose (hkArray x3)
    // ChrCtrl
    constexpr uint32_t Ctrl_ModelMatrix = 0x270;   // rows: model X, Y, Z in world, then position
    // The matrix the AC is drawn with, same layout, written once a frame together with the one above.
    // Mostly equal to it. Measured 2026-12-23 (docs/body_camera.md): in an assault boost it is turned
    // by the aim's elevation about a point 9.9 m up, and on uneven ground it is moved up or down.
    constexpr uint32_t Ctrl_DrawnMatrix = 0x3B0;
}

constexpr unsigned kMaxBones = 1024;
constexpr unsigned kMaxDepth = 64;
constexpr unsigned kPartSlots = 8;
constexpr uint32_t kModelDirty = 2;  // hkaPose::F_BONE_MODEL_DIRTY

enum Joint : unsigned { Root, Spine, Neck, Head, Left, Right, JointCount };
constexpr const char* kJointNames[JointCount] =
    {"BD_Root", "Spine1", "Neck", "Head", "L_ArmJoint", "R_ArmJoint"};

// hkQsTransform. Scale is kept: the game stores 0.9999995 in places and the
// parent scale multiplies the child translation.
struct Xform {
    Vec t{};
    Rot q{0, 0, 0, 1};
    Vec s{1, 1, 1};
};
inline Rot mul(Rot a, Rot b) noexcept {
    return {a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
            a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
            a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w,
            a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z};
}
inline Xform compose(const Xform& parent, const Xform& local) noexcept {
    return {plus(parent.t, rotate(parent.q, {parent.s.x*local.t.x, parent.s.y*local.t.y, parent.s.z*local.t.z})),
            mul(parent.q, local.q),
            {parent.s.x*local.s.x, parent.s.y*local.s.y, parent.s.z*local.s.z}};
}
// Rejects torn or uninitialised data and normalises the rotation.
inline bool sane(Xform& x) noexcept {
    const float n = x.q.x*x.q.x + x.q.y*x.q.y + x.q.z*x.q.z + x.q.w*x.q.w;
    if (!finite(x.t) || !finite(x.s) || !std::isfinite(n) || !(n > .96f && n < 1.04f) ||
        dot(x.t, x.t) > 1.e6f) return false;
    for (float s : {x.s.x, x.s.y, x.s.z})
        if (!(s > .5f && s < 2.f)) return false;
    const float k = 1 / std::sqrt(n);
    x.q = {x.q.x*k, x.q.y*k, x.q.z*k, x.q.w*k};
    return true;
}

// The axes at length 1 and at right angles again. The game turns the drawn matrix on by itself while an
// assault boost pushes against a wall, and its axes were measured up to 1e-5 short there (docs/body_camera.md).
// The eyes are compared with what the game reads back, so the error must not go any further.
inline Camera squared(const Camera& c) noexcept {
    const Vec up = scale(c.up, 1/std::sqrt(dot(c.up, c.up)));
    const Vec side = cross(up, c.forward);
    const Vec right = scale(side, 1/std::sqrt(dot(side, side)));
    return {right, up, cross(right, up), c.position};
}

// The own axes of a bone in the world, without its place.
struct Bone { Vec x{}, y{}, z{}; };
// Which pose a reading came from, for the one who writes into it (head_follow.hpp). Identity only.
struct Skeleton {
    uintptr_t holder{}, skeleton{};
    uint32_t bones{};
    int16_t neck{-1};        // the bone Neck. -1: it does not stand on Spine1
    uint8_t deep{};          // bones in `up`: Spine1 and all it stands on, up to the root. 0: not known
    std::array<int16_t, 12> up{};
    Rot turned{0, 0, 0, 1};  // Spine1 in the model
    Vec placed{};            // and its place there
    int16_t head{-1};        // the bone Head. -1: it does not stand on Neck
    std::array<Rot, 2> rest{Rot{0, 0, 0, 1}, Rot{0, 0, 0, 1}};  // Neck and Head on the bone below, in the reference pose
};

// One consistent reading. World units are metres (unitsPerMetre = 1).
struct Reading {
    uintptr_t player{};      // PlayerIns*, identity only. Never dereference later.
    uint64_t generation{};   // changes whenever the skeleton or the core is rebuilt
    unsigned model{};        // BD number of the equipped core
    bool mission{};          // the pad drives this AC. false in the garage and while loading
    rig::Joints bind{};      // reference pose, right/up/forward, BD_Root at the origin
    Camera root{};           // the AC as it is drawn: right/up/forward, position at its origin
    Camera ground{};         // the same from the AC's model matrix: always level, at the AC's own position
    bool drawn{};            // root is the drawn matrix. false: not readable or absurd, then it equals ground
    Camera spine{};          // Spine1: basis relative to the reference pose, world position
    Vec neck{}, head{}, left{}, right{};  // world positions
    std::optional<int32_t> motion{};      // the id of the motion playing now
    Bone bone{};             // Spine1's own axes (X along the spine), at spine.position
    Skeleton skeleton{};
};

// What the AC does with its legs, from the id of its motion (docs/ac6_memory_map.md): standing, walking and boosting are
// below 4000 or 20000 to 39999, in the air the same + 100000. The rest are hits, the shot-down motions and the like.
enum class Gait : uint8_t { unknown, legs, boost, struck };
[[nodiscard]] constexpr Gait gait(std::optional<int32_t> motion) noexcept {
    if (!motion || *motion < 0) return Gait::unknown;
    const bool air = *motion >= 100000 && *motion < 200000;
    const int32_t m = air ? *motion - 100000 : *motion;
    if (m >= 40000 || (m >= 4000 && m < 20000)) return Gait::struck;
    if (air) return Gait::boost;                                                    // no steps up there
    if ((m >= 20100 && m < 20200) || (m >= 24000 && m < 25000)) return Gait::legs;  // the walk and its end
    if ((m >= 20200 && m < 20300) || (m >= 22700 && m < 22900) || (m >= 25000 && m < 25300) ||
        (m >= 26800 && m < 26900)) return Gait::boost;                              // boost, quick boost, start and end, assault boost
    return Gait::unknown;                                                           // standing, or a weapon: its speed tells
}
// Shot down: it falls, or lies there. Getting up is another motion (docs/downed_ac.md).
[[nodiscard]] constexpr bool felled(std::optional<int32_t> motion) noexcept {
    return motion && *motion >= 10000 && *motion < 10200;
}

// Another AC than the PlayerIns to take the seat from: the copy of it that a cutscene moves (scene_copy.hpp).
struct Other {
    uintptr_t actor{}, holder{};    // identity only, and the owner of its hkaPose
    unsigned model{};               // BD number of its core
    std::array<float, 16> matrix{}; // it is drawn with: rows as Ctrl_ModelMatrix
};

class Reader {
    struct RawArray { uint64_t data; int32_t size, capacity; };
    struct RawPose {
        uint64_t skeleton;
        RawArray local, model, flags;
        uint8_t modelInSync, localInSync;
        uint8_t pad[6];
    };
    struct RawSkeleton { RawArray parents, bones, reference; };
    struct RawQs { float t[4], q[4], s[4]; };
    static_assert(sizeof(RawPose) == 64 && sizeof(RawSkeleton) == 48 && sizeof(RawQs) == 48);

    struct Rig {
        bool valid{};
        uintptr_t holder{}, skeleton{}, spineName{};
        uint32_t bones{};
        unsigned model{};
        uint64_t generation{};
        int16_t index[JointCount]{};
        Rot reference{};           // Spine1 model-space rotation in the reference pose
        rig::Joints bind{};
        std::array<Rot, 2> rest{};
        std::array<int16_t, kMaxBones> parents{};
    } rig;
    uint64_t generations{};
    const char* reason = "not-read";

    static Xform from(const RawQs& r) noexcept {
        return {{r.t[0], r.t[1], r.t[2]}, {r.q[0], r.q[1], r.q[2], r.q[3]}, {r.s[0], r.s[1], r.s[2]}};
    }
    static bool readXform(const mem::Memory& m, uintptr_t array, unsigned i, Xform& out) noexcept {
        RawQs raw;
        if (!mem::get(m, array + sizeof(RawQs)*i, raw)) return false;
        out = from(raw);
        return sane(out);
    }
    // Bone names are short ASCII. A string that ends near a page boundary
    // must not be mistaken for a missing name.
    static bool readName(const mem::Memory& m, uintptr_t address, char (&out)[16]) noexcept {
        std::memset(out, 0, sizeof(out));
        if (m.read(address, out, sizeof(out) - 1)) return true;
        for (unsigned i = 0; i + 1 < sizeof(out); ++i) {
            if (!m.read(address + i, out + i, 1)) { out[i] = 0; return i > 0; }
            if (!out[i]) break;
        }
        return true;
    }
    // "parts:/bd_m_8070.partsbnd" -> 8070. Zero for any other part or text.
    static unsigned coreNumber(const mem::Memory& m, uintptr_t path) noexcept {
        static constexpr char16_t before[] = u"parts:/bd_m_", after[] = u".partsbnd";
        constexpr unsigned head = 12, digits = 4, tail = 9, length = head + digits + tail;
        char16_t text[length + 1]{};
        if (!m.read(path, text, sizeof(text))) {
            // The string may end right before an unmapped page.
            for (unsigned i = 0; i <= length; ++i) {
                if (!m.read(path + 2*i, text + i, 2)) return 0;
                if (!text[i]) break;
            }
        }
        auto lower = [](char16_t c) { return c >= u'A' && c <= u'Z' ? char16_t(c + 32) : c; };
        for (unsigned i = 0; i < head; ++i)
            if (lower(text[i]) != before[i]) return 0;
        for (unsigned i = 0; i < tail; ++i)
            if (lower(text[head + digits + i]) != after[i]) return 0;
        if (text[length]) return 0;
        unsigned number = 0;
        for (unsigned i = head; i < head + digits; ++i) {
            if (text[i] < u'0' || text[i] > u'9') return 0;
            number = number*10 + unsigned(text[i] - u'0');
        }
        return number;
    }
    // The slot order is not assumed: exactly one loaded part must be a core.
    static unsigned coreModel(const mem::Memory& m, uintptr_t player) noexcept {
        const auto parts = mem::ptr(m, player + off::Chr_Parts);
        uintptr_t vtable{};
        if (!parts || !mem::get(m, parts, vtable) || vtable != m.base() + rva::PartsVtable) return 0;
        unsigned found = 0;
        for (unsigned slot = 0; slot < kPartSlots; ++slot) {
            const auto entry = mem::ptr(m, parts + off::Parts_First + off::Parts_Stride*slot);
            uintptr_t path{};
            if (!entry || !mem::get(m, entry, vtable) || vtable != m.base() + rva::PartEntryVtable ||
                !mem::get(m, entry + off::Entry_Path, path) || path < 0x10000) continue;
            const unsigned number = coreNumber(m, path);
            if (!number) continue;
            if (found) return 0;
            found = number;
        }
        return found;
    }
    // Model-space transform of a bone in the reference pose.
    bool referenceModel(const mem::Memory& m, uintptr_t reference, int bone, Xform& out) const noexcept {
        int16_t chain[kMaxDepth];
        unsigned depth = 0;
        for (int i = bone; i >= 0; i = rig.parents[i]) {
            if (depth == kMaxDepth) return false;
            chain[depth++] = int16_t(i);
        }
        Xform x{};
        for (unsigned k = depth; k-- > 0;) {
            Xform local;
            if (!readXform(m, reference, unsigned(chain[k]), local)) return false;
            x = k + 1 == depth ? local : compose(x, local);
        }
        out = x;
        return true;
    }
    // Current model-space transform. A bone whose stored model transform is
    // stale is rebuilt from the local transforms up to a clean ancestor.
    bool currentModel(const mem::Memory& m, const RawPose& pose, const uint32_t* flags,
                      int bone, Xform& out) const noexcept {
        int16_t chain[kMaxDepth];
        unsigned depth = 0;
        int i = bone;
        while (i >= 0 && (flags[i] & kModelDirty)) {
            if (depth == kMaxDepth) return false;
            chain[depth++] = int16_t(i);
            i = rig.parents[i];
        }
        Xform x{};
        bool have = false;
        if (i >= 0) {
            if (!readXform(m, uintptr_t(pose.model.data), unsigned(i), x)) return false;
            have = true;
        }
        for (unsigned k = depth; k-- > 0;) {
            Xform local;
            if (!readXform(m, uintptr_t(pose.local.data), unsigned(chain[k]), local)) return false;
            x = have ? compose(x, local) : local;
            have = true;
        }
        out = x;
        return have;
    }
    bool resolve(const mem::Memory& m, uintptr_t holder, const RawPose& pose, unsigned model) noexcept {
        rig.valid = false;
        const auto n = uint32_t(pose.local.size);
        RawSkeleton sk;
        if (!mem::get(m, uintptr_t(pose.skeleton) + off::Skel_Arrays, sk)) return fail("skeleton-read");
        if (uint32_t(sk.parents.size) != n || uint32_t(sk.bones.size) != n ||
            uint32_t(sk.reference.size) != n) return fail("skeleton-count");
        if (!mem::plausible(uintptr_t(sk.parents.data)) || !mem::plausible(uintptr_t(sk.bones.data)) ||
            !mem::plausible(uintptr_t(sk.reference.data))) return fail("skeleton-arrays");
        if (!m.read(uintptr_t(sk.parents.data), rig.parents.data(), n*sizeof(int16_t)))
            return fail("parents-read");
        // Havok orders parents before children. This also excludes cycles.
        for (uint32_t i = 0; i < n; ++i)
            if (rig.parents[i] < -1 || rig.parents[i] >= int(i)) return fail("parents-order");
        for (auto& index : rig.index) index = -1;
        uintptr_t spineName = 0;
        struct RawBone { uint64_t name; uint64_t lock; };
        for (uint32_t first = 0; first < n; first += 64) {
            RawBone bones[64];
            const uint32_t count = std::min<uint32_t>(64, n - first);
            if (!m.read(uintptr_t(sk.bones.data) + first*sizeof(RawBone), bones, count*sizeof(RawBone)))
                return fail("bones-read");
            for (uint32_t k = 0; k < count; ++k) {
                // hkStringPtr keeps an ownership flag in bit 0.
                const auto address = uintptr_t(bones[k].name) & ~uintptr_t(1);
                char name[16];
                if (address < 0x10000 || !readName(m, address, name)) continue;
                for (unsigned j = 0; j < JointCount; ++j) {
                    if (std::strcmp(name, kJointNames[j]) != 0) continue;
                    if (rig.index[j] != -1) return fail("joint-duplicate");
                    rig.index[j] = int16_t(first + k);
                    if (j == Spine) spineName = uintptr_t(bones[k].name);
                }
            }
        }
        for (auto index : rig.index)
            if (index < 0) return fail("joint-missing");
        Xform reference[JointCount];
        for (unsigned j = 0; j < JointCount; ++j)
            if (!referenceModel(m, uintptr_t(sk.reference.data), rig.index[j], reference[j]))
                return fail("reference-read");
        // Model space is X left, Y up, Z back. The seat uses right/up/forward.
        auto seatAxes = [&](unsigned j) {
            const Vec d = minus(reference[j].t, reference[Root].t);
            return Vec{-d.x, d.y, -d.z};
        };
        rig.bind = {seatAxes(Root), seatAxes(Spine), seatAxes(Neck), seatAxes(Head),
                    seatAxes(Left), seatAxes(Right)};
        if (!rig::seat(model, rig.bind)) return fail("core-unsupported");
        rig.reference = reference[Spine].q;
        rig.rest = {mul(inverse(reference[Spine].q), reference[Neck].q), mul(inverse(reference[Neck].q), reference[Head].q)};
        rig.holder = holder;
        rig.skeleton = uintptr_t(pose.skeleton);
        rig.spineName = spineName;
        rig.bones = n;
        rig.model = model;
        rig.generation = ++generations;
        rig.valid = true;
        return true;
    }
    bool fail(const char* why) noexcept { reason = why; return false; }
    static Camera axesOf(const float (&f)[16]) noexcept {
        return {{f[0], f[1], f[2]}, {f[4], f[5], f[6]}, {f[8], f[9], f[10]}, {f[12], f[13], f[14]}};
    }
    // The drawn matrix belongs to the same AC: near it and less than 78 degrees off.
    static bool belongs(const Camera& drawn, const Camera& model) noexcept {
        const Vec d = minus(drawn.position, model.position);
        return drawn.usable() && dot(d, d) < 15.f*15.f && dot(drawn.up, model.up) > .2f &&
               dot(drawn.forward, model.forward) > .2f;
    }

public:
    // Why the last read() returned nothing. Empty after a success.
    const char* failure() const noexcept { return reason; }
    void reset() noexcept { rig.valid = false; reason = "not-read"; }

    // `other`: that one, with no pad in its hands and no motion. Without it the controlled AC.
    std::optional<Reading> read(const mem::Memory& m, const Other* other = nullptr) noexcept {
        auto none = [&](const char* why) -> std::optional<Reading> { reason = why; return {}; };
        const auto player = mem::localPlayer(m);
        if (!player && !other) return none("no-player");
        const auto ctrl = other ? 0 : mem::chrCtrl(m, player);
        if (!ctrl && !other) return none("no-chrctrl");
        const auto holder = other ? other->holder : mem::ptr(m, player + off::Chr_PoseHolder);
        uintptr_t vtable{};
        if (!holder || !mem::get(m, holder, vtable) || vtable != m.base() + rva::PoseHolderVtable)
            return none("no-pose");
        RawPose pose;
        if (!mem::get(m, holder + off::Holder_Pose, pose)) return none("pose-read");
        const auto n = uint32_t(pose.local.size);
        if (n < 8 || n > kMaxBones || uint32_t(pose.model.size) != n || uint32_t(pose.flags.size) != n ||
            !mem::plausible(uintptr_t(pose.skeleton)) || !mem::plausible(uintptr_t(pose.local.data)) ||
            !mem::plausible(uintptr_t(pose.model.data)) || !mem::plausible(uintptr_t(pose.flags.data)))
            return none("pose-layout");
        if (!mem::get(m, uintptr_t(pose.skeleton), vtable) || vtable != m.base() + rva::SkeletonVtable)
            return none("skeleton-type");
        const auto model = other ? other->model : coreModel(m, player);
        if (!model) return none("core-name");

        bool same = rig.valid && rig.holder == holder && rig.skeleton == uintptr_t(pose.skeleton) &&
                    rig.bones == n && rig.model == model;
        if (same) {
            // A rebuilt skeleton can reuse the address. Its name table does not.
            RawSkeleton sk;
            uintptr_t name{};
            same = mem::get(m, uintptr_t(pose.skeleton) + off::Skel_Arrays, sk) &&
                   uint32_t(sk.bones.size) == n &&
                   mem::get(m, uintptr_t(sk.bones.data) + 16*size_t(rig.index[Spine]), name) &&
                   name == rig.spineName;
        }
        if (!same && !resolve(m, holder, pose, model)) return {};

        uint32_t flags[kMaxBones];
        if (!m.read(uintptr_t(pose.flags.data), flags, n*sizeof(uint32_t))) return none("flags-read");
        Xform joint[JointCount];
        for (unsigned j = Spine; j < JointCount; ++j)
            if (!currentModel(m, pose, flags, rig.index[j], joint[j])) return none("pose-torn");

        float matrix[16];
        if (other) std::memcpy(matrix, other->matrix.data(), sizeof(matrix));
        else if (!mem::get(m, ctrl + off::Ctrl_ModelMatrix, matrix)) return none("matrix-read");
        // Rigid, right-handed in the game's own sense (X x Y = Z), no scale.
        Camera ground = axesOf(matrix);
        if (!ground.usable()) return none("matrix-shape");
        ground = squared(ground);
        // The bones go where the picture shows them, so the seat stays inside the drawn core.
        const bool drawn = other || (mem::get(m, ctrl + off::Ctrl_DrawnMatrix, matrix) && belongs(axesOf(matrix), ground));
        const Camera axes = drawn ? squared(axesOf(matrix)) : ground;
        const Vec x = axes.right, y = axes.up, z = axes.forward, origin = axes.position;
        auto direction = [&](Vec v) { return plus(plus(scale(x, v.x), scale(y, v.y)), scale(z, v.z)); };
        auto point = [&](Vec v) { return plus(direction(v), origin); };

        Reading out;
        out.player = player ? player : other->actor;
        out.generation = rig.generation;
        out.model = model;
        out.mission = !other && mem::padDriven(m, ctrl).value_or(false);
        int32_t motion{};
        const auto action = other ? 0 : mem::module(m, player, mem::off::Mod_AimTurn);
        if (action && mem::get(m, action + mem::off::AimTurn_Motion, motion)) out.motion = motion;
        out.bind = rig.bind;
        out.root = {scale(x, -1), y, scale(z, -1), origin};
        out.ground = {scale(ground.right, -1), ground.up, scale(ground.forward, -1), ground.position};
        out.drawn = drawn;
        // Rotation since the reference pose, in model space. The reference
        // orientation of the bone itself (X along the spine) cancels out.
        const Rot delta = mul(joint[Spine].q, inverse(rig.reference));
        out.spine = {direction(rotate(delta, {-1, 0, 0})), direction(rotate(delta, {0, 1, 0})),
                     direction(rotate(delta, {0, 0, -1})), point(joint[Spine].t)};
        if (!out.spine.usable()) return none("spine-shape");
        out.bone = {direction(rotate(joint[Spine].q, {1, 0, 0})), direction(rotate(joint[Spine].q, {0, 1, 0})),
                    direction(rotate(joint[Spine].q, {0, 0, 1}))};
        out.skeleton = {holder, uintptr_t(pose.skeleton), n,
                        rig.parents[size_t(rig.index[Neck])] == rig.index[Spine] ? rig.index[Neck] : int16_t(-1)};
        out.skeleton.turned = joint[Spine].q;
        out.skeleton.placed = joint[Spine].t;
        out.skeleton.head = rig.parents[size_t(rig.index[Head])] == rig.index[Neck] ? rig.index[Head] : int16_t(-1);
        out.skeleton.rest = rig.rest;
        for (int i = rig.index[Spine]; i >= 0; i = rig.parents[size_t(i)]) {
            if (out.skeleton.deep == out.skeleton.up.size()) { out.skeleton.deep = 0; break; }
            out.skeleton.up[out.skeleton.deep++] = int16_t(i);
        }
        out.neck = point(joint[Neck].t);
        out.head = point(joint[Head].t);
        out.left = point(joint[Left].t);
        out.right = point(joint[Right].t);
        reason = "";
        return out;
    }
};

// The seat sample for one XR time. The measured torso always decides the seat.
// Joints that left the cover tolerances (an unusual animation) fall back to
// their reference positions on that torso instead of dropping the seat.
inline std::optional<BodySample> sample(const Reading& r, XrTime time,
                                        float units = Limits{}.unitsPerMetre) noexcept {
    if (time <= 0) return {};
    const auto rest = rig::seat(r.model, r.bind);
    if (!rest) return {};
    TorsoFrame frame{uint64_t(time), r.player, r.player, r.model, units,
                     r.spine, r.neck, r.head, r.left, r.right};
    BodyFeed live;
    live.open(time);
    if (live.submit(frame, *rest)) return live.seal();
    auto onTorso = [&](Vec bindPoint) {
        const Vec d = scale(minus(bindPoint, rest->spine), units);
        return plus(r.spine.position, plus(plus(scale(r.spine.right, d.x), scale(r.spine.up, d.y)),
                                           scale(r.spine.forward, d.z)));
    };
    frame.neck = onTorso(rest->neck);
    frame.head = onTorso(rest->head);
    frame.left = onTorso(rest->left);
    frame.right = onTorso(rest->right);
    BodyFeed rigid;
    rigid.open(time);
    if (rigid.submit(frame, *rest)) return rigid.seal();
    return {};
}

// Covers a short run of failed readings (a read that collides with the game
// writing the pose) so that the view never falls back to the game camera for
// a frame or two in the middle of a mission. The position continues at the
// last measured velocity of the AC, the orientation is held. Bounded in
// frames, in time and in distance; anything longer is a real loss.
class Bridge {
    struct Good { Reading reading{}; XrTime time{}; };
    Good last{}, before{};
    unsigned have{}, run{};
public:
    static constexpr unsigned kFrames = 6;
    static constexpr XrTime kAge = 120'000'000;  // ns
    void reset() noexcept { *this = {}; }
    [[nodiscard]] unsigned misses() const noexcept { return run; }
    void good(const Reading& r, XrTime time) noexcept {
        if (have && (r.player != last.reading.player || r.generation != last.reading.generation ||
                     time <= last.time)) have = 0;
        before = last;
        last = {r, time};
        have = have ? 2u : 1u;
        run = 0;
    }
    [[nodiscard]] std::optional<Reading> miss(XrTime time) noexcept {
        if (!have || time <= last.time || time - last.time > kAge || ++run > kFrames) {
            reset();
            return {};
        }
        Reading r = last.reading;
        if (have == 2) {
            const float ahead = float(uint64_t(time - last.time))*1e-9f;
            const float span = float(uint64_t(last.time - before.time))*1e-9f;
            const Vec step = span > .001f && span < .1f ?
                scale(minus(last.reading.ground.position, before.reading.ground.position), ahead/span) : Vec{};
            if (finite(step) && dot(step, step) < 25.f) {  // 5 m at most
                for (Vec* p : {&r.ground.position, &r.root.position, &r.spine.position, &r.neck, &r.head, &r.left, &r.right})
                    *p = plus(*p, step);
            }
        }
        return r;
    }
};

// Is the AC boosting? The motion tells; while it fires, the motion is the weapon's, and the speed over ground decides:
// walking is up to 22 m/s, boosting from 44 m/s (measured).
class Thrust {
    Vec at{};
    float speed{};
    XrTime last{};
    bool primed{};
public:
    static constexpr float kFast = 30.f;  // metres per second
    void reset() noexcept { *this = {}; }
    [[nodiscard]] bool apply(XrTime time, Vec position, Gait g, float units = 1.f) noexcept {
        const float dt = primed && time > last ? float(uint64_t(time) - uint64_t(last))*1e-9f : 0;
        const Vec step = minus(position, at);
        const float way = std::sqrt(step.x*step.x + step.z*step.z);
        if (!primed || dt > .1f || !(way < 10.f*units)) speed = 0;
        else if (dt > 0) speed += (way/dt - speed)*(1 - std::exp(-dt/.1f));
        at = position;
        last = time;
        primed = finite(position);
        return g == Gait::boost || (g == Gait::unknown && speed > kFast*units);
    }
    // A boost with a shake to take off, for the leash: every motion in the air counts as a boost above, but falling, hanging
    // and climbing have none, and the eye was 10 to 20 cm off the torso there for nothing (38 s in ten recordings).
    [[nodiscard]] bool hurried(std::optional<int32_t> motion, float units = 1.f) const noexcept {
        const bool air = motion && *motion >= 100000 && *motion < 200000;
        return !air || speed > kFast*units || gait(*motion - 100000) == Gait::boost;
    }
};

// The shake of a boost, in one number (the height of the seat, or its pitch, against the AC): the game swings the seat
// up and down by 15 to 20 cm every 0.7 s in an assault boost, by 7 cm and 1 degree every 2 s in a boost. Taken off whole,
// against the mean since the boost calmed down. A swing wider than `wild` is a movement (the start of the boost, a turn, a
// landing): it passes, and the calming fades out until it is over. The cut never exceeds `limit`, and never changes faster
// than `rate`: a landing would else be swallowed whole for five frames and then start at 8 m/s in one.
class Calm {
    float close{}, mean{}, quiet{}, share{}, taken{};
    bool primed{};
public:
    struct Config {
        float straight, limit, wild;  // the whole swing goes up to `straight`, then ever less of it, up to `limit`
        float rate;                   // per second. The measured shakes need 1.6 m/s
    };
    static constexpr Config kHeight{.14f, .20f, .35f, 2.f};  // metres. 0.20: the eye stays below the neck cover
    static constexpr Config kPitch{.0262f, .0349f, .0698f, .7f};  // radians: 1.5, 2 and 4 degrees, 40 a second
    void reset() noexcept { *this = {}; }
    [[nodiscard]] float weight() const noexcept { return share*share*(3 - 2*share); }
    // What to take off `x`. dt < 0: start again.
    [[nodiscard]] float apply(float x, float dt, bool boosting, Config c) noexcept {
        if (!primed || dt < 0 || !std::isfinite(x)) {
            reset();
            close = mean = std::isfinite(x) ? x : 0;
            primed = std::isfinite(x);
            return 0;
        }
        close += (x - close)*(1 - std::exp(-dt/.35f));
        quiet = boosting && std::abs(x - close) < c.wild ? quiet + dt : 0;
        share = quiet > .3f ? std::min(1.f, share + dt/.5f) : std::max(0.f, share - dt/.3f);
        mean += (x - mean)*(1 - std::exp(-dt/std::clamp(quiet, .35f, 2.f)));
        const float off = x - mean, size = std::abs(off), rest = c.limit - c.straight;
        const float cut = size <= c.straight ? size : c.straight + rest*std::tanh((size - c.straight)/rest);
        taken += std::clamp(weight()*std::copysign(cut, off) - taken, -c.rate*dt, c.rate*dt);
        return taken;
    }
};

// Light, bounded reduction of the animated bob of the seat (walking, landing).
// Translation only, measured against the AC's own frame:
//  - movement and turning of the AC pass through untouched (no lag),
//  - the basis is never filtered, so the view tilts exactly with the core,
//  - the seat never leaves the measured position by more than `limit`,
//  - the limit is approached smoothly, so a large motion (the dip of a hard
//    stop) does not change the eye's speed abruptly where it is reached,
//  - a root that snaps round in one frame (the game turns the model matrix at
//    once while the torso bones turn over several frames, measured 75 degrees)
//    carries the bob across in world space instead of making the eye jump,
//  - crouching for a jump and landing (2 to 3 metres within a few frames, measured)
//    stay under the same bounded cut. It is never switched off in mid-motion: that
//    threw the eye by the whole cut, 10 cm, for one frame,
//  - while the AC boosts, Calm takes the up and down off whole instead of by half.
// Numbers: docs/body_camera.md, "Head bob".
class BobSoftener {
    Vec mean{};
    Vec fast{};       // last fast part, in the axes of `before`
    Calm calm;        // the height, in a boost
    Camera before{};  // root of the last sample
    XrTime last{};
    uint64_t generation{};
    bool primed{};
public:
    struct Config {
        float keep = .5f;    // share of the fast bob that stays visible
        float tau = .35f;    // seconds; slower changes (leaning, crouching) are kept in full
        float limit = .12f;  // metres
    };
    void reset() noexcept { *this = {}; }
    Vec apply(XrTime time, const Camera& root, Vec seat, uint64_t source,
              float units = 1.f, Config c = {}, bool boosting = false) noexcept {
        const Vec d = minus(seat, root.position);
        const Vec local{dot(d, root.right), dot(d, root.up), dot(d, root.forward)};
        const float dt = primed && time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : -1.f;
        if (!primed || source != generation || dt < 0 || dt > .1f || !finite(local) ||
            !root.usable() || !(units > 0)) {
            mean = local;
            fast = {};
            before = root;
            last = time;
            generation = source;
            primed = finite(local) && root.usable();
            calm.reset();
            return seat;
        }
        last = time;
        // More than 10 degrees in one sample is a snap of the model matrix, not a turn.
        if (.5f*(dot(root.forward, before.forward) + dot(root.right, before.right)) < .9848f) {
            const Vec world = plus(plus(scale(before.right, fast.x), scale(before.up, fast.y)),
                                   scale(before.forward, fast.z));
            mean = minus(local, {dot(world, root.right), dot(world, root.up), dot(world, root.forward)});
        }
        before = root;
        mean = plus(mean, scale(minus(local, mean), 1 - std::exp(-dt/c.tau)));
        fast = minus(local, mean);
        const float size = std::sqrt(dot(fast, fast));
        if (!(size < 10.f*units)) {  // another model or a broken pose, not a movement
            mean = local;
            fast = {};
            calm.reset();
            return seat;
        }
        const float steady = calm.apply(local.y/units, dt, boosting, Calm::kHeight)*units;
        Vec cut = scale(fast, 1 - c.keep);
        const float amount = size*(1 - c.keep), most = c.limit*units;
        if (!(most > 0)) return seat;
        if (amount > 1e-6f) cut = scale(cut, most*std::tanh(amount/most)/amount);
        cut.y = cut.y*(1 - calm.weight()) + steady;
        return minus(seat, plus(plus(scale(root.right, cut.x), scale(root.up, cut.y)),
                                scale(root.forward, cut.z)));
    }
};

// AC6仕様: "カメラを上下に向けた時、上半身を45度程度は上下に追従させる。それ以上は
// 追従しない。ロックオンリングだけ動いていく".
//
// Measured 2026-12-22 (AC TEST, standing, no target, not firing; docs/body_camera.md,
// "Aim pitch"): the game's own torso does not pitch with the aim at all (0.000
// degrees) while the aim camera goes to +69 and -81 degrees. The follow is
// therefore added to the seat here, from the game's aim camera:
//  - equal to the aim's elevation up to limit-knee, then levelling off at
//    `limit` without a kink. The lock ring is drawn from the game camera, so it
//    keeps moving on alone.
//  - only for an aim ahead of the torso. It fades out for an aim to the side,
//    where a pitch about the torso's own right axis would not point at it.
//  - the torso's own pitch counts towards it. While a weapon fires, the game itself
//    pitches the torso to the aim (measured 2026-12-22, docs/body_camera.md: +28 degrees
//    at an aim of +69, -40 at -81; it can also let go within 0.4 s with the button still
//    held). Only the rest up to the follow is added, so the two never add up beyond the
//    stop.
//  - it never takes anything off the torso's own tilt (no pitch lock): a torso that
//    already leans further, or the other way (boosting), keeps its lean in full.
//  - eased and rate limited, so a camera shake or a lock snap cannot jerk the view.
class AimFollow {
    float value{};
    XrTime last{};
    uint64_t generation{};
    bool primed{};
public:
    struct Config {
        float limit = .7853982f;  // 45 degrees
        float knee = .1745329f;   // the last 10 degrees are rounded off
        float tau = .10f;         // seconds
        float rate = 3.1415927f;  // radians per second, upper bound of the added pitch rate
        float ahead = .8660254f;  // cos 30: full follow for an aim inside this cone of headings
        float aside = .2588190f;  // cos 75: none outside this one
    };
    // The identity up to limit-knee, then a tanh shoulder that ends at limit.
    [[nodiscard]] static float soft(float angle, float limit, float knee) noexcept {
        if (!std::isfinite(angle) || !(limit > 0)) return 0;
        if (!(knee > 1e-6f)) return std::clamp(angle, -limit, limit);
        knee = std::min(knee, limit);
        const float size = std::abs(angle), straight = limit - knee;
        if (size <= straight) return angle;
        return std::copysign(straight + knee*std::tanh((size - straight)/knee), angle);
    }
    // The pitch the seat should take over from the aim, before easing. Radians, up positive.
    // `aim` is the game's own camera of this frame (its forward is the aim direction).
    [[nodiscard]] static float wanted(const Camera& aim, const Camera& root, const Camera& torso,
                                      Config c = {}) noexcept {
        if (!aim.usable() || !root.usable() || !torso.usable()) return 0;
        const float rise = std::clamp(dot(aim.forward, root.up), -1.f, 1.f);
        // Headings on the AC's own ground plane. The camera's right row stays level, so its
        // heading is defined even when it looks almost straight down (-81 degrees).
        auto level = [&](Vec v) {
            v = minus(v, scale(root.up, dot(v, root.up)));
            const float n = std::sqrt(dot(v, v));
            return n > .05f ? scale(v, 1/n) : Vec{};
        };
        const float facing = dot(level(cross(aim.right, root.up)), level(torso.forward));
        float share = (facing - c.aside)/std::max(c.ahead - c.aside, 1e-3f);
        share = std::clamp(share, 0.f, 1.f);
        share = share*share*(3 - 2*share);
        return soft(std::asin(rise), c.limit, c.knee)*share;
    }
    // The torso's own pitch against the AC's ground plane. Radians, up positive.
    [[nodiscard]] static float own(const Camera& root, const Camera& torso) noexcept {
        if (!root.usable() || !torso.usable()) return 0;
        return std::asin(std::clamp(dot(torso.forward, root.up), -1.f, 1.f));
    }
    // What is left to add to reach `follow` when the torso itself is at `own`.
    [[nodiscard]] static float rest(float follow, float own) noexcept {
        return follow > 0 ? std::max(0.f, follow - std::max(0.f, own))
                          : std::min(0.f, follow - std::min(0.f, own));
    }
    void reset() noexcept { *this = {}; }
    // The eased pitch the seat follows to (own pitch included), before `rest`.
    [[nodiscard]] float current() const noexcept { return primed ? value : 0; }
    // One call per camera request. Returns the pitch to add to the seat for this frame.
    // The aim is eased, the torso's own pitch is taken off as it is: when the game lets
    // go of its own pitch, the view stays where it was.
    // `on` = false eases back to the plain torso view, so the user can switch it while looking up.
    float apply(XrTime time, const Camera& aim, const Camera& root, const Camera& torso,
                uint64_t source, Config c = {}, bool on = true) noexcept {
        const float target = on ? wanted(aim, root, torso, c) : 0;
        const float dt = primed && time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : -1.f;
        if (!primed || source != generation || dt < 0 || dt > .1f) {
            value = target;  // first frame, another rig, a pause: nothing to ease from
            last = time;
            generation = source;
            primed = true;
            return rest(value, own(root, torso));
        }
        last = time;
        float step = (target - value)*(c.tau > 1e-4f ? 1 - std::exp(-dt/c.tau) : 1.f);
        const float most = c.rate*dt;
        if (c.rate > 0) step = std::clamp(step, -most, most);
        value += step;
        if (!on && std::abs(value) < 1e-3f) value = 0;  // done: the seat is the torso again, exactly
        return rest(value, own(root, torso));
    }
};

// Pitches a seat sample about its own eye point: the eye stays where the
// measured torso puts it, the basis (and with it the lining, which is kept in
// seat space) tilts up by `angle` radians about the torso's right axis.
[[nodiscard]] inline std::optional<BodySample> pitched(const BodySample& in, float angle,
                                                       float units = Limits{}.unitsPerMetre) noexcept {
    if (!std::isfinite(angle)) return {};
    if (std::abs(angle) < 1e-6f) return in;
    const auto seat = in.profile.mounted(in.model, in.torso, units);
    if (!seat) return {};
    const float c = std::cos(angle), s = std::sin(angle);
    BodySample out = in;
    out.tilt += angle;  // the covers of the neck and the arms stay with the AC
    // forward = right x up in this convention: +angle lifts forward towards up.
    out.torso.forward = plus(scale(in.torso.forward, c), scale(in.torso.up, s));
    out.torso.up = minus(scale(in.torso.up, c), scale(in.torso.forward, s));
    const Vec arm = minus(seat->position, in.torso.position);
    const Vec local{dot(arm, in.torso.right), dot(arm, in.torso.up), dot(arm, in.torso.forward)};
    out.torso.position = minus(seat->position,
        plus(plus(scale(out.torso.right, local.x), scale(out.torso.up, local.y)),
             scale(out.torso.forward, local.z)));
    if (!out.torso.usable()) return {};
    return out;
}

// The nodding of the seat in a boost, taken off like the height. For the plain torso, before the aim tilts it.
class NodCalm {
    Calm calm;
    XrTime last{};
    uint64_t generation{};
public:
    void reset() noexcept { *this = {}; }
    [[nodiscard]] float apply(XrTime time, const Camera& root, const Camera& torso, uint64_t source, bool boosting) noexcept {
        const float dt = source == generation && time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : -1.f;
        last = time;
        generation = source;
        return calm.apply(AimFollow::own(root, torso), dt > .1f ? -1.f : dt, boosting, Calm::kPitch);
    }
};

// Two readings one frame apart: was the AC put somewhere else? Between two shots of a cutscene it is. No game speed does
// that: 90 m/s, 1.2 m in a frame of 1/75 s, and the seat's softeners would swing over to the new place. (3 m until 42e:
// six shots in the files stand 1.3 to 2.9 m from the one before.)
[[nodiscard]] inline bool placedAnew(const Reading& from, const Reading& to, float units = Limits{}.unitsPerMetre, float seconds = 1/75.f) noexcept {
    const Vec step = minus(to.ground.position, from.ground.position);
    const float most = 90*std::max(seconds, 1/75.f)*units;
    return !(dot(step, step) < most*most) || !(dot(from.root.forward, to.root.forward) > .94f) ||
           !(dot(from.root.up, to.root.up) > .94f);     // 20 degrees
}

// The game moves the drawn AC against its model matrix in single frames: it takes the pitch of
// an assault boost back at once when the boost ends (measured 22 degrees). The seat follows the
// drawn AC exactly, only not faster than this. (Until 42c the place was held to 8 m/s as well: under the leash that was one
// frame of 10 cm back and one of 8 cm forth again, at the end of every assault boost.)
// Standing on a slope the AC is drawn up to 0.83 m higher than it stands, and the first step takes that
// back within 0.06 s (mission 7920, docs/body_camera.md). Such a lift, as far as the AC's own way up or
// down does not explain it, is caught up softly. Everything else passes through untouched.
// The seat is never more than `most` metres away from the drawn torso for that: up to 42a it was 0.83 m, and the
// AC's own chin came down into the middle of the front view (BACKLOG 65). What is over it goes through at once.
class DrawnEase {
    float pitch{};    // radians, up positive
    float behind{}, closing{}; // of a sudden lift: still to come, and its speed
    float height{}, lifted{}; // of the model matrix, of the drawn one above it
    XrTime last{};
    uint64_t generation{};
    bool primed{}, upright{};
public:
    static constexpr float kTurn = 2.6f;  // radians per second, 150 degrees
    static constexpr float kCalm = .4f;   // metres per second, a lift that slow is no sudden one
    static constexpr float kCatch = 15.f; // per second: 0.10 m are caught up at 0.6 m/s at most, within 0.3 s
    static constexpr float kMost = .10f;  // metres
    void reset() noexcept { *this = {}; }
    [[nodiscard]] static float turned(const Reading& r) noexcept {
        return std::asin(std::clamp(dot(r.root.forward, r.ground.up), -1.f, 1.f));
    }
    // The sample to use for this frame.
    std::optional<BodySample> apply(XrTime time, const Reading& r, const BodySample& in,
                                    float units = Limits{}.unitsPerMetre, float most = kMost) noexcept {
        if (!in.profile.mounted(in.model, in.torso, units) || !r.root.usable() || !r.ground.usable()) { reset(); return in; }
        const float angle = turned(r);
        // An assault boost swings the AC about a point 9.85 m above its feet, which move sideways then: 0.05 m = 0.3 degrees.
        const Vec feet = minus(r.root.position, r.ground.position);
        const float high = dot(feet, r.ground.up);
        const Vec sideways = minus(feet, scale(r.ground.up, high));
        const bool straight = dot(sideways, sideways) < .05f*.05f*units*units;
        const float now = dot(r.ground.position, r.ground.up);
        const float dt = primed && time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : -1.f;
        if (!primed || r.generation != generation || dt < 0 || dt > .1f) {
            pitch = angle;
            behind = closing = 0;
        } else {
            if (straight && upright) {
                const float lift = high - lifted, way = now - height;
                const float own = lift*way < 0 ? std::abs(way) : 0;
                if (const float sudden = std::abs(lift) - own - kCalm*units*dt; sudden > 0)
                    behind = std::clamp(behind + std::copysign(sudden, lift), -most*units, most*units);
            }
            pitch = std::abs(angle - pitch) > kTurn*dt ? pitch + std::copysign(kTurn*dt, angle - pitch) : angle;
            const float c = closing + kCatch*behind, k = std::exp(-kCatch*dt);  // a critically damped spring
            behind = (behind + c*dt)*k;
            closing = (closing - kCatch*c*dt)*k;
        }
        height = now;
        lifted = high;
        upright = straight;
        last = time;
        generation = r.generation;
        primed = true;
        auto out = pitched(in, pitch - angle, units);
        if (out) out->torso.position = minus(out->torso.position, scale(r.ground.up, behind));
        return out;
    }
};

// The last word on the place of the eye, after all the easing and calming together: no further than `most` from where
// the drawn torso holds it. A little of it reads as the drive of the machine, much of it takes the cabin out of the AC.
// In a boost it is kBoost: Calm needs that much to take the shake off (with 0.10 m four fifths of it came back in the
// worst assault boost, docs/body_camera.md). After the boost the leash is drawn in evenly, not in one frame.
// It also keeps the numbers for the log: with the head hidden nobody would see it any more.
class Leash {
public:
    // Metres, outside and in a boost; `asked`: outside a boost, before the leash; `held`: frames at the end of the leash.
    struct Seen { float furthest{}, boost{}, asked{}; unsigned frames{}, held{}; };
    static constexpr float kBoost = .20f;   // metres
    static constexpr float kLetOut = 1.f;   // metres per second. At once was a jump of 3 cm where the leash was tight
    static constexpr float kDrawIn = .4f;   // metres per second
    // Metres. More than this asked for outside a boost, before the leash, is a mistake. The easing may ask for `most`, and in slow
    // air and at a landing the calming for 0.12 to 0.20 on top of it: 0.24 at most in ten recordings (docs/body_camera.md).
    // With 40 cm the calming asks for up to .40 itself (soften()).
    [[nodiscard]] static constexpr float fault(float most) noexcept { return most > .3f ? most + .45f : std::max(.25f, most + .15f); }
    void reset() noexcept { *this = {}; }
    [[nodiscard]] Vec apply(XrTime time, Vec torso, Vec eye, float most, bool boosting, float units = 1.f) noexcept {
        const float dt = last && time >= last ? float(uint64_t(time) - uint64_t(last))*1e-9f : -1.f;
        const float want = boosting ? std::max(most, kBoost) : most;
        length = dt < 0 || dt > .1f ? want : want > length ? std::min(want, length + kLetOut*dt) : std::max(want, length - kDrawIn*dt);
        last = time;
        const Vec off = minus(eye, torso);
        float slip = std::sqrt(dot(off, off))/units;
        if (!std::isfinite(slip)) return torso;
        ++seen.frames;
        if (length <= most) seen.asked = std::max(seen.asked, slip);
        if (slip > length) {
            eye = plus(torso, scale(off, length/slip));
            slip = length;
            ++seen.held;
        }
        float& longest = length > most ? seen.boost : seen.furthest;
        longest = std::max(longest, slip);
        return eye;
    }
    [[nodiscard]] Seen take() noexcept { return std::exchange(seen, {}); }
private:
    Seen seen;
    float length{};
    XrTime last{};
};
// HEAD BOB, by its place in the settings: 0 off (the eye goes with the torso), 1 up to 10 cm, 2 up to 20 cm, 3 up to 40 cm (view_choice.hpp).
[[nodiscard]] constexpr float leash(int choice) noexcept { return choice <= 0 ? 0.f : choice == 1 ? .10f : choice == 2 ? .20f : .40f; }
// And what of the bob stays. A longer leash alone changes nothing at a jump or a landing: the softener takes off a half and never more than 12 cm. Over three recorded
// runs the torso goes up and down by 1.28 m there, with 20 cm 1.02 of it are left, with a leash of 40 and the same softener 1.02, with this one .72 (docs/body_camera.md, 175).
[[nodiscard]] constexpr BobSoftener::Config soften(int choice) noexcept { return choice >= 3 ? BobSoftener::Config{.2f, .35f, .40f} : BobSoftener::Config{}; }
// AC6VR_SEAT_LEASH=<1 to 30>, centimetres.
[[nodiscard]] constexpr float leash(const wchar_t* text, unsigned long size) noexcept {
    int cm = 0;
    if (size < 1 || size > 2) return DrawnEase::kMost;
    for (unsigned long i = 0; i < size; ++i) {
        if (text[i] < L'0' || text[i] > L'9') return DrawnEase::kMost;
        cm = cm*10 + (text[i] - L'0');
    }
    return cm >= 1 && cm <= 30 ? float(cm)*.01f : DrawnEase::kMost;
}

}  // namespace ac6::body
