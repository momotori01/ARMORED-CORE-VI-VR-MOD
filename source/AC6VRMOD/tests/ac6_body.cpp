// CPU only. A synthetic address space laid out like AC6 1.09: WorldChrMan,
// PlayerIns, ChrCtrl, the parts table and the assembled hkaPose.
// No game, hook, window or GPU.
#include "ac6_body.hpp"
#include "camera_filter.hpp"
#include "head_follow.hpp"
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ac6;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

namespace {
struct Fake final : mem::Memory {
    std::map<uintptr_t, std::vector<unsigned char>> blocks;
    uintptr_t image = 0x140000000ull, next = 0x7ff4f0000000ull;
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return false;
        --it;
        if (a + n > it->first + it->second.size()) return false;
        std::memcpy(out, it->second.data() + (a - it->first), n);
        return true;
    }
    bool locked{};
    mutable unsigned writes{};
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override {
        auto it = blocks.upper_bound(a);
        if (locked || it == blocks.begin()) return false;
        --it;
        if (a + n > it->first + it->second.size()) return false;
        std::memcpy(const_cast<unsigned char*>(it->second.data()) + (a - it->first), in, n);
        ++writes;
        return true;
    }
    uintptr_t base() const noexcept override { return image; }
    uintptr_t alloc(size_t n) {
        const auto at = next;
        blocks[at].assign(n, 0);
        next += (n + 0x1fff) & ~size_t(0xfff);  // leave an unmapped page between blocks
        return at;
    }
    template<class T> void set(uintptr_t a, const T& v) {
        auto it = blocks.upper_bound(a);
        REQUIRE(it != blocks.begin());
        --it;
        REQUIRE(a + sizeof(T) <= it->first + it->second.size());
        std::memcpy(it->second.data() + (a - it->first), &v, sizeof(T));
    }
};

using body::Xform;
Rot axisAngle(Vec axis, float angle) {
    const float s = std::sin(angle/2)/std::sqrt(dot(axis, axis));
    return {axis.x*s, axis.y*s, axis.z*s, std::cos(angle/2)};
}
bool nearly(float a, float b, float limit = 1.e-4f) { return std::abs(a - b) <= limit; }
bool nearly(Vec a, Vec b, float limit = 1.e-4f) {
    const Vec d = minus(a, b);
    return finite(d) && dot(d, d) <= limit*limit;
}

// Bones in Havok order. Model space: X left, Y up, Z back.
constexpr const char* kNames[] = {"Master", "Root", "Root_Rot_XYZ", "BD_Root", "Spine", "Spine1",
    "Neck", "Head", "L_Clavicle", "L_ArmJoint", "R_Clavicle", "R_ArmJoint", "PM_AM_7010_120"};
constexpr int16_t kParents[] = {-1, 0, 1, 2, 3, 4, 5, 6, 5, 8, 5, 10, 9};
constexpr unsigned kBones = 13;
enum { Master, RootBone, RootRot, BdRoot, SpineBase, Spine1, NeckBone, HeadBone, LClav, LArm, RClav, RArm, Plate };

// Joints of a made-up core, about as large as a real one; the two shoulders differ a little on purpose.
// right/up/forward, moved up and back by kLift like the core of an assembled AC.
constexpr Vec kLift{0, 2.1f, -.3f};
const rig::Joints madeCore{{0, 5.8f, .02f}, {0, 6.05f, .01f}, {0, 7.9f, -.22f}, {0, 8.f, -.2f}, {-1.7f, 7.6f, -.5f}, {1.74f, 7.62f, -.52f}};
struct World {
    Fake m;
    uintptr_t wcm{}, player{}, ctrl{}, pad{}, parts{}, holder{}, skeleton{}, parents{}, bones{},
              reference{}, local{}, model{}, flags{};
    uintptr_t entry[4]{}, path[4]{};
    std::vector<uintptr_t> nameAt;
    Xform refModel[kBones];

    static Xform modelBind(unsigned i) {
        auto seat = [](float x, float y, float z) { return Vec{-x, y + kLift.y, -z - kLift.z}; };
        auto joint = [&](Vec v) { return seat(v.x, v.y, v.z); };
        const Rot spineAxes{.70710678f, .70710678f, 0, 0};  // bone X along the spine
        switch (i) {
        case Master: return {{0, 0, -kLift.z}};
        case RootBone: return {{0, 6.9f, -kLift.z}};
        case RootRot: return {{0, 6.9f, -kLift.z}, {0, .70710678f, 0, .70710678f}};
        case BdRoot: return {joint(madeCore.root)};
        case SpineBase: return {seat(0, 5.95f, .01f), spineAxes};
        case Spine1: return {joint(madeCore.spine), spineAxes};
        case NeckBone: return {joint(madeCore.neck), {.701836f, .701836f, -.086175f, .086175f}};
        case HeadBone: return {joint(madeCore.head), {.701836f, .701836f, -.086175f, .086175f}};
        case LClav: return {seat(-.9f, 7.6f, -.5f)};
        case LArm: return {joint(madeCore.left)};
        case RClav: return {seat(.9f, 7.6f, -.5f), {0, 0, 1, 0}};
        case RArm: return {joint(madeCore.right), {0, 0, 1, 0}};
        default: return {seat(-2.2f, 7.2f, -.5f)};
        }
    }
    static Xform localOf(const Xform& parent, const Xform& child) {
        return {rotate(inverse(parent.q), minus(child.t, parent.t)), body::mul(inverse(parent.q), child.q)};
    }
    void putXform(uintptr_t array, unsigned i, const Xform& x) {
        const float raw[12] = {x.t.x, x.t.y, x.t.z, 0, x.q.x, x.q.y, x.q.z, x.q.w, x.s.x, x.s.y, x.s.z, 1};
        m.set(array + 48*i, raw);
    }
    // Writes a pose given in model space, as local and as model transforms.
    void pose(const Xform* modelSpace) {
        for (unsigned i = 0; i < kBones; ++i) {
            putXform(model, i, modelSpace[i]);
            putXform(local, i, kParents[i] < 0 ? modelSpace[i] : localOf(modelSpace[kParents[i]], modelSpace[i]));
            m.set(flags + 4*i, uint32_t(0));
        }
    }
    // Rotates Spine1 and everything below it about the Spine1 origin (model space).
    void bend(Rot delta, Xform* out) const {
        for (unsigned i = 0; i < kBones; ++i) {
            out[i] = refModel[i];
            bool below = false;
            for (int k = int(i); k >= 0; k = kParents[k]) below |= k == Spine1;
            if (!below) continue;
            out[i].t = plus(refModel[Spine1].t, rotate(delta, minus(refModel[i].t, refModel[Spine1].t)));
            out[i].q = body::mul(delta, refModel[i].q);
        }
    }
    void matrix(Vec x, Vec y, Vec z, Vec origin) {
        const float rows[16] = {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, origin.x, origin.y, origin.z, 1};
        m.set(ctrl + body::off::Ctrl_ModelMatrix, rows);
    }
    void drawn(Vec x, Vec y, Vec z, Vec origin) {
        const float rows[16] = {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, origin.x, origin.y, origin.z, 1};
        m.set(ctrl + body::off::Ctrl_DrawnMatrix, rows);
    }
    // The resource path of one parts slot: head, core, arms, legs.
    void part(unsigned slot, const char16_t* text) {
        char16_t copy[40]{};
        for (unsigned i = 0; text[i] && i < 39; ++i) copy[i] = text[i];
        m.set(path[slot], copy);
    }
    void core(const char16_t* text) { part(1, text); }
    void name(unsigned bone, const char* text, bool owned = false) {
        // End each string at the end of its block. Like the game's allocator
        // keep the address even: bit 0 of an hkStringPtr is a flag.
        const size_t n = std::strlen(text) + 1;
        const auto block = m.alloc(0x1000);
        const auto at = (block + 0x1000 - n) & ~uintptr_t(1);
        for (size_t i = 0; i < n; ++i) m.set(at + i, text[i]);
        nameAt[bone] = at;
        m.set(bones + 16*bone, uint64_t(at | (owned ? 1 : 0)));
    }
    World() {
        const auto image = m.image;
        m.blocks[image + mem::rva::WorldChrMan].assign(8, 0);
        wcm = m.alloc(0xB000);
        player = m.alloc(0x4800);
        ctrl = m.alloc(0x720);
        parts = m.alloc(0x400);
        holder = m.alloc(0x200);
        skeleton = m.alloc(0x80);
        parents = m.alloc(2*kBones);
        bones = m.alloc(16*kBones);
        reference = m.alloc(48*kBones);
        local = m.alloc(48*kBones);
        model = m.alloc(48*kBones);
        flags = m.alloc(4*kBones);
        m.set(image + mem::rva::WorldChrMan, uint64_t(wcm));
        m.set(wcm + mem::off::WCM_LocalPlayer, uint64_t(player));
        m.set(player, uint64_t(image + mem::rva::PlayerInsVtable));
        m.set(player + mem::off::Chr_ChrCtrl, uint64_t(ctrl));
        m.set(player + body::off::Chr_Parts, uint64_t(parts));
        m.set(player + body::off::Chr_PoseHolder, uint64_t(holder));
        m.set(ctrl, uint64_t(image + mem::rva::ChrCtrlVtable));
        m.set(ctrl + mem::off::Ctrl_Owner, uint64_t(player));
        // In a mission the player's controller is the pad-driven class.
        pad = m.alloc(0x400);
        m.set(pad, uint64_t(image + mem::rva::PadCtlVtable));
        m.set(pad + mem::off::Ctl_Owner, uint64_t(player));
        m.set(ctrl + mem::off::Ctrl_MoveCtrl, uint64_t(pad));
        m.set(ctrl + mem::off::Ctrl_CtlOverride, uint64_t(0));
        m.set(parts, uint64_t(image + body::rva::PartsVtable));
        const char16_t* const equipped[4] = {u"parts:/hd_m_1080.partsbnd", u"parts:/bd_m_8070.partsbnd",
                                             u"parts:/am_m_7010.partsbnd", u"parts:/WP_A_9900.partsbnd"};
        for (unsigned slot = 0; slot < 4; ++slot) {
            entry[slot] = m.alloc(0xE0);
            path[slot] = m.alloc(80);
            m.set(parts + body::off::Parts_First + body::off::Parts_Stride*slot, uint64_t(entry[slot]));
            m.set(entry[slot], uint64_t(image + body::rva::PartEntryVtable));
            m.set(entry[slot] + body::off::Entry_Path, uint64_t(path[slot]));
            part(slot, equipped[slot]);
        }
        m.set(holder, uint64_t(image + body::rva::PoseHolderVtable));
        const auto p = holder + body::off::Holder_Pose;
        m.set(p, uint64_t(skeleton));
        m.set(p + 0x08, uint64_t(local));  m.set(p + 0x10, int32_t(kBones));
        m.set(p + 0x18, uint64_t(model));  m.set(p + 0x20, int32_t(kBones));
        m.set(p + 0x28, uint64_t(flags));  m.set(p + 0x30, int32_t(kBones));
        m.set(skeleton, uint64_t(image + body::rva::SkeletonVtable));
        const auto a = skeleton + body::off::Skel_Arrays;
        m.set(a, uint64_t(parents));          m.set(a + 0x08, int32_t(kBones));
        m.set(a + 0x10, uint64_t(bones));     m.set(a + 0x18, int32_t(kBones));
        m.set(a + 0x20, uint64_t(reference)); m.set(a + 0x28, int32_t(kBones));
        nameAt.resize(kBones);
        for (unsigned i = 0; i < kBones; ++i) {
            m.set(parents + 2*i, kParents[i]);
            name(i, kNames[i], i%2 == 1);
            refModel[i] = modelBind(i);
        }
        for (unsigned i = 0; i < kBones; ++i)
            putXform(reference, i, kParents[i] < 0 ? refModel[i] : localOf(refModel[kParents[i]], refModel[i]));
        pose(refModel);
        matrix({-1, 0, 0}, {0, 1, 0}, {0, 0, -1}, {.1236f, -2.1808f, 1.1457f});  // the garage values
    }
};

void referencePose() {
    World w;
    body::Reader reader;
    const auto r = reader.read(w.m);
    if (!r) throw std::runtime_error(std::string("reference pose refused: ") + reader.failure());
    REQUIRE(!*reader.failure());
    REQUIRE(r->player == w.player && r->model == 8070 && r->mission && r->generation == 1);
    // The same joints as those of the made-up core, relative to BD_Root.
    for (auto [mine, file] : {std::pair{r->bind.spine, madeCore.spine}, {r->bind.neck, madeCore.neck},
                              {r->bind.head, madeCore.head}, {r->bind.left, madeCore.left},
                              {r->bind.right, madeCore.right}})
        REQUIRE(nearly(mine, minus(file, madeCore.root)));
    REQUIRE(nearly(r->bind.root, {}));
    // The matrix turns the model half a turn: the AC faces world +Z, its right is world +X.
    REQUIRE(nearly(r->root.right, {1, 0, 0}) && nearly(r->root.up, {0, 1, 0}) && nearly(r->root.forward, {0, 0, 1}));
    REQUIRE(nearly(r->spine.right, {1, 0, 0}) && nearly(r->spine.up, {0, 1, 0}) && nearly(r->spine.forward, {0, 0, 1}));
    const Vec origin{.1236f, -2.1808f, 1.1457f};
    auto world = [&](Vec seat) { return plus(origin, plus(seat, kLift)); };
    REQUIRE(nearly(r->spine.position, world(madeCore.spine)));
    REQUIRE(nearly(r->neck, world(madeCore.neck)) && nearly(r->left, world(madeCore.left)) &&
            nearly(r->right, world(madeCore.right)));
    REQUIRE(r->left.x < r->spine.position.x && r->right.x > r->spine.position.x);

    const auto s = body::sample(*r, 1234);
    REQUIRE(s && s->time == 1234 && s->model == 8070);
    const auto fit = rig::place(8070, r->bind);
    REQUIRE(fit);
    const auto seat = s->locate(1234, 1);
    REQUIRE(seat && !s->locate(1235, 1));
    REQUIRE(nearly(seat->position, plus(r->spine.position, minus(fit->eye, fit->spine))));
    REQUIRE(nearly(seat->forward, {0, 0, 1}));
    // A second read of the same skeleton keeps its generation.
    const auto again = reader.read(w.m);
    REQUIRE(again && again->generation == 1);
}

void movingTorso() {
    World w;
    body::Reader reader;
    // Lean 20 degrees forward and turn 30 degrees to the AC's left, in model space.
    // Model forward is -Z and model right is -X.
    const Rot delta = body::mul(axisAngle({0, 1, 0}, .5235988f), axisAngle({1, 0, 0}, -.3490659f));
    Xform bent[kBones];
    w.bend(delta, bent);
    w.pose(bent);
    // The AC itself is turned a quarter and stands somewhere else.
    const Vec x{0, 0, 1}, y{0, 1, 0}, z{-1, 0, 0}, origin{120, 35, -48};
    w.matrix(x, y, z, origin);
    auto direction = [&](Vec v) { return plus(plus(scale(x, v.x), scale(y, v.y)), scale(z, v.z)); };
    auto point = [&](Vec v) { return plus(direction(v), origin); };

    const auto r = reader.read(w.m);
    REQUIRE(r);
    REQUIRE(nearly(r->root.forward, direction({0, 0, -1})) && nearly(r->root.right, direction({-1, 0, 0})));
    REQUIRE(nearly(r->spine.forward, direction(rotate(delta, {0, 0, -1}))));
    REQUIRE(nearly(r->spine.right, direction(rotate(delta, {-1, 0, 0}))));
    REQUIRE(nearly(r->spine.up, direction(rotate(delta, {0, 1, 0}))));
    REQUIRE(r->spine.usable() && r->spine.forward.y < -.3f);  // nose down
    REQUIRE(nearly(r->spine.position, point(bent[Spine1].t)));
    REQUIRE(nearly(r->neck, point(bent[NeckBone].t), 2.e-4f) && nearly(r->left, point(bent[LArm].t), 2.e-4f));

    // The seat turns and tilts with the core, and the joints stay where the
    // cover expects them, because the whole chest moved rigidly.
    const auto s = body::sample(*r, 77);
    const auto fit = rig::place(8070, r->bind);
    REQUIRE(s && fit);
    const auto seat = s->locate(77, 1);
    REQUIRE(seat && nearly(seat->forward, r->spine.forward) && nearly(seat->up, r->spine.up));
    REQUIRE(nearly(s->profile.neck, fit->neck, 3.e-4f) && nearly(s->profile.left, fit->left, 3.e-4f) &&
            nearly(s->profile.right, fit->right, 3.e-4f));

    // Stale model transforms: every needed bone is rebuilt from the locals.
    const auto clean = *r;
    for (unsigned i = 0; i < kBones; ++i) {
        w.m.set(w.flags + 4*i, uint32_t(body::kModelDirty));
        w.putXform(w.model, i, {{9, 9, 9}, {1, 0, 0, 0}});
    }
    const auto dirty = reader.read(w.m);
    REQUIRE(dirty && nearly(dirty->spine.position, clean.spine.position, 2.e-4f) &&
            nearly(dirty->spine.forward, clean.spine.forward) && nearly(dirty->head, clean.head, 3.e-4f) &&
            nearly(dirty->right, clean.right, 3.e-4f));
    // Only the end of a chain stale: the clean ancestor is trusted.
    w.pose(bent);
    w.m.set(w.flags + 4*LArm, uint32_t(body::kModelDirty));
    w.putXform(w.model, LArm, {{9, 9, 9}});
    const auto partial = reader.read(w.m);
    REQUIRE(partial && nearly(partial->left, clean.left, 2.e-4f));
    // An arm thrown jump out keeps the seat. Only the cover uses the bind joints.
    Xform thrown[kBones];
    w.bend(delta, thrown);
    thrown[LArm].t = plus(thrown[LArm].t, {2.5f, 0, 0});
    w.pose(thrown);
    const auto wide = reader.read(w.m);
    REQUIRE(wide);
    const auto kept = body::sample(*wide, 78);
    REQUIRE(kept && nearly(kept->locate(78, 1)->position, seat->position) &&
            nearly(kept->profile.left, fit->left, 3.e-4f));
}

// The matrix the AC is drawn with (measured 2026-12-23, mission 7920, core 8070): in an assault
// boost with the aim 22.36 degrees down its origin was 1.03 m above and 3.71 m behind the model's.
void drawnMatrix() {
    const Vec x{0, 0, 1}, y{0, 1, 0}, z{-1, 0, 0}, origin{132.03f, 166.874f, -335.547f};
    auto direction = [&](Vec v) { return plus(plus(scale(x, v.x), scale(y, v.y)), scale(z, v.z)); };
    World w;
    body::Reader reader;
    w.matrix(x, y, z, origin);
    const auto flat = reader.read(w.m);  // the drawn matrix is still all zero: not used
    REQUIRE(flat && !flat->drawn && nearly(flat->root.position, origin));
    w.drawn(x, y, z, origin);
    const auto level = reader.read(w.m);
    REQUIRE(level && level->drawn && nearly(body::DrawnEase::turned(*level), 0) && nearly(level->spine.position, flat->spine.position) &&
            nearly(level->spine.forward, flat->spine.forward));

    // Moved only: the whole seat goes with it, the AC's own place does not.
    w.drawn(x, y, z, plus(origin, {0, .344f, 0}));
    const auto raised = reader.read(w.m);
    REQUIRE(raised && raised->drawn && nearly(raised->spine.position, plus(flat->spine.position, {0, .344f, 0})) &&
            nearly(raised->head, plus(flat->head, {0, .344f, 0})) && nearly(raised->ground.position, origin));

    // Turned nose down about the AC's right axis (model -X), like the recording.
    const float a = 22.36f*.0174532925f;
    const Rot turn = axisAngle({1, 0, 0}, -a);
    const Vec tx = direction(rotate(turn, {1, 0, 0})), ty = direction(rotate(turn, {0, 1, 0})),
              tz = direction(rotate(turn, {0, 0, 1})), moved = plus(origin, direction({0, 1.031f, 3.706f}));
    w.drawn(tx, ty, tz, moved);
    const auto dive = reader.read(w.m);
    REQUIRE(dive && dive->drawn && nearly(body::DrawnEase::turned(*dive), -a, 1.e-4f) &&
            nearly(dive->ground.position, origin));
    REQUIRE(nearly(dive->spine.forward, direction(rotate(turn, {0, 0, -1}))) && dive->spine.forward.y < -.37f);
    const Vec model = w.refModel[Spine1].t;
    REQUIRE(nearly(dive->spine.position, plus(moved, direction(rotate(turn, model))), 2.e-4f));
    const auto a0 = body::sample(*flat, 5)->locate(5, 1), a1 = body::sample(*dive, 5)->locate(5, 1);
    REQUIRE(a0 && a1 && nearly(a1->forward, direction(rotate(turn, {0, 0, -1}))));
    // The turn is about a point near the core, so the eye hardly moves although the origin went 3.8 m.
    const Vec shift = minus(a1->position, a0->position);
    REQUIRE(dot(shift, shift) < 1.f);

    // Something else at that address: the model matrix, as before.
    w.drawn(x, y, z, plus(origin, {0, 0, 40}));
    REQUIRE(!reader.read(w.m)->drawn);
    w.drawn(x, scale(y, 1.2f), z, origin);
    REQUIRE(!reader.read(w.m)->drawn);
    w.drawn(scale(x, -1), y, scale(z, -1), origin);
    const auto behind = reader.read(w.m);
    REQUIRE(behind && !behind->drawn && nearly(behind->spine.forward, flat->spine.forward) && body::DrawnEase::turned(*behind) == 0);
}

// Recorded in assault boosts against a wall: the axes of the drawn matrix up to 1e-5 short, a little askew.
void shortAxes() {
    const Vec origin{42.1f, -11.8f, -250.03f};
    for (const float tilt : {0.f, .38f, -.72f}) {
        const float c = std::cos(tilt), s = std::sin(tilt);
        const Vec x{0, 0, 1}, y{s, c, 0}, z{-c, s, 0};
        const float shorter = 1 - 1.e-5f;
        World w;
        body::Reader reader;
        w.matrix({0, 0, 1}, {0, 1, 0}, {-1, 0, 0}, origin);
        w.drawn(scale(x, shorter), plus(scale(y, shorter), scale(z, 8.e-6f)), scale(z, shorter), origin);
        const auto r = reader.read(w.m);
        REQUIRE(r && r->drawn);
        for (const Camera* a : {&r->root, &r->ground, &r->spine})
            for (const Vec v : {a->right, a->up, a->forward}) REQUIRE(std::abs(dot(v, v) - 1) < 1.e-6f);
        REQUIRE(std::abs(dot(r->root.up, r->root.forward)) < 1.e-6f && nearly(r->root.up, y, 2.e-5f) &&
                nearly(r->root.forward, scale(z, -1), 2.e-5f) && nearly(r->root.position, origin, 0));
        const auto seat = body::sample(*r, 5)->locate(5, 1);
        REQUIRE(seat && std::abs(dot(seat->forward, seat->forward) - 1) < 2.e-6f);
        REQUIRE(sameView(*seat, *seat));
    }
    // The check of the eye itself: the same camera is the same, however long its axes are.
    Camera eye{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, origin}, dull = eye;
    dull.forward.z = dull.up.y = 1 - 2.e-5f;
    REQUIRE(dot(dull.forward, dull.forward) < .99999f && sameView(dull, dull) && sameView(eye, dull));
    // A headset may give an orientation a little off length 1 (accepted up to 0.0005). Up to 41w that shortened the
    // eye's axes: looking away from where the seat was centred, the check threw the eye away in most directions.
    const auto views = [](float yaw, float length) {
        std::array<XrView, 2> v{};
        for (int i = 0; i < 2; ++i) {
            v[i].type = XR_TYPE_VIEW;
            v[i].pose.orientation = {0, std::sin(yaw/2)*length, 0, std::cos(yaw/2)*length};
            v[i].pose.position = rotate({0, std::sin(yaw/2), 0, std::cos(yaw/2)}, {i ? .032f : -.032f, 0, 0});
            v[i].fov = {-.9f, .9f, .8f, -.8f};
        }
        return v;
    };
    const auto stretched = [](Rot q, Vec p) {                      // rotate() up to 41w
        const Vec v{q.x, q.y, q.z}, t = scale(cross(v, p), 2);
        return plus(p, plus(scale(t, q.w), cross(v, t)));
    };
    const auto product = [](Vec forward, Vec up) {                 // and the check, for a camera read back unchanged
        return dot(forward, forward) >= .99999f && dot(up, up) >= .99999f;
    };
    unsigned directions = 0, thrown = 0;
    for (const float off : {0.f, 1.e-5f, 3.e-5f, 1.e-4f, 4.e-4f, -1.e-4f}) {
        unsigned lost = 0;
        for (int degrees = 0; degrees < 360; degrees += 5) {
            Seat chair;
            const auto front = views(0, 1), around = views(float(degrees)*.0174532925f, 1 - off);
            const XrView a[2]{front[0], front[1]}, b[2]{around[0], around[1]};
            REQUIRE(chair.locate(1, eye, a, 1));
            const auto turned = chair.locate(2, eye, b, 1);
            REQUIRE(turned);
            const Rot q = around[0].pose.orientation;
            lost += 2*!product(stretched(q, {0, 0, -1}), stretched(q, {0, 1, 0}));
            for (const Eye& e : turned->eye) {
                const Camera& c = e.camera;
                REQUIRE(sameView(c, c) && product(c.forward, c.up));
                REQUIRE(std::abs(dot(c.right, c.right) - 1) < 1.e-5f && std::abs(dot(c.right, c.forward)) < 1.e-5f);
            }
        }
        REQUIRE(off > 0 ? lost > 40 : lost == 0);
        directions += 144, thrown += lost;
        std::printf("orientation %+.5f from 1: up to 41w %u of 144 eyes thrown away, now 0\n", double(-off), lost);
    }
    REQUIRE(directions == 864 && thrown > 200);
    // Another camera is still another one.
    Camera other = eye;
    other.position.x += .001f;
    REQUIRE(!sameView(other, eye));
    for (const float turn : {.2f, .3f}) {
        const float a = turn*.0174532925f;
        other = eye;
        other.forward = {std::sin(a), 0, std::cos(a)};
        other.right = {std::cos(a), 0, -std::sin(a)};
        REQUIRE(sameView(other, eye) == (turn < .25f));
        other = eye;
        other.up = {std::sin(a), std::cos(a), 0};
        REQUIRE(sameView(other, eye) == (turn < .25f));
    }
    other = eye;
    other.up.x = std::nanf("");
    REQUIRE(!sameView(other, eye));
}

void drawnEase() {
    const auto at = [](int n) { return XrTime(1000000000ll + n*11111111ll); };  // 90 Hz
    const float deg = .0174532925f;
    World w;
    body::Reader reader;
    const auto level = reader.read(w.m);
    REQUIRE(level);
    // The AC of this reading, drawn `up` metres higher and pitched by `a` about a point 9.85 m up.
    const auto put = [&](float up, float a) {
        body::Reading r = *level;
        const Vec pivot = plus(level->ground.position, scale(level->ground.up, 9.85f));
        const float c = std::cos(a), s = std::sin(a);
        const auto turn = [&](Vec v) {
            const float f = dot(v, level->ground.forward), u = dot(v, level->ground.up), x = dot(v, level->ground.right);
            return plus(plus(scale(level->ground.right, x), scale(level->ground.up, u*c + f*s)),
                        scale(level->ground.forward, f*c - u*s));
        };
        const auto point = [&](Vec p) { return plus(plus(pivot, turn(minus(p, pivot))), {0, up, 0}); };
        for (Vec* p : {&r.root.position, &r.spine.position, &r.neck, &r.head, &r.left, &r.right}) *p = point(*p);
        for (Camera* k : {&r.root, &r.spine}) *k = {turn(k->right), turn(k->up), turn(k->forward), k->position};
        r.drawn = true;
        return r;
    };
    const auto eye = [&](body::DrawnEase& e, int n, float up, float a) {
        const auto r = put(up, a);
        const auto s = body::sample(r, at(n));
        REQUIRE(s);
        const auto out = e.apply(at(n), r, *s, 1);
        REQUIRE(out);
        const auto from = s->locate(at(n), 1), to = out->locate(at(n), 1);
        REQUIRE(from && to && to->usable());
        return std::pair{*from, *to};
    };
    const auto same = [](const std::pair<Camera, Camera>& p) {
        return nearly(p.first.position, p.second.position, 1.e-4f) && nearly(p.first.forward, p.second.forward, 1.e-4f);
    };
    // Whatever happens, the eye is never further from the drawn torso than this.
    const auto held = [](const std::pair<Camera, Camera>& p) {
        const Vec d = minus(p.second.position, p.first.position);
        return dot(d, d) <= (body::DrawnEase::kMost + 2.e-4f)*(body::DrawnEase::kMost + 2.e-4f);
    };
    body::DrawnEase e;
    REQUIRE(nearly(body::DrawnEase::turned(put(0, -22*deg)), -22*deg, 1.e-4f));
    REQUIRE(same(eye(e, 0, .344f, -22*deg)));  // the first frame is taken as it is
    // Aiming at 120 degrees a second while the ground drops at 5 m/s passes through untouched.
    int n = 1;
    float up = .344f, a = -22*deg;
    for (; n < 30; ++n) REQUIRE(same(eye(e, n, up -= .055f, a += 1.3f*deg)));
    // The end of the boost: 22 degrees gone in one frame. The view turns after it evenly.
    e.reset();
    auto last = eye(e, n, 0, -22*deg).second;
    unsigned frames = 0;
    for (int k = 1; k < 30; ++k) {
        const auto [from, to] = eye(e, n + k, 0, 0);
        REQUIRE(to.forward.y <= from.forward.y + 1.e-4f && to.forward.y >= last.forward.y - 1.e-4f);
        REQUIRE(dot(to.forward, last.forward) > std::cos(1.7f*deg) && held({from, to}));
        frames += !same({from, to});
        last = to;
    }
    REQUIRE(frames >= 11 && frames <= 15);  // about 0.15 s
    // The same with the way to the side that comes with it: the eye goes along at once, and nothing swings back.
    e.reset();
    auto still = eye(e, 60, 0, 0);
    for (int k = 1; k < 20; ++k) {
        auto r = put(0, 0);
        for (Vec* p : {&r.root.position, &r.spine.position, &r.neck, &r.head, &r.left, &r.right}) *p = plus(*p, scale(level->ground.forward, .44f));
        const auto s = body::sample(r, at(60 + k));
        REQUIRE(s);
        const auto out = e.apply(at(60 + k), r, *s, 1);
        REQUIRE(out && nearly(out->locate(at(60 + k), 1)->position, plus(still.first.position, scale(level->ground.forward, .44f)), 1.e-4f));
    }
    // A step in the ground: 0.47 m in one frame, gone again in five. The eye goes with it, but for the leash.
    e.reset();
    const float base = eye(e, 100, 0, 0).second.position.y;
    float most = 0;
    int k = 101;
    for (float h = .467f; h > .005f; h *= .6f, ++k) {
        const auto p = eye(e, k, h, 0);
        REQUIRE(held(p));
        most = std::max(most, p.second.position.y - base);
    }
    REQUIRE(nearly(most, .367f, 2.e-3f));
    for (int i = 1; i < 80; ++i) most = eye(e, k + i, 0, 0).second.position.y - base;
    REQUIRE(nearly(most, 0, 2.e-3f));
    // Mission 7920, 2026-12-23 06:35: 0.83 m high on a slope, the first step takes it back. In the drawn AC that is
    // 25 m/s at once. The eye goes down with it, 10 cm above at most, never overshoots and is there within 0.3 s.
    // Up to 42a it stayed 0.6 m above and took a second: the own chin hung in the middle of the view (BACKLOG 65).
    const float walk[] = {.83f, .50f, .30f, .18f, .11f, .06f, .04f, .02f, .01f, 0};
    e.reset();
    for (int i = 0; i < 10; ++i) REQUIRE(same(eye(e, 100 + i, walk[0], 0)));
    float height = walk[0], late = 0;
    for (int i = 0; i < 90; ++i) {
        const auto p = eye(e, 110 + i, walk[std::min(i, 9)], 0);
        const float y = p.second.position.y - base;
        REQUIRE(held(p) && y <= height + 1.e-4f && y > -1.e-3f);
        if (i >= 30) late = std::max(late, y);
        height = y;
    }
    REQUIRE(late < .01f);
    // More than a metre at once, up or down: 10 cm of it are caught up, the rest is the AC's own.
    for (const float to : {1.6f, -1.6f}) {
        e.reset();
        eye(e, 0, 0, 0);
        for (int i = 1; i < 120; ++i) {
            const auto p = eye(e, i, to, 0);
            REQUIRE(held(p) && (i < 32 || nearly(p.second.position.y - base, to, 6.e-3f)));
        }
    }
    // Another length of the leash, and the longest it ever was.
    for (const float most_ : {.05f, .20f}) {
        e.reset();
        float slip = 0;
        for (int i = 0; i < 60; ++i) {
            const auto r = put(i ? 0.f : .83f, 0);
            const auto s = body::sample(r, at(600 + i));
            REQUIRE(s);
            const auto out = e.apply(at(600 + i), r, *s, 1, most_);
            REQUIRE(out);
            slip = std::max(slip, out->locate(at(600 + i), 1)->position.y - s->locate(at(600 + i), 1)->position.y);
        }
        REQUIRE(slip <= most_ + 1.e-4f && slip > most_*.98f);  // the first frame already catches up a little
    }
    // Climbing at 8 m/s with the drawn AC 5 m/s slower (mission 2010): the drawn way is the calmer one and is kept.
    e.reset();
    for (int i = 0; i < 25; ++i) {
        auto r = put(-.28f - i*5/90.f, 0);
        for (Vec* p : {&r.root.position, &r.ground.position, &r.spine.position, &r.neck, &r.head, &r.left, &r.right}) p->y += i*8/90.f;
        const auto climbing = body::sample(r, at(400 + i));
        REQUIRE(climbing);
        const auto out = e.apply(at(400 + i), r, *climbing, 1);
        REQUIRE(out && nearly(out->locate(at(400 + i), 1)->position, climbing->locate(at(400 + i), 1)->position, 1.e-4f));
    }
    // Another AC or a pause: nothing is carried over.
    eye(e, 200, 0, -22*deg);
    REQUIRE(same(eye(e, 220, 0, 0)));
    e.reset();
    eye(e, 300, .4f, -22*deg);
    auto other = put(0, 0);
    other.generation = 9;
    const auto s = body::sample(other, at(301));
    REQUIRE(s && nearly(e.apply(at(301), other, *s, 1)->locate(at(301), 1)->position, s->locate(at(301), 1)->position));
}

void leash() {
    const auto at = [](int n) { return XrTime(1000000000ll + n*11111111ll); };  // 90 Hz
    body::Leash l;
    const Vec torso{10, 20, 30};
    REQUIRE(nearly(l.apply(at(0), torso, {10, 20.05f, 30}, .1f, false), {10, 20.05f, 30}, 1.e-5f));       // a little passes
    REQUIRE(nearly(l.apply(at(1), torso, {10, 20.3f, 29.6f}, .1f, false), {10, 20.06f, 29.92f}, 1.e-4f)); // much is brought back, the same way
    auto seen = l.take();
    REQUIRE(seen.frames == 2 && seen.held == 1 && nearly(seen.furthest, .1f, 1.e-5f) && seen.boost == 0);
    REQUIRE(nearly(seen.asked, .5f, 1.e-4f));  // the log shows what the leash had to hold
    REQUIRE(l.take().frames == 0);
    REQUIRE(nearly(l.apply(at(2), torso, {std::nanf(""), 0, 0}, .1f, false), torso, 1.e-6f) && l.take().frames == 0);
    REQUIRE(nearly(l.apply(at(3), torso, {10, 21, 30}, .1f, false, 2), {10, 20.2f, 30}, 1.e-4f));         // two units to the metre
    REQUIRE(l.take().furthest <= .1001f);
    REQUIRE(nearly(body::Leash::fault(.05f), .25f, 1.e-6f) && nearly(body::Leash::fault(.10f), .25f, 1.e-6f) && nearly(body::Leash::fault(.20f), .35f, 1.e-6f));
    // A boost: as long as the calming needs within a tenth of a second. After it, drawn in evenly, by half a centimetre in a frame at most.
    float y = 20.1f;
    l.reset();
    REQUIRE(nearly(l.apply(at(-10), torso, {10, 21, 30}, .1f, false).y, y, 1.e-4f));
    for (int i = -9; i < 5; ++i) {
        const float next = l.apply(at(i), torso, {10, 21, 30}, .1f, true).y;
        REQUIRE(next >= y - 1.e-5f && next - y < .0113f);
        y = next;
    }
    REQUIRE(nearly(y, 20.2f, 1.e-4f));
    int frames = 0;
    for (int i = 5; i < 60; ++i) {
        const float next = l.apply(at(i), torso, {10, 21, 30}, .1f, false).y;
        REQUIRE(next <= y + 1.e-5f && y - next < .0051f && next > 20.0999f);
        frames += next > 20.1001f;
        y = next;
        REQUIRE(nearly(l.apply(at(i), torso, {10, 21, 30}, .1f, false).y, y, 1.e-6f));  // the same frame written twice draws nothing in
    }
    REQUIRE(nearly(y, 20.1f, 1.e-4f) && frames >= 20 && frames <= 25);
    seen = l.take();
    REQUIRE(nearly(seen.boost, .2f, 1.e-4f) && nearly(seen.furthest, .1f, 1.e-4f));
    // A longer leash than the boost's own stays as it is. A pause starts again with the length that is wanted now.
    REQUIRE(nearly(l.apply(at(75), torso, {10, 21, 30}, .3f, true).y, 20.3f, 1.e-4f));
    // In the air only a fast AC, or a boost's own motion, has that shake.
    body::Thrust t;
    for (int i = 0; i < 90; ++i) (void)t.apply(at(i), {0, i*.2f, i*.05f}, body::Gait::boost);
    REQUIRE(!t.hurried(100000) && !t.hurried(100010) && t.hurried(120210) && t.hurried(20210) && t.hurried({}));
    for (int i = 90; i < 180; ++i) (void)t.apply(at(i), {0, 18, 4.5f + (i - 90)*.6f}, body::Gait::boost);
    REQUIRE(t.hurried(100000));
    REQUIRE(nearly(l.apply(at(90), torso, {10, 21, 30}, .1f, false).y, 20.1f, 1.e-4f));
    for (const auto& [text, cm] : {std::pair{L"5", 5.f}, {L"10", 10.f}, {L"20", 20.f}, {L"30", 30.f}, {L"0", 10.f}, {L"31", 10.f},
                                   {L"", 10.f}, {L"x", 10.f}, {L"5x", 10.f}, {L"100", 10.f}})
        REQUIRE(nearly(body::leash(text, (unsigned long)std::wcslen(text)), cm*.01f, 1.e-6f));
}

void identity() {
    World w;
    body::Reader reader;
    REQUIRE(reader.read(w.m));
    {
        const auto r = reader.read(w.m);
        REQUIRE(r && r->mission);
    }
    // Garage: the AC has the base controller class.
    w.m.set(w.pad, uint64_t(w.m.image + mem::rva::BaseCtlVtable));
    auto r = reader.read(w.m);
    REQUIRE(r && !r->mission && r->generation == 1);
    // A pad controller that belongs to another character does not count.
    w.m.set(w.pad, uint64_t(w.m.image + mem::rva::PadCtlVtable));
    w.m.set(w.pad + mem::off::Ctl_Owner, uint64_t(w.wcm));
    r = reader.read(w.m);
    REQUIRE(r && !r->mission);
    w.m.set(w.pad + mem::off::Ctl_Owner, uint64_t(w.player));
    // No controller at all, or one that cannot be read (loading).
    w.m.set(w.ctrl + mem::off::Ctrl_MoveCtrl, uint64_t(0));
    r = reader.read(w.m);
    REQUIRE(r && !r->mission);
    w.m.set(w.ctrl + mem::off::Ctrl_MoveCtrl, uint64_t(0x7000'0000'0000));
    r = reader.read(w.m);
    REQUIRE(r && !r->mission);
    w.m.set(w.ctrl + mem::off::Ctrl_MoveCtrl, uint64_t(w.pad));
    w.m.set(w.pad, uint64_t(w.m.image + mem::rva::BaseCtlVtable));
    r = reader.read(w.m);
    REQUIRE(r && !r->mission && r->generation == 1);
    // A different stock core rebuilds the rig. The joints are still read, not assumed.
    w.core(u"parts:/BD_M_1010.partsbnd");
    r = reader.read(w.m);
    REQUIRE(r && r->model == 1010 && r->generation == 2);
    // The skeleton was rebuilt at the same address: its name table moved.
    w.name(Spine1, "Spine1");
    r = reader.read(w.m);
    REQUIRE(r && r->generation == 3);
    // A core without a measured seat (another number, a later update) keeps the
    // cockpit: the common rule seats it on the same torso.
    for (const char16_t* text : {u"parts:/bd_m_9999.partsbnd", u"parts:/bd_m_1410.partsbnd",
                                 u"parts:/bd_m_9400.partsbnd"}) {
        w.core(text);
        r = reader.read(w.m);
        REQUIRE(r && !rig::stock(r->model) && !rig::place(r->model, r->bind));
        const auto fit = rig::seat(r->model, r->bind);
        const auto s = body::sample(*r, 5);
        REQUIRE(fit && s && s->model == r->model && s->lining().valid());
        const auto seat = s->locate(5, 1);
        REQUIRE(seat && nearly(seat->position, plus(r->spine.position, minus(fit->eye, fit->spine))));
        REQUIRE(std::abs(fit->eye.z + .20f) < 1.e-5f && fit->eye.y > 1 && fit->eye.y < fit->neck.y - .56f);
    }
    // Not a core path at all, two cores, no table.
    for (const char16_t* text : {u"parts:/am_m_8070.partsbnd", u"parts:/bd_m_80700.partsbnd",
                                 u"parts:/bd_m_8070.partsbnd.dcx", u"parts:/bd_m_807a.partsbnd",
                                 u"BD_M_8070", u""}) {
        w.core(text);
        REQUIRE(!reader.read(w.m) && std::string(reader.failure()) == "core-name");
    }
    w.core(u"parts:/bd_m_8070.partsbnd");
    REQUIRE(reader.read(w.m));
    w.part(3, u"parts:/bd_m_1010.partsbnd");
    REQUIRE(!reader.read(w.m) && std::string(reader.failure()) == "core-name");
    w.part(3, u"parts:/WP_A_9900.partsbnd");
    // The core may sit in any slot, and an empty or foreign slot is skipped.
    w.core(u"parts:/lg_m_3310.partsbnd");
    w.part(3, u"parts:/bd_m_8070.partsbnd");
    w.m.set(w.parts + body::off::Parts_First, uint64_t(0));
    w.m.set(w.entry[2], uint64_t(w.m.image));
    REQUIRE(reader.read(w.m));
    w.m.set(w.parts, uint64_t(w.m.image));
    REQUIRE(!reader.read(w.m) && std::string(reader.failure()) == "core-name");
}

template<class Break> void rejected(const char* expected, Break&& damage) {
    World w;
    body::Reader reader;
    damage(w);
    const auto r = reader.read(w.m);
    if (r || std::string(reader.failure()) != expected)
        throw std::runtime_error(std::string("expected ") + expected + ", got " + (r ? "a reading" : reader.failure()));
}
void refusals() {
    rejected("no-player", [](World& w) { w.m.set(w.wcm + mem::off::WCM_LocalPlayer, uint64_t(0)); });
    rejected("no-player", [](World& w) { w.m.set(w.player, uint64_t(w.m.image + 0x1234)); });
    rejected("no-chrctrl", [](World& w) { w.m.set(w.ctrl + mem::off::Ctrl_Owner, uint64_t(w.wcm)); });
    rejected("no-pose", [](World& w) { w.m.set(w.holder, uint64_t(w.m.image)); });
    rejected("pose-layout", [](World& w) { w.m.set(w.holder + body::off::Holder_Pose + 0x20, int32_t(kBones - 1)); });
    rejected("pose-layout", [](World& w) { w.m.set(w.holder + body::off::Holder_Pose + 0x10, int32_t(5000)); });
    rejected("skeleton-type", [](World& w) { w.m.set(w.skeleton, uint64_t(w.m.image)); });
    rejected("skeleton-count", [](World& w) { w.m.set(w.skeleton + body::off::Skel_Arrays + 0x18, int32_t(kBones + 1)); });
    rejected("parents-order", [](World& w) { w.m.set(w.parents + 2*Spine1, int16_t(NeckBone)); });
    rejected("joint-missing", [](World& w) { w.name(NeckBone, "Neck2"); });
    rejected("joint-duplicate", [](World& w) { w.name(Plate, "Spine1"); });
    rejected("core-name", [](World& w) { w.m.set(w.player + body::off::Chr_Parts, uint64_t(0)); });
    rejected("pose-torn", [](World& w) { w.putXform(w.model, Spine1, {{0, 8, 0}, {0, 0, 0, 0}}); });
    rejected("pose-torn", [](World& w) {
        const float bad[12] = {std::nanf(""), 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1};
        w.m.set(w.model + 48*HeadBone, bad);
    });
    rejected("matrix-shape", [](World& w) { w.matrix({1, 0, 0}, {0, 1, 0}, {0, 0, -1}, {}); });  // mirrored
    rejected("matrix-shape", [](World& w) { w.matrix({2, 0, 0}, {0, 2, 0}, {0, 0, 2}, {}); });   // scaled
    // The reference pose must describe a real core: a neck at the hips is refused.
    rejected("core-unsupported", [](World& w) {
        auto low = w.refModel[NeckBone];
        low.t.y -= 1.5f;
        w.putXform(w.reference, NeckBone, World::localOf(w.refModel[Spine1], low));
    });
}

void bridge() {
    const auto at = [](int frame) { return XrTime(1000000000ll + frame*11111111ll); };  // 90 Hz
    auto moving = [](float x) {
        body::Reading r;
        r.player = 0x1000;
        r.generation = 3;
        r.model = 8070;
        r.ground.position = r.root.position = {x, 0, 0};
        r.spine.position = {x, 8, 0};
        r.neck = {x, 9, 0};
        r.head = {x, 10, 0};
        r.left = {x - 1, 9, 0};
        r.right = {x + 1, 9, 0};
        return r;
    };
    // Nothing to bridge from.
    {
        body::Bridge b;
        REQUIRE(!b.miss(at(1)));
    }
    // One good reading: held as it is. Two: continued at the measured velocity (0.5 m per frame).
    {
        body::Bridge b;
        b.good(moving(10), at(0));
        auto held = b.miss(at(1));
        REQUIRE(held && nearly(held->spine.position.x, 10) && b.misses() == 1);
        b.good(moving(10.5f), at(1));
        REQUIRE(b.misses() == 0);
        b.good(moving(11), at(2));
        held = b.miss(at(3));
        REQUIRE(held && nearly(held->root.position.x, 11.5f, 1e-3f) && nearly(held->spine.position.x, 11.5f, 1e-3f));
        REQUIRE(nearly(held->left.x, 10.5f, 1e-3f) && nearly(held->right.x, 12.5f, 1e-3f) && nearly(held->head.y, 10));
        held = b.miss(at(4));
        REQUIRE(held && nearly(held->neck.x, 12, 1e-3f) && b.misses() == 2);
        // The orientation and the identity are the last measured ones.
        REQUIRE(held->player == 0x1000 && held->generation == 3 && held->model == 8070);
    }
    // Bounded in frames and in time, and a loss stays a loss until two new readings.
    {
        body::Bridge b;
        b.good(moving(0), at(0));
        b.good(moving(.5f), at(1));
        for (int i = 2; i < 2 + int(body::Bridge::kFrames); ++i) REQUIRE(b.miss(at(i)));
        REQUIRE(!b.miss(at(9)));
        REQUIRE(!b.miss(at(10)));
        b.good(moving(5), at(11));
        const auto held = b.miss(at(12));
        REQUIRE(held && nearly(held->spine.position.x, 5));  // no velocity from before the loss
        body::Bridge late;
        late.good(moving(0), at(0));
        late.good(moving(.5f), at(1));
        REQUIRE(!late.miss(at(1) + body::Bridge::kAge + 1));
        body::Bridge back;
        back.good(moving(0), at(5));
        REQUIRE(!back.miss(at(5)) && !back.miss(at(4)));
    }
    // A jump between the two readings (respawn, teleport) is never extrapolated.
    {
        body::Bridge b;
        b.good(moving(0), at(0));
        b.good(moving(900), at(1));
        const auto held = b.miss(at(2));
        REQUIRE(held && nearly(held->spine.position.x, 900));
    }
    // Another AC, or the same one rebuilt: no velocity across the change.
    {
        body::Bridge b;
        b.good(moving(0), at(0));
        auto other = moving(.5f);
        other.generation = 4;
        b.good(other, at(1));
        auto held = b.miss(at(2));
        REQUIRE(held && nearly(held->spine.position.x, .5f) && held->generation == 4);
        b.reset();
        REQUIRE(!b.miss(at(3)));
    }
}

void bob() {
    const Camera root{};  // right +X, up +Y, forward +Z at the origin
    const auto ms = [](int n) { return XrTime(1000000000ll + n*11111111ll); };  // 90 Hz
    // Standing still, and moving steadily with a fixed offset: nothing changes.
    {
        body::BobSoftener s;
        for (int i = 0; i < 200; ++i) {
            Camera moving = root;
            moving.position = {i*.3f, 0, i*.5f};
            const Vec seat = plus(moving.position, {0, 7.2f, .3f});
            REQUIRE(nearly(s.apply(ms(i), moving, seat, 1), seat, 1.e-5f));
        }
    }
    // Turning on the spot: the offset is constant in the AC's own frame.
    {
        body::BobSoftener s;
        for (int i = 0; i < 200; ++i) {
            const float a = i*.05f;
            const Camera turned{{std::cos(a), 0, -std::sin(a)}, {0, 1, 0}, {std::sin(a), 0, std::cos(a)}, {5, 0, 5}};
            const Vec seat = plus(turned.position, plus(scale(turned.up, 7.2f), scale(turned.forward, .3f)));
            REQUIRE(nearly(s.apply(ms(i), turned, seat, 1), seat, 2.e-5f));
        }
    }
    // A 2 Hz walking bob of +-0.10 m keeps roughly half its size.
    {
        body::BobSoftener s;
        float low = 1.e9f, high = -1.e9f;
        for (int i = 0; i < 900; ++i) {
            const float t = i/90.f;
            const Vec seat{0, 7.2f + .10f*std::sin(6.2831853f*2*t), .3f};
            const Vec out = s.apply(ms(i), root, seat, 1);
            REQUIRE(std::abs(out.x) < 1.e-6f && std::abs(out.z - .3f) < 1.e-6f);
            REQUIRE(std::abs(out.y - seat.y) <= .12f + 1.e-5f);
            if (i > 450) { low = std::min(low, out.y); high = std::max(high, out.y); }
        }
        const float kept = (high - low)/.20f;
        REQUIRE(kept > .45f && kept < .65f);
    }
    // A slow lean is followed in full once it settles, and never by more than the limit.
    {
        body::BobSoftener s;
        Vec out{};
        for (int i = 0; i < 600; ++i) {
            const Vec seat{0, 7.2f, i < 10 ? .3f : .8f};
            out = s.apply(ms(i), root, seat, 1);
            REQUIRE(std::abs(out.z - seat.z) <= .12f + 1.e-5f);
        }
        REQUIRE(nearly(out, {0, 7.2f, .8f}, 1.e-3f));
    }
    // Another model, time gap, repeated time, another rig.
    {
        body::BobSoftener s;
        const Vec a{0, 7.2f, .3f}, jump{0, 19.0f, .3f}, b{0, 7.3f, .3f};
        REQUIRE(nearly(s.apply(ms(0), root, a, 1), a));
        REQUIRE(nearly(s.apply(ms(1), root, jump, 1), jump));          // more than ten metres: not a movement
        REQUIRE(nearly(s.apply(ms(2), root, jump, 1), jump));
        const Vec first = s.apply(ms(3), root, plus(jump, {0, .1f, 0}), 1);
        REQUIRE(first.y < jump.y + .1f - .04f);                      // softened
        REQUIRE(nearly(s.apply(ms(3), root, plus(jump, {0, .1f, 0}), 1), first, 1.e-6f));  // same request again
        REQUIRE(nearly(s.apply(ms(40), root, b, 1), b));              // gap
        REQUIRE(nearly(s.apply(ms(41), root, a, 2), a));              // other skeleton
        REQUIRE(nearly(s.apply(ms(40), root, b, 2), b));              // time went back
        Camera broken = root;
        broken.right = {2, 0, 0};
        REQUIRE(nearly(s.apply(ms(42), broken, a, 2), a));
    }
    // Take-off and landing (measured 2026-12-22: the seat sinks 1.9 to 2.7 m in 0.2 to 0.3 s and springs
    // up 2.5 m within two frames). The softening stays bounded and continuous: it never lets go for a
    // frame, and never makes the eye faster than the seat.
    {
        const auto seatAt = [](int i) {
            float y = 9.9f;
            if (i >= 90 && i < 112) y -= 1.9f*(.5f - .5f*std::cos(3.1415927f*float(i - 90)/22));  // landing
            else if (i >= 112 && i < 200) y = 8.f + 1.9f*float(i - 112)/88;                         // rising again
            else if (i >= 300 && i < 327) y -= 2.7f*float(i - 300)/27;                              // crouch
            else if (i >= 327 && i < 330) y = 7.2f + 2.7f*float(i - 327)/3;                         // take-off
            return Vec{0, y, .3f};
        };
        body::BobSoftener s;
        float cutBefore = 0, seatFast = 0, eyeFast = 0, largestCutStep = 0;
        Vec eyeBefore = seatAt(0);
        for (int i = 0; i < 500; ++i) {
            const Vec seat = seatAt(i), eye = s.apply(ms(i), root, seat, 1);
            const float cut = eye.y - seat.y;
            REQUIRE(std::abs(cut) <= .12f + 1.e-5f);
            if (i) {
                seatFast = std::max(seatFast, std::abs(seat.y - seatAt(i - 1).y));
                eyeFast = std::max(eyeFast, std::abs(eye.y - eyeBefore.y));
                if (i < 300) largestCutStep = std::max(largestCutStep, std::abs(cut - cutBefore));  // the landing
            }
            cutBefore = cut;
            eyeBefore = eye;
        }
        REQUIRE(eyeFast <= seatFast + 1.e-4f);
        REQUIRE(largestCutStep < .05f);
    }
    // The limit is approached without a corner: a growing motion never makes the cut
    // exceed the limit, and the cut keeps growing smoothly (no sudden stop of its growth).
    {
        float before = 0, largestStep = 0;
        for (int k = 1; k <= 60; ++k) {
            body::BobSoftener s;
            const Vec a{0, 7.2f, .3f}, b{0, 7.2f + k*.01f, .3f};
            (void)s.apply(ms(0), root, a, 1);
            const float cut = b.y - s.apply(ms(1), root, b, 1).y;
            REQUIRE(cut > before && cut < .12f);
            largestStep = std::max(largestStep, cut - before);
            before = cut;
        }
        REQUIRE(before > .11f && largestStep < .0051f);
    }
    // The game snaps the model matrix round by 75 degrees in one frame (measured) while
    // the seat itself hardly moves in the world. The softened eye must not jump with it.
    {
        body::BobSoftener s;
        const auto turned = [](float a) {
            return Camera{{std::cos(a), 0, -std::sin(a)}, {0, 1, 0}, {std::sin(a), 0, std::cos(a)}, {5, 0, 5}};
        };
        Vec seat{5, 7.2f, 5.3f}, out{};
        for (int i = 0; i < 90; ++i) out = s.apply(ms(i), turned(0), seat, 1);
        // a bob in progress: 6 cm sideways and 8 cm down over four frames
        for (int i = 90; i < 94; ++i) {
            seat = plus(seat, {.015f, -.02f, 0});
            out = s.apply(ms(i), turned(0), seat, 1);
        }
        const Vec offset = minus(out, seat);
        REQUIRE(std::sqrt(dot(offset, offset)) > .03f);
        const Vec after = s.apply(ms(94), turned(1.309f), seat, 1);  // same seat, root snapped
        REQUIRE(nearly(minus(after, seat), offset, .006f));
        // and it settles on the seat again
        for (int i = 95; i < 400; ++i) out = s.apply(ms(i), turned(1.309f), seat, 1);
        REQUIRE(nearly(out, seat, 1.e-3f));
    }
}

// The shake of a boost goes, the movements stay (docs/body_camera.md).
void anew() {
    body::Reading a;
    a.ground = a.root = Camera{{1,0,0},{0,1,0},{0,0,1},{}};
    auto b = a;
    REQUIRE(!body::placedAnew(a, b));
    b.ground.position = {0, 0, 1.1f};           // 82 m/s at 75 Hz
    REQUIRE(!body::placedAnew(a, b) && body::placedAnew(a, b, .5f));
    b.ground.position = {0, 1.28f, 0};          // the nearest two shots in the files
    REQUIRE(!body::placedAnew(a, b, Limits{}.unitsPerMetre, 1/45.f) && body::placedAnew(a, b, Limits{}.unitsPerMetre, 1/90.f));   // the AC's own way in a slow frame
    REQUIRE(body::placedAnew(a, b));
    const auto turned = [&](float degrees, bool roll) {
        auto c = a;
        const float s = std::sin(degrees/57.29578f), k = std::cos(degrees/57.29578f);
        if (roll) c.root.right = {k, s, 0}, c.root.up = {-s, k, 0};
        else c.root.right = {k, 0, -s}, c.root.forward = {s, 0, k};
        return body::placedAnew(a, c);
    };
    REQUIRE(!turned(15, false) && turned(25, false) && turned(-90, false) && turned(180, false) && !turned(15, true) && turned(25, true));
    b.ground.position = {NAN, 0, 0};
    REQUIRE(body::placedAnew(a, b));
}
void boostCalm() {
    using body::Gait;
    using body::gait;
    const Camera root{};
    const auto ms = [](int n) { return XrTime(1000000000ll + n*11111111ll); };  // 90 Hz
    REQUIRE(gait({}) == Gait::unknown && gait(-1) == Gait::unknown && gait(0) == Gait::unknown && gait(10) == Gait::unknown);
    REQUIRE(gait(20112) == Gait::legs && gait(24010) == Gait::legs);
    for (int m : {20200, 20213, 22700, 22801, 25000, 25210, 26800, 120112, 120213, 100010}) REQUIRE(gait(m) == Gait::boost);
    for (int m : {4200, 10103, 110102, 81310, 230000}) REQUIRE(gait(m) == Gait::struck);
    REQUIRE(gait(30000) == Gait::unknown);  // a weapon
    for (int m : {10000, 10001, 10010, 10104, 10131}) REQUIRE(body::felled(m));
    for (int m : {-1, 0, 4200, 9999, 10200, 20200, 25200, 110102}) REQUIRE(!body::felled(m));  // 25200, 4200: it gets up
    REQUIRE(!body::felled({}));
    // The motion tells; without one the speed does. A jump of the place is no speed.
    {
        body::Thrust fast, slow, walk, hit;
        bool f = false, s = false, w = false, h = false;
        for (int i = 0; i < 90; ++i) {
            f = fast.apply(ms(i), {i*44.f/90, 0, 0}, Gait::unknown);
            s = slow.apply(ms(i), {i*22.f/90, 0, 0}, Gait::unknown);
            w = walk.apply(ms(i), {i*44.f/90, 0, 0}, Gait::legs);
            h = hit.apply(ms(i), {i*70.f/90, 0, 0}, Gait::struck);
        }
        REQUIRE(f && !s && !w && !h);
        REQUIRE(slow.apply(ms(90), {500, 0, 0}, Gait::unknown) == false);
        REQUIRE(slow.apply(ms(91), {500, 0, 0}, Gait::boost));
        body::Thrust falling;  // straight down is not boosting
        for (int i = 0; i < 90; ++i) f = falling.apply(ms(i), {0, -i*60.f/90, 0}, Gait::unknown);
        REQUIRE(!f);
    }
    const auto swing = [&](float size, float hertz, bool boosting) {
        body::BobSoftener s;
        float low = 1.e9f, high = -1.e9f;
        for (int i = 0; i < 900; ++i) {
            const float y = 7.2f + size*std::sin(6.2831853f*hertz*i/90);
            const Vec out = s.apply(ms(i), root, {0, y, .3f}, 1, 1.f, {}, boosting);
            REQUIRE(std::abs(out.y - y) <= .20f + 1.e-5f);
            if (i > 450) { low = std::min(low, out.y); high = std::max(high, out.y); }
        }
        return (high - low)/2;
    };
    // As measured: 7 cm every 2 s in a boost, 17 cm every 0.7 s in an assault boost. The fine tremble too.
    REQUIRE(swing(.07f, .5f, true) < .015f);
    REQUIRE(swing(.17f, 1.4f, true) < .035f);
    REQUIRE(swing(.02f, 6.f, true) < .002f);
    // Walking keeps today's strength.
    REQUIRE(swing(.10f, 2.f, false) > .045f && swing(.10f, 2.f, false) < .065f);
    // Up and down only: a lean into a turn is softened no more than before.
    {
        body::BobSoftener a, b;
        for (int i = 0; i < 400; ++i) {
            const Vec seat{.3f*std::sin(i*.05f), 7.2f, .3f + .1f*std::sin(i*.03f)};
            const Vec x = a.apply(ms(i), root, seat, 1), y = b.apply(ms(i), root, seat, 1, 1.f, {}, true);
            REQUIRE(nearly(x, y, 1.e-6f));
        }
    }
    // Boosting starts, a landing of 1.9 m comes in the middle of it, the AC walks on: the eye never jumps,
    // and the landing is all there.
    {
        const auto seatAt = [](int i) {
            float y = 7.2f + .15f*std::sin(i*.1f);
            if (i >= 400 && i < 422) y -= 1.9f*(.5f - .5f*std::cos(3.1415927f*float(i - 400)/22));
            else if (i >= 422 && i < 510) y -= 1.9f*(1 - float(i - 422)/88);
            return y;
        };
        body::BobSoftener s;
        float before = 0, largest = 0, lowest = 1.e9f, was[2]{}, went[2]{}, jolt[2]{};  // [0] the seat, [1] the eye
        for (int i = 0; i < 900; ++i) {
            const float y = seatAt(i), eye = s.apply(ms(i), root, {0, y, .3f}, 1, 1.f, {}, i >= 100 && i < 700).y;
            REQUIRE(std::abs(eye - y) <= .20f + 1.e-5f);
            if (i) largest = std::max(largest, std::abs((eye - y) - before));
            before = eye - y;
            lowest = std::min(lowest, eye);
            for (int k = 0; k < 2; ++k) {
                const float at = k ? eye : y, step = i ? at - was[k] : 0;
                if (i > 1) jolt[k] = std::max(jolt[k], std::abs(step - went[k]));
                was[k] = at;
                went[k] = step;
            }
        }
        REQUIRE(largest < .035f);
        REQUIRE(jolt[1] < 1.15f*jolt[0]);  // no harder start than the AC's own
        REQUIRE(lowest < 5.5f);
    }
    // The nodding: 1 degree every 2 s goes, a pitch of 20 degrees at the start of an assault boost passes.
    {
        const auto nodded = [](float a) {
            return Camera{{1, 0, 0}, {0, std::cos(a), -std::sin(a)}, {0, std::sin(a), std::cos(a)}, {}};
        };
        body::NodCalm n;
        const float deg = .01745329252f;
        float worst = 0, off = 0;
        for (int i = 0; i < 900; ++i) {
            const float a = deg*std::sin(6.2831853f*.5f*i/90);
            off = n.apply(ms(i), root, nodded(a), 1, true);
            if (i > 450) worst = std::max(worst, std::abs(a - off));
        }
        REQUIRE(worst < .25f*deg);
        for (int i = 900; i < 1100; ++i) {
            const float now = n.apply(ms(i), root, nodded(-20*deg*std::min(1.f, float(i - 900)/20)), 1, true);
            REQUIRE(std::abs(now) <= 2*deg + 1.e-6f && std::abs(now - off) < .5f*deg);
            off = now;
        }
        REQUIRE(n.apply(ms(1100), root, nodded(3*deg), 2, true) == 0);  // another skeleton
        float still = 0;
        for (int i = 0; i < 300; ++i) still = std::max(still, std::abs(n.apply(ms(1101 + i), root, nodded(deg*std::sin(i*.1f)), 2, false)));
        REQUIRE(still == 0);
    }
}

void aimFollow() {
    using body::AimFollow;
    const float deg = .01745329252f;
    const AimFollow::Config c{};
    // The soft stop: the aim itself up to 35 degrees, then rounding off to 45.
    {
        REQUIRE(AimFollow::soft(0, c.limit, c.knee) == 0);
        for (float a = -35; a <= 35; a += 2.5f)
            REQUIRE(nearly(AimFollow::soft(a*deg, c.limit, c.knee), a*deg, 1.e-6f));
        float before = AimFollow::soft(-89*deg, c.limit, c.knee);
        REQUIRE(before > -45*deg - 1.e-6f && before < -44.9f*deg);
        for (float a = -88.5f; a <= 89; a += .5f) {
            const float now = AimFollow::soft(a*deg, c.limit, c.knee);
            REQUIRE(now > before - 1.e-7f && std::abs(now) <= 45*deg + 1.e-6f);
            REQUIRE(now - before <= .5f*deg + 1.e-6f);             // never faster than the aim
            REQUIRE(nearly(AimFollow::soft(-a*deg, c.limit, c.knee), -now, 1.e-6f));
            before = now;
        }
        // The stock camera's own limits (+69 and -81 degrees) both end at the stop.
        REQUIRE(AimFollow::soft(69*deg, c.limit, c.knee) > 44.9f*deg);
        REQUIRE(AimFollow::soft(-81*deg, c.limit, c.knee) < -44.9f*deg);
        REQUIRE(nearly(AimFollow::soft(45*deg, c.limit, c.knee), 42.616f*deg, 2.e-4f));
        // A hard stop when no knee is asked for, nothing for bad input.
        REQUIRE(nearly(AimFollow::soft(60*deg, c.limit, 0), 45*deg, 1.e-6f));
        REQUIRE(AimFollow::soft(std::nanf(""), c.limit, c.knee) == 0 && AimFollow::soft(1, 0, c.knee) == 0);
    }
    // A camera that looks `pitch` up at heading `yaw` (to the right of +Z), like the game's.
    const auto camera = [](float yaw, float pitch) {
        const Vec right{std::cos(yaw), 0, -std::sin(yaw)};
        const Vec level{std::sin(yaw), 0, std::cos(yaw)};
        const Vec forward = plus(scale(level, std::cos(pitch)), {0, std::sin(pitch), 0});
        return Camera{right, cross(forward, right), forward, {3, 12, -9}};
    };
    const Camera root{}, torso{};  // both face +Z
    REQUIRE(camera(.4f, -.9f).usable() && camera(2.f, 1.2f).usable());
    {
        REQUIRE(nearly(AimFollow::wanted(camera(0, 0), root, torso), 0, 1.e-6f));
        REQUIRE(nearly(AimFollow::wanted(camera(0, 30*deg), root, torso), 30*deg, 1.e-5f));
        REQUIRE(nearly(AimFollow::wanted(camera(0, -20*deg), root, torso), -20*deg, 1.e-5f));
        REQUIRE(AimFollow::wanted(camera(0, 69*deg), root, torso) > 44.9f*deg);
        REQUIRE(AimFollow::wanted(camera(0, -81*deg), root, torso) < -44.9f*deg);
        // Anywhere inside 30 degrees of the torso's heading: in full.
        REQUIRE(nearly(AimFollow::wanted(camera(29*deg, 30*deg), root, torso), 30*deg, 1.e-5f));
        REQUIRE(nearly(AimFollow::wanted(camera(-29*deg, -81*deg), root, torso),
                       AimFollow::wanted(camera(0, -81*deg), root, torso), 1.e-5f));
        // Fading out to the side, nothing from 75 degrees on and behind.
        const float half = AimFollow::wanted(camera(52*deg, 30*deg), root, torso);
        REQUIRE(half > 5*deg && half < 25*deg);
        float before = 30*deg;
        for (float yaw = 30; yaw <= 180; yaw += 1) {
            const float now = AimFollow::wanted(camera(yaw*deg, 30*deg), root, torso);
            REQUIRE(now <= before + 1.e-6f && now >= 0 && before - now < 1.5f*deg);
            before = now;
        }
        REQUIRE(AimFollow::wanted(camera(75*deg, 60*deg), root, torso) < 1.e-4f);
        REQUIRE(AimFollow::wanted(camera(80*deg, 60*deg), root, torso) == 0);
        REQUIRE(AimFollow::wanted(camera(-120*deg, -60*deg), root, torso) == 0);
        // The AC turned and standing elsewhere: only the heading against the torso counts.
        const Camera turned{{0, 0, -1}, {0, 1, 0}, {1, 0, 0}, {120, 35, -48}};  // faces +X
        REQUIRE(nearly(AimFollow::wanted(camera(90*deg, 40*deg), turned, turned),
                       AimFollow::wanted(camera(0, 40*deg), root, torso), 1.e-5f));
        REQUIRE(AimFollow::wanted(camera(0, 40*deg), turned, turned) == 0);
        // The torso's own lean does not change what is taken from the aim.
        Camera leaning = torso;
        leaning.forward = {0, -std::sin(.3f), std::cos(.3f)};
        leaning.up = {0, std::cos(.3f), std::sin(.3f)};
        REQUIRE(leaning.usable());
        REQUIRE(nearly(AimFollow::wanted(camera(0, 30*deg), root, leaning), 30*deg, 1.e-5f));
        // Bad input: nothing.
        Camera broken = camera(0, .5f);
        broken.forward = {0, 0, 2};
        REQUIRE(AimFollow::wanted(broken, root, torso) == 0);
        REQUIRE(AimFollow::wanted(camera(0, .5f), broken, torso) == 0);
    }
    const auto ms = [](int n) { return XrTime(1000000000ll + n*11111111ll); };  // 90 Hz
    // In time: the first frame takes the aim at once, a step is eased without overshoot,
    // the added pitch never turns faster than `rate`, and it ends on the target.
    {
        AimFollow f;
        REQUIRE(f.current() == 0);
        REQUIRE(nearly(f.apply(ms(0), camera(0, 20*deg), root, torso, 1), 20*deg, 1.e-5f));
        float before = f.current(), fastest = 0;
        for (int i = 1; i < 200; ++i) {
            const float now = f.apply(ms(i), camera(0, -81*deg), root, torso, 1);
            REQUIRE(now <= before + 1.e-7f && now > -45*deg - 1.e-6f);
            fastest = std::max(fastest, (before - now)*90);
            before = now;
        }
        REQUIRE(fastest <= c.rate*1.001f && fastest > 60*deg);
        REQUIRE(nearly(before, AimFollow::wanted(camera(0, -81*deg), root, torso), 1.e-4f));
        // The same time again (a repeated write of one request) changes nothing.
        REQUIRE(nearly(f.apply(ms(199), camera(0, 60*deg), root, torso, 1), before, 1.e-7f));
        // A one-frame camera shake of 3 degrees moves the seat by a small part of it.
        const float rest = f.apply(ms(200), camera(0, -81*deg), root, torso, 1);
        AimFollow level;
        (void)level.apply(ms(0), camera(0, 10*deg), root, torso, 1);
        const float shaken = level.apply(ms(1), camera(0, 13*deg), root, torso, 1);
        REQUIRE(shaken - 10*deg > 0 && shaken - 10*deg < .4f*deg);
        // A pause, another skeleton, time going back: start from the aim again.
        REQUIRE(nearly(f.apply(ms(260), camera(0, 15*deg), root, torso, 1), 15*deg, 1.e-5f));
        REQUIRE(nearly(f.apply(ms(261), camera(0, -15*deg), root, torso, 2), -15*deg, 1.e-5f));
        REQUIRE(nearly(f.apply(ms(250), camera(0, 5*deg), root, torso, 2), 5*deg, 1.e-5f));
        (void)rest;
        f.reset();
        REQUIRE(f.current() == 0);
    }
    // The torso's own pitch counts towards the follow (the game pitches it while firing).
    {
        const auto leant = [&](float pitch) {
            Camera t = torso;
            t.forward = {0, std::sin(pitch), std::cos(pitch)};
            t.up = {0, std::cos(pitch), -std::sin(pitch)};
            REQUIRE(t.usable() && nearly(AimFollow::own(root, t), pitch, 1.e-5f));
            return t;
        };
        const auto added = [&](float aim, float own) {
            AimFollow f;
            return f.apply(ms(0), camera(0, aim*deg), root, leant(own*deg), 1)/deg;
        };
        const float stop = AimFollow::soft(69*deg, c.limit, c.knee)/deg;
        REQUIRE(nearly(added(69, 28), stop - 28, 1.e-2f));     // measured at the upper limit
        REQUIRE(added(-81, -40) < -4.5f && added(-81, -40) > -5.01f);  // and at the lower one
        REQUIRE(nearly(added(20, 8), 12, 1.e-2f));
        REQUIRE(added(10, 28) == 0 && added(-10, -40) == 0);   // already further: left alone
        REQUIRE(added(0, 25) == 0 && added(0, -25) == 0);      // level aim: the lean stays in full
        REQUIRE(nearly(added(30, -20), 30, 1.e-2f));           // leaning the other way: as without
        REQUIRE(nearly(added(-30, 20), -30, 1.e-2f));
        // No step anywhere as the torso pitches through, and the total never exceeds the
        // stop unless the torso itself does.
        for (float aim : {69.f, 25.f, -25.f, -81.f}) {
            float before = added(aim, -60) - 60;
            for (float own = -59.5f; own <= 60; own += .5f) {
                const float total = own + added(aim, own);
                REQUIRE(total >= before - 1.e-2f && total - before <= .52f);
                REQUIRE(std::abs(total) <= std::max(45.f, std::abs(own)) + 1.e-2f);
                before = total;
            }
        }
        // The game lets go of its pitch: the torso drops from 28 degrees to 0 in 0.3 s
        // while the aim stays up. The view does not move.
        AimFollow f;
        for (int i = 0; i < 90; ++i) {
            const float own = i < 30 ? 28.f : std::max(0.f, 28 - (i - 30)*28/27.f);
            const float total = own + f.apply(ms(i), camera(0, 69*deg), root, leant(own*deg), 1)/deg;
            REQUIRE(nearly(total, stop, 2.e-2f));
        }
    }
    // Switched off while looking up at the stop: the added pitch goes back to exactly nothing,
    // never faster than `rate`, and on again it returns to the aim in the same way.
    {
        AimFollow f;
        float before = f.apply(ms(0), camera(0, 69*deg), root, torso, 1);
        REQUIRE(before > 44*deg);
        int frames = 0;
        for (int i = 1; i <= 90; ++i) {
            const float now = f.apply(ms(i), camera(0, 69*deg), root, torso, 1, {}, false);
            REQUIRE(now <= before && before - now <= c.rate/90*1.001f);
            if (now > 0) frames = i;
            before = now;
        }
        REQUIRE(before == 0 && frames > 60 && frames < 70);  // .15 s at `rate`, then .58 s of easing
        for (int i = 91; i <= 200; ++i) {
            const float now = f.apply(ms(i), camera(0, 69*deg), root, torso, 1);
            REQUIRE(now >= before && now - before <= c.rate/90*1.001f);
            before = now;
        }
        REQUIRE(before > 44*deg);
        AimFollow never;
        REQUIRE(never.apply(ms(0), camera(0, 69*deg), root, torso, 1, {}, false) == 0);
    }
    // Following a steady sweep of the stock camera (60 degrees a second): behind by
    // about rate*tau, and standing at the stop while the camera goes on to its own limit.
    {
        AimFollow f;
        float aim = 0, seat = 0, behind = 0;
        for (int i = 0; i < 300; ++i) {
            aim = std::min(69.f, i*60/90.f);
            seat = f.apply(ms(i), camera(0, aim*deg), root, torso, 1)/deg;
            if (aim > 10 && aim < 30) behind = std::max(behind, aim - seat);
            REQUIRE(seat <= aim + 1.e-3f && seat <= 45.001f);
        }
        REQUIRE(behind > 4 && behind < 7.5f);
        REQUIRE(aim == 69 && seat > 44.9f);
    }
    // Pitching the seat sample: the eye stays, the basis tilts, the lining rides along.
    {
        World w;
        body::Reader reader;
        const auto r = reader.read(w.m);
        REQUIRE(r);
        const auto s = body::sample(*r, 77);
        REQUIRE(s);
        const auto level = s->locate(77, 1);
        REQUIRE(level);
        const auto same = body::pitched(*s, 0);
        REQUIRE(same && nearly(same->torso.position, s->torso.position, 0) &&
                nearly(same->torso.forward, s->torso.forward, 0));
        for (float a : {30.f, 45.f, -45.f, -12.5f}) {
            const auto p = body::pitched(*s, a*deg, 1);
            REQUIRE(p && p->time == s->time && p->model == s->model);
            const auto seat = p->locate(77, 1);
            REQUIRE(seat && seat->usable());
            REQUIRE(nearly(seat->position, level->position, 2.e-5f));
            REQUIRE(nearly(seat->right, level->right, 1.e-6f));
            REQUIRE(nearly(std::asin(seat->forward.y), a*deg, 1.e-5f));
            REQUIRE(nearly(dot(seat->forward, level->forward), std::cos(a*deg), 1.e-5f));
            // Spine1 swings about the eye: below and behind the eye when looking up.
            const float arm = std::sqrt(dot(minus(level->position, s->torso.position),
                                            minus(level->position, s->torso.position)));
            REQUIRE(nearly(std::sqrt(dot(minus(seat->position, p->torso.position),
                                         minus(seat->position, p->torso.position))), arm, 2.e-5f));
            // The lining is kept in the axes of the AC's torso: the same numbers, and how far the seat leans against them.
            const auto before = s->lining(), after = p->lining();
            REQUIRE(nearly(after.neck, before.neck, 0) && nearly(after.port, before.port, 0) &&
                    nearly(after.starboard, before.starboard, 0));
            // A world correction (the softened bob) along the seat's own up is up and backwards for the torso.
            const Vec lift = scale(seat->up, .05f);
            REQUIRE(nearly(p->lining(lift, 1).neck,
                           minus(before.neck, {0, .05f*std::cos(a*deg), -.05f*std::sin(a*deg)}), 1.e-5f));
            REQUIRE(nearly(after.tilt, a*deg, 1.e-6f) && before.tilt == 0);
        }
        REQUIRE(!body::pitched(*s, std::nanf("")));
        // Twice 20 degrees is 40 degrees about the same eye.
        const auto once = body::pitched(*s, 20*deg, 1);
        REQUIRE(once);
        const auto twice = body::pitched(*once, 20*deg, 1), direct = body::pitched(*s, 40*deg, 1);
        REQUIRE(twice && direct && nearly(twice->torso.position, direct->torso.position, 3.e-5f) &&
                nearly(twice->torso.forward, direct->torso.forward, 1.e-5f));
    }
}
// The own head goes with the seat: written into the bone Neck, seen again by the next reading, taken out of it there.
void headFollows() {
    World w;
    body::Reader reader;
    headfollow::Link link;
    const float deg = .0174532925f;
    Xform bent[kBones];
    w.bend(body::mul(axisAngle({0, 1, 0}, 25*deg), axisAngle({1, 0, 0}, -10*deg)), bent);
    const Vec origin{120, 35, -48};
    w.matrix({0, 0, 1}, {0, 1, 0}, {-1, 0, 0}, origin);
    unsigned synced = 0;
    auto sync = [&](uintptr_t p) { REQUIRE(p == w.holder + body::off::Holder_Pose); ++synced; };
    auto pose = [&] {   // the game's animation of a frame: the model pose is made from the local one later
        w.pose(bent);
        for (unsigned i = 0; i < kBones; ++i) w.m.set(w.flags + 4*i, uint32_t(body::kModelDirty));
    };
    int64_t now = 5'000'000'000;
    pose();
    const auto was = reader.read(w.m);
    REQUIRE(was && was->skeleton.holder == w.holder && was->skeleton.neck == NeckBone && was->skeleton.bones == kBones);
    REQUIRE(nearly(cross(was->bone.x, was->bone.y), was->bone.z));
    const auto plain = body::sample(*was, 1)->locate(1, 1);
    REQUIRE(plain);
    // The seat: 9 cm higher, 3 cm back, 30 degrees up about the eye.
    const float s = std::sin(30*deg), c = std::cos(30*deg);
    const Camera seat{plain->right, minus(scale(plain->up, c), scale(plain->forward, s)), plus(scale(plain->forward, c), scale(plain->up, s)),
                      plus(plain->position, minus(scale(plain->up, .09f), scale(plain->forward, .03f)))};
    auto in = [](const Camera& a, Vec p) { const Vec d = minus(p, a.position); return Vec{dot(d, a.right), dot(d, a.up), dot(d, a.forward)}; };
    const auto turn = headfollow::correction(was->bone, was->spine.position, *plain, seat);
    REQUIRE(turn);
    link.put({was->skeleton, now, *turn});
    link.update(w.m, w.holder, now += 11'000'000, sync);
    REQUIRE(link.written == 1 && w.m.writes == 1 && synced == 1 && link.look().holder == w.holder);
    auto there = [&](const char* where) {
        auto r = reader.read(w.m);
        if (!r) throw std::runtime_error(where);
        // The head stands against the seat as it stood against the torso. Nothing else moved.
        REQUIRE(nearly(in(seat, r->neck), in(*plain, was->neck), 2.e-4f) && nearly(in(seat, r->head), in(*plain, was->head), 2.e-4f));
        REQUIRE(nearly(r->left, was->left, 2.e-4f) && nearly(r->right, was->right, 2.e-4f) && nearly(r->spine.position, was->spine.position));
        headfollow::restore(*r, link.look());
        REQUIRE(nearly(r->neck, was->neck, 3.e-4f) && nearly(r->head, was->head, 3.e-4f));
    };
    there("first");
    // A frame for which the game did not make the pose anew: not twice.
    link.update(w.m, w.holder, now += 11'000'000, sync);
    there("held");
    // And a new one.
    pose();
    link.update(w.m, w.holder, now += 11'000'000, sync);
    there("anew");
    // The other ACs are not touched, and do not end it.
    const auto count = w.m.writes;
    link.update(w.m, w.holder + 0x40, now, sync);
    link.update(w.m, 0, now, sync);
    REQUIRE(w.m.writes == count && link.look().holder == w.holder);
    // Given up (the head is hidden, no seat): the game's own value is back at once, also in a pose that is not made anew.
    link.put({});
    link.update(w.m, w.holder, now += 11'000'000, sync);
    auto back = reader.read(w.m);
    REQUIRE(back && !link.look().holder && nearly(back->neck, was->neck, 2.e-4f) && nearly(back->head, was->head, 2.e-4f));
    link.update(w.m, w.holder, now += 11'000'000, sync);
    REQUIRE(w.m.writes == count + 1);  // then nothing more
    // Given up between two poses: there is nothing to put back.
    link.put({was->skeleton, now, *turn});
    link.update(w.m, w.holder, now, sync);
    there("once more");
    pose();
    const auto before = w.m.writes;
    link.put({});
    link.update(w.m, w.holder, now, sync);
    REQUIRE(w.m.writes == before && !link.look().holder);
    // No word from the camera any more: the same.
    link.put({was->skeleton, now, *turn});
    link.update(w.m, w.holder, now, sync);
    there("again");
    pose();
    link.update(w.m, w.holder, now += headfollow::kStale + 1, sync);
    back = reader.read(w.m);
    REQUIRE(back && !link.look().holder && nearly(back->head, was->head, 2.e-4f));
    // Memory that cannot be written: said to be not there, so nothing is taken out of the joints.
    link.put({was->skeleton, now, *turn});
    w.m.locked = true;
    link.update(w.m, w.holder, now, sync);
    REQUIRE(!link.look().holder && link.failed == 1);
    w.m.locked = false;
    link.update(w.m, w.holder, now, sync);
    there("unlocked");
    // Another skeleton under the same holder: hands off.
    const auto held = w.m.writes;
    w.m.set(w.holder + body::off::Holder_Pose, uint64_t(w.skeleton + 0x10));
    link.update(w.m, w.holder, now, sync);
    REQUIRE(w.m.writes == held && !link.look().holder);
    // No correction of a seat: too long, too far round, not a number. None at all is one, and moves nothing.
    auto off = seat;
    off.position = plus(plain->position, {0, .4f, 0});
    REQUIRE(!headfollow::correction(was->bone, was->spine.position, *plain, off));
    off = {plain->right, scale(plain->forward, -1), plain->up, plain->position};
    REQUIRE(!headfollow::correction(was->bone, was->spine.position, *plain, off));
    off = seat;
    off.position.x = std::nanf("");
    REQUIRE(!headfollow::correction(was->bone, was->spine.position, *plain, off));
    const auto none = headfollow::correction(was->bone, was->spine.position, *plain, *plain);
    REQUIRE(none && nearly(none->t, {}, 1.e-5f) && nearly(std::abs(none->q.w), 1));
    // A neck that does not stand on Spine1 is not one we know how to move.
    World other;
    other.m.set(other.parents + 2*NeckBone, int16_t(SpineBase));
    body::Reader fresh;
    if (const auto r = fresh.read(other.m)) REQUIRE(r->skeleton.neck == -1);
}
// The end of an assault boost: the drawn AC goes back by 19 degrees in one frame. The head of that very frame has to stand
// where the seat of that frame expects it, and the seat is worked out after the pose.
void headSwings() {
    const float deg = .0174532925f;
    const auto at = [](int n) { return XrTime(1000000000ll + n*11111111ll); };
    // What the pose can see: the flag, before the swing is worked out; the swing of its own frame; or nothing yet.
    enum class Sees { flag, swing, nothing };
    for (const float up : {19.f, -14.f, 25.f}) for (const auto sees : {Sees::flag, Sees::swing, Sees::nothing}) {
        const bool known = sees != Sees::nothing;
        World w;
        body::Reader reader;
        headfollow::Link link;
        body::DrawnEase ease;
        const auto movement = w.m.alloc(0x1000);
        const auto level = reader.read(w.m);
        REQUIRE(level);
        auto swing = [&](float a) {      // the AC drawn, turned up by `a` about a point 9.85 m over its feet
            const Vec x = scale(level->ground.right, -1), y = level->ground.up, z = scale(level->ground.forward, -1), feet = level->ground.position;
            const float c = std::cos(a), s = std::sin(a);
            const Vec yy = plus(scale(y, c), scale(z, s)), zz = minus(scale(z, c), scale(y, s));
            w.drawn(x, yy, zz, plus(feet, scale(minus(y, yy), 9.85f)));
            w.m.set(movement + headfollow::kLean + 0x40, a);
            w.m.set(movement + headfollow::kLean, uint8_t(0));       // the flag is taken back with it
        };
        // The camera write of frame n: reads the torso, eases the seat, gives the order for the next pose.
        Camera plain{}, seat{};
        auto camera = [&](int n) {
            auto r = reader.read(w.m);
            REQUIRE(r && r->drawn);
            const Vec shown = r->neck;
            headfollow::restore(*r, link.look());
            const auto s = body::sample(*r, at(n));
            REQUIRE(s);
            const auto e = ease.apply(at(n), *r, *s, 1);
            REQUIRE(e);
            plain = *s->locate(at(n), 1);
            seat = *e->locate(at(n), 1);
            const auto turn = headfollow::correction(r->bone, r->spine.position, plain, seat);
            REQUIRE(turn);
            headfollow::Swing from{movement + headfollow::kLean, 0, r->bone, r->spine.position, plain, seat, 1};
            REQUIRE(mem::get(w.m, from.at + 0x40, from.angle));
            link.put({r->skeleton, int64_t(at(n)), *turn, from});
            // How far the neck is from where this seat should see it: metres.
            auto in = [](const Camera& a, Vec p) { const Vec d = minus(p, a.position); return Vec{dot(d, a.right), dot(d, a.up), dot(d, a.forward)}; };
            const Vec off = minus(in(seat, shown), in(plain, r->neck));
            return std::sqrt(dot(off, off));
        };
        auto lean = [&](float a) { w.m.set(movement + headfollow::kLean + 0x40, a); };
        auto pose = [&](int n, bool boost, float a) {
                                 w.m.set(movement + headfollow::kLean + (n%2 ? 0x39 : 0), uint8_t(boost && sees == Sees::flag)); if (sees == Sees::swing) lean(a); w.pose(w.refModel); for (unsigned i = 0; i < kBones; ++i) w.m.set(w.flags + 4*i, uint32_t(body::kModelDirty));
                                 link.update(w.m, w.holder, int64_t(at(n)) - 3'000'000, [](uintptr_t) {}); };
        int n = 0;
        // Into the boost, no faster than the seat goes along: nothing is made again.
        for (; n < 40; ++n) { const float a = up*deg*std::min(1.f, float(n)/30); pose(n, true, a); swing(a); w.m.set(movement + headfollow::kLean + 0x39, uint8_t(0)); REQUIRE(camera(n) < .01f); }
        REQUIRE(link.swung == 0);
        pose(n, false, 0); swing(0);
        const float jump = camera(n++);
        if (known) REQUIRE(jump < .005f && link.swung == 1 && link.missed == 0);     // without the seat's own 1.7 degrees it would be .02
        else REQUIRE(jump > .12f && link.swung == 0 && link.missed == 1);            // as it was: the test sees the fault
        float worst = 0;
        for (; n < 60; ++n) { pose(n, false, 0); swing(0); worst = std::max(worst, camera(n)); }
        REQUIRE(worst < .03f && link.swung == (known ? 1u : 0u) && link.wrong == 0);
    }
    // A swing that cannot be read, or is no number, leaves the order as it is.
    headfollow::Order o;
    o.turn = {{0, 0, .1f, .995f}, {.01f, .02f, .03f}};
    o.swing.plain = o.swing.seat = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}};
    for (const float v : {std::nanf(""), 0.f, .01f, 9.f}) REQUIRE(headfollow::onward(o, v).t.y == o.turn.t.y && headfollow::onward(o, v).q.z == o.turn.q.z);
}
}  // namespace

// A blade: the torso turns by 30 degrees a frame, about a slanted axis, and the seat stays where it looked. The head of every frame has to stand
// against the seat of that frame, not of the one before.
void headKeepsToTheSight() {
    const float deg = .0174532925f;
    float worst[2]{}, away[2]{};
    for (const bool fixed : {false, true}) {
        World w;
        body::Reader reader;
        headfollow::Link link;
        w.matrix({0, 0, 1}, {0, 1, 0}, {-1, 0, 0}, {120, 35, -48});
        int64_t now = 5'000'000'000;
        Camera seat{}, first{};
        Vec neck{}, head{};
        auto in = [](const Camera& a, Vec p) { const Vec d = minus(p, a.position); return Vec{dot(d, a.right), dot(d, a.up), dot(d, a.forward)}; };
        for (int n = 0; n < 12; ++n) {
            Xform bent[kBones];
            w.bend(body::mul(axisAngle({.24f, .97f, 0}, 30*deg*float(n)), axisAngle({1, 0, 0}, -10*deg)), bent);
            w.pose(bent);
            for (unsigned i = 0; i < kBones; ++i) w.m.set(w.flags + 4*i, uint32_t(body::kModelDirty));
            link.update(w.m, w.holder, now += 11'000'000, [](uintptr_t) {});
            auto r = reader.read(w.m);
            REQUIRE(r && r->skeleton.deep == 6 && r->skeleton.up[0] == Spine1 && r->skeleton.up[5] == Master);
            const Vec shownNeck = r->neck, shownHead = r->head;
            headfollow::restore(*r, link.look());
            const auto plain = body::sample(*r, 1)->locate(1, 1);
            REQUIRE(plain);
            if (!n) { first = *plain; neck = in(first, r->neck); head = in(first, r->head); }
            seat = first;
            seat.position = plus(plain->position, {.02f, .07f, -.03f});   // the bob that the seat leaves out, in the world
            if (n > 1) {
                const Vec a = minus(in(seat, shownNeck), neck), b = minus(in(seat, shownHead), head);
                worst[fixed] = std::max({worst[fixed], std::sqrt(dot(a, a)), std::sqrt(dot(b, b))});
            }
            const auto turn = headfollow::correction(r->bone, r->spine.position, *plain, seat, 1, 3.2f);
            REQUIRE(turn);
            const auto is = link.look();
            if (n > 1) away[fixed] = std::max(away[fixed], headfollow::slip(is.turn, *turn, {}, 1).degrees);
            link.put({r->skeleton, now, *turn, {0, 0, r->bone, r->spine.position, *plain, seat, 1}, 0, fixed});
        }
    }
    REQUIRE(worst[1] < .002f && away[1] < .1f && worst[0] > .1f && away[0] > 29);
    // A pose that cannot be read, a deeper skeleton than is known: as it was asked.
    World w;
    body::Skeleton of{w.holder, w.skeleton, kBones, NeckBone};
    REQUIRE(!headfollow::torsoNow(w.m, of, w.local));
    of.deep = 2; of.up = {Spine1, SpineBase};
    of.bones = Spine1;       // a smaller skeleton: no bone of it
    REQUIRE(!headfollow::torsoNow(w.m, of, w.local));
    of.bones = kBones;
    const auto two = headfollow::torsoNow(w.m, of, w.local);
    const auto want = World::localOf(w.refModel[kParents[SpineBase]], w.refModel[Spine1]);      // the two bones on what they stand on
    REQUIRE(two && nearly(two->t, want.t, 1e-4f) && std::abs(two->q.x*want.q.x + two->q.y*want.q.y + two->q.z*want.q.z + two->q.w*want.q.w) > .99999f);
    w.m.set(w.local + 48*Spine1 + 16, std::array<float, 4>{0, 0, 0, .3f});
    REQUIRE(!headfollow::torsoNow(w.m, of, w.local));
}
// PITCH LOCK: the seat is level whatever the torso does, and the head stands over it as over a torso at rest: it does not swing with the torso, and does
// not nod or look about by itself. Before, a torso 60 degrees over brought the head round into the view.
void headLocked() {
    const float deg = .0174532925f;
    World rest;
    body::Reader first;
    rest.matrix({0, 0, 1}, {0, 1, 0}, {-1, 0, 0}, {120, 35, -48});
    const auto calm = first.read(rest.m);
    REQUIRE(calm && calm->skeleton.neck == NeckBone && calm->skeleton.head == HeadBone);
    const auto upright = body::sample(*calm, 1)->locate(1, 1);
    auto in = [](const Camera& a, Vec p) { const Vec d = minus(p, a.position); return Vec{dot(d, a.right), dot(d, a.up), dot(d, a.forward)}; };
    const Vec neck = in(*upright, calm->neck), head = in(*upright, calm->head);
    // The turn of a bone in the model, out of the local pose, as the part models take it.
    auto turnOf = [](World& w, int bone) {
        Rot q{0, 0, 0, 1};
        std::array<int, 12> up{};
        int n = 0;
        for (int i = bone; i >= 0; i = kParents[i]) up[size_t(n++)] = i;
        while (n--) { std::array<float, 4> r{}; (void)w.m.read(w.local + 48*uintptr_t(up[size_t(n)]) + 16, r.data(), sizeof(r)); q = body::mul(q, {r[0], r[1], r[2], r[3]}); }
        return q;
    };
    auto degrees = [&](Rot a, Rot b) { const Rot q = body::mul(inverse(a), b); return 2*std::atan2(std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z), std::abs(q.w))/deg; };
    const Rot headAtRest = turnOf(rest, HeadBone), neckAtRest = turnOf(rest, NeckBone);
    float place[2]{}, turned[2]{};
    for (const bool locked : {false, true}) {
        World w;
        body::Reader reader;
        headfollow::Link link;
        w.matrix({0, 0, 1}, {0, 1, 0}, {-1, 0, 0}, {120, 35, -48});
        int64_t now = 5'000'000'000;
        for (int n = 0; n < 40; ++n) {
            // A blow: over by up to 60 degrees and to the side, 25 degrees from one frame to the next; the head nods by 14 and 25 of its own.
            const float x = std::sin(float(n)*.42f);
            Xform bent[kBones];
            w.bend(body::mul(axisAngle({.8f, .5f, .33f}, 60*deg*x), axisAngle({1, 0, 0}, 5*deg)), bent);
            const Vec joint = bent[NeckBone].t;
            const Rot nods = axisAngle({.6f, .8f, 0}, 14*deg*x), looks = body::mul(nods, axisAngle({0, .6f, .8f}, 25*deg*x));
            bent[HeadBone].t = plus(joint, rotate(nods, minus(bent[HeadBone].t, joint)));
            bent[NeckBone].q = body::mul(nods, bent[NeckBone].q);
            bent[HeadBone].q = body::mul(looks, bent[HeadBone].q);
            w.pose(bent);
            for (unsigned i = 0; i < kBones; ++i) w.m.set(w.flags + 4*i, uint32_t(body::kModelDirty));
            link.update(w.m, w.holder, now += 11'000'000, [](uintptr_t) {});
            auto r = reader.read(w.m);
            REQUIRE(r);
            const Vec shownNeck = r->neck, shownHead = r->head;
            headfollow::restore(*r, link.look());
            const auto plain = body::sample(*r, 1)->locate(1, 1);
            REQUIRE(plain);
            Camera seat = r->ground;     // level
            seat.position = plain->position;
            if (n > 1) {
                const Vec a = minus(in(seat, shownNeck), neck), b = minus(in(seat, shownHead), head);
                place[locked] = std::max({place[locked], std::sqrt(dot(a, a)), std::sqrt(dot(b, b))});
                turned[locked] = std::max({turned[locked], degrees(headAtRest, turnOf(w, HeadBone)), degrees(neckAtRest, turnOf(w, NeckBone))});
            }
            const auto turn = headfollow::correction(r->bone, r->spine.position, *plain, seat, 1, 3.2f);
            REQUIRE(turn);
            link.put({r->skeleton, now, *turn, {0, 0, r->bone, r->spine.position, *plain, seat, 1}, 0, locked, locked ? 1.f : 0.f});
        }
        // Given up while the game does not make the pose anew: both bones are the game's own again.
        Xform own[kBones];
        w.bend(axisAngle({1, 0, 0}, 30*deg), own);
        own[HeadBone].q = body::mul(axisAngle({0, 1, 0}, 20*deg), own[HeadBone].q);
        w.pose(own);
        for (unsigned i = 0; i < kBones; ++i) w.m.set(w.flags + 4*i, uint32_t(body::kModelDirty));
        const Rot n0 = turnOf(w, NeckBone), h0 = turnOf(w, HeadBone);
        link.update(w.m, w.holder, now += 11'000'000, [](uintptr_t) {});
        REQUIRE(degrees(h0, turnOf(w, HeadBone)) > 5);
        link.update(w.m, w.holder, now += 11'000'000, [](uintptr_t) {});   // twice: not on top of our own
        link.put({});
        link.update(w.m, w.holder, now += 11'000'000, [](uintptr_t) {});
        REQUIRE(degrees(n0, turnOf(w, NeckBone)) < .1f && degrees(h0, turnOf(w, HeadBone)) < .1f);
    }
    REQUIRE(place[1] < .003f && turned[1] < .15f && place[0] > .2f && turned[0] > 20);
    // A head that stands on something else is left as it is.
    World other;
    other.m.set(other.parents + 2*HeadBone, int16_t(Spine1));
    const auto onSpine = World::localOf(other.refModel[Spine1], other.refModel[HeadBone]);
    other.putXform(other.reference, HeadBone, onSpine);
    other.putXform(other.local, HeadBone, onSpine);
    body::Reader fresh;
    const auto odd = fresh.read(other.m);
    REQUIRE(odd && odd->skeleton.head == -1 && odd->skeleton.neck == NeckBone);
    // An assault boost with the aim up while locked: the seat does not go along with the swing at all.
    headfollow::Order o;
    o.swing = {1, 0, calm->bone, calm->spine.position, *upright, *upright, 1};
    o.step = 1/90.f;
    o.turn = {{0, 0, 0, 1}, {}};
    auto by = [&](const headfollow::Turn& t) { return degrees({0, 0, 0, 1}, t.q); };
    REQUIRE(std::abs(by(headfollow::onward(o, 20*deg)) - (20 - 2.6f/90/deg)) < .05f);
    o.fixed = true; o.still = 1;
    REQUIRE(std::abs(by(headfollow::onward(o, 20*deg)) - 20) < .05f);
}
// An assault boost while locked: the torso goes ahead by 2.5 m within a tenth of a second and down by 2, bent over by 60 degrees, and the seat goes softly after it
// (pitchlock::Sway, here with its own spring). The head of every frame has to stand over the seat of that frame; the order is from the frame before.
void headGoesAhead() {
    const float deg = .0174532925f, dt = 1/90.f;
    auto in = [](const Camera& a, Vec p) { const Vec d = minus(p, a.position); return Vec{dot(d, a.right), dot(d, a.up), dot(d, a.forward)}; };
    float worst[3]{};
    // 0: the order knows nothing of the spring, as before. 1: it does. 2: the seat goes with the torso, no spring: nothing may change.
    for (const int how : {0, 1, 2}) {
        World w;
        body::Reader reader;
        headfollow::Link link;
        w.matrix({0, 0, 1}, {0, 1, 0}, {-1, 0, 0}, {120, 35, -48});
        int64_t now = 5'000'000'000;
        Vec at{}, speed{}, neck{}, head{};
        for (int n = 0; n < 60; ++n) {
            const float x = std::clamp(float(n - 8)/9, 0.f, 1.f), s = x*x*(3 - 2*x), y = std::clamp(float(n - 14)/16, 0.f, 1.f);
            Xform bent[kBones];
            w.bend(axisAngle({1, 0, 0}, -60*deg*s), bent);
            // The whole of it moves: at the bone that carries everything.
            for (unsigned i = 0; i < kBones; ++i) if (kParents[i] >= 0) bent[i].t = plus(bent[i].t, {.1f*s, -2*y, -2.5f*s});
            w.pose(bent);
            for (unsigned i = 0; i < kBones; ++i) w.m.set(w.flags + 4*i, uint32_t(body::kModelDirty));
            link.update(w.m, w.holder, now += int64_t(dt*1e9f), [](uintptr_t) {});
            auto r = reader.read(w.m);
            REQUIRE(r);
            const Vec shownNeck = r->neck, shownHead = r->head;
            headfollow::restore(*r, link.look());
            const auto plain = body::sample(*r, 1)->locate(1, 1);
            REQUIRE(plain);
            const Vec is = minus(plain->position, r->ground.position);
            if (!n || how == 2) at = is;
            else at = {headfollow::spring(at.x, speed.x, is.x, 5, dt), headfollow::spring(at.y, speed.y, is.y, 5, dt), headfollow::spring(at.z, speed.z, is.z, 5, dt)};
            Camera seat = r->ground;     // level
            seat.position = plus(r->ground.position, at);
            if (!n) { neck = in(seat, r->neck); head = in(seat, r->head); }
            if (n > 1) {
                const Vec a = minus(in(seat, shownNeck), neck), b = minus(in(seat, shownHead), head);
                worst[how] = std::max({worst[how], std::sqrt(dot(a, a)), std::sqrt(dot(b, b))});
            }
            const auto turn = headfollow::correction(r->bone, r->spine.position, *plain, seat, 1, 3.2f, 5);
            REQUIRE(turn);
            headfollow::Order o{r->skeleton, now, *turn, {0, 0, r->bone, r->spine.position, *plain, seat, 1}, 0, true, 1.f, 5};
            if (how == 1) o.loose = {at, speed, is, 5};
            link.put(o);
        }
    }
    REQUIRE(worst[0] > .3f && worst[1] < .004f && worst[2] < .004f);
    // The spring by itself: the seat hardly goes along with a sudden step, and goes on with the speed that it has.
    const headfollow::Loose held{{0, 0, 0}, {}, {0, 0, 0}, 5}, runs{{0, 0, 0}, {3, 0, 0}, {.6f, 0, 0}, 5};
    REQUIRE(std::abs(held.on({.5f, 0, 0}, dt).x + .4993f) < .001f && std::abs(runs.on({}, dt).x - 3*dt) < .003f);
    REQUIRE(headfollow::Loose{}.on({.5f, 0, 0}, dt).x == 0 && held.on({NAN, 0, 0}, dt).x == 0 && held.on({.5f, 0, 0}, -1).x == 0);
    // Another pose at once, 4 m away: the order as it was, but for the turn.
    headfollow::Order o;
    o.swing.spine = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    o.swing.plain = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}};
    o.loose = held;
    o.step = dt;
    REQUIRE(nearly(headfollow::still(o, o.turn, {{0, 0, 1}}).t, {0, 0, -.9985f}, .002f) && nearly(headfollow::still(o, o.turn, {{0, 0, 4}}).t, {}, 1e-5f));
}
// How far the head was from the seat, for the log.
void headSlip() {
    const float units = Limits{}.unitsPerMetre;
    const headfollow::Turn none{}, turned{{0, 0, std::sin(.05f), std::cos(.05f)}, {}}, moved{{0, 0, 0, 1}, {0, .04f*units, 0}};
    const Vec joint{2*units, 0, 0};
    REQUIRE(headfollow::slip(none, none, joint).metres == 0 && headfollow::slip(none, none, joint).degrees == 0);
    const auto a = headfollow::slip(none, turned, joint), b = headfollow::slip(moved, none, joint);
    REQUIRE(std::abs(a.degrees - 5.7296f) < .01f && std::abs(a.metres - .2f) < .001f && std::abs(b.metres - .04f) < 1e-4f && b.degrees < 1e-3f);
    // the same place for both: no slip; the shift of either side counts; another length of the game's unit
    const auto same = headfollow::slip(turned, turned, joint), other = headfollow::slip(none, moved, joint), half = headfollow::slip(moved, none, joint, 2*units);
    REQUIRE(same.metres < 1e-4f && same.degrees < .05f && std::abs(other.metres - .04f) < 1e-4f && std::abs(half.metres - .02f) < 1e-4f);
    headfollow::Slips all;
    all.add({.01f, 1}, -20);
    all.add(b, 31);
    all.add({NAN, 0}, 80);
    all.add({0, 3.1f}, -24);
    all.add({0, 0}, 4);
    // Astray: a head 31 degrees or 47 cm off, never the 5 degrees and 13 cm around a blade, nor what cannot be read.
    REQUIRE(headfollow::astray({.125f, 31.3f}) && headfollow::astray({.47f, 0}) && headfollow::astray({0, 13}) && !headfollow::astray({.13f, 5}) &&
            !headfollow::astray({.2f, 10}) && headfollow::astray({.2f, 0}, true) && !headfollow::astray({.1f, 10}, true) && !headfollow::astray({}) && !headfollow::astray({NAN, NAN}) && all.left == 0);
    auto far_ = all;
    far_.add({.125f, 31.3f}, 30);
    far_.add({.01f, .5f}, 30);
    REQUIRE(far_.left == 1 && far_.frames == 6);
    far_.add({.2f, 0}, 0, true);
    far_.add({.2f, 0}, 0);
    REQUIRE(far_.left == 2 && far_.frames == 8);
    REQUIRE(all.frames == 4 && all.off == 2 && all.pitch[0] == -24 && all.pitch[1] == 31 && std::abs(all.most.metres - .04f) < 1e-4f && all.most.degrees == 3.1f);
}

int main() {
    try {
        headSlip();
        headKeepsToTheSight();
        headLocked();
        headGoesAhead();
        referencePose();
        movingTorso();
        drawnMatrix();
        shortAxes();
        drawnEase();
        leash();
        headFollows();
        headSwings();
        identity();
        refusals();
        bridge();
        bob();
        boostCalm();
        anew();
        aimFollow();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ac6_body failure: %s\n", e.what());
        return 1;
    }
    std::puts("ac6_body ok");
    return 0;
}
