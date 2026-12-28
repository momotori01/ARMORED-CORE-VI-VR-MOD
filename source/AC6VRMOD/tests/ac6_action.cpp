// What the player's AC is doing and by whose will (src/ac6_action.hpp), read from a made-up AC. No game.
#include "ac6_action.hpp"
#include "ac6_strafe.hpp"
#include <cstdio>
#include <map>
#include <vector>

using namespace ac6;
using action::Doer;
using action::Move;
#define CHECK(...) do{if(!(__VA_ARGS__)){std::printf("FAIL %d %s\n",__LINE__,#__VA_ARGS__);return 1;}}while(false)

namespace {
struct Fake final : mem::Memory {
    mutable std::map<uintptr_t, std::vector<uint8_t>> blocks;
    mutable unsigned writes{};
    uint8_t* at(uintptr_t a, size_t n) const {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return nullptr;
        --it;
        return a + n <= it->first + it->second.size() ? it->second.data() + (a - it->first) : nullptr;
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        const auto p = at(a, n);
        if (p) std::memcpy(out, p, n);
        return p;
    }
    bool write(uintptr_t, const void*, size_t) const noexcept override { ++writes; return false; }
    uintptr_t base() const noexcept override { return mem::kPreferredBase; }
    template<class T> void set(uintptr_t a, T v) {
        if (const auto p = at(a, sizeof v)) std::memcpy(p, &v, sizeof v);
        else std::printf("test setup: %llx is not mapped\n", static_cast<unsigned long long>(a));
    }
};
constexpr uintptr_t H = 0x7FF400000000, Chr = H, Mods = H + 0x10000, Act = H + 0x100000, Ctrl = H + 0x20000, Anim = H + 0x30000,
                    BodyHandle = H + 0x40000, PartHandle = H + 0x41000, BodyData = H + 0x50000, PartData = H + 0x70000,
                    Physics = H + 0x42000, Turn = H + 0x43000, Pad = H + 0x44000;

struct Line { int kind, motion, left{-1}, right{-1}; };  // left, right: motions of a weapon on that side
void data(Fake& f, uintptr_t at, uintptr_t words, std::initializer_list<Line> lines) {
    f.blocks[at] = std::vector<uint8_t>(0x10000);
    const uint32_t states = 0x40, n = static_cast<uint32_t>(lines.size()), motions = states + n * action::kStateSize;
    uint32_t place = 1, i = 0;
    f.set(at + motions, int32_t{-1});
    const auto add = [&](int motion) { f.set(at + motions + place * action::kMotionSize, int32_t{motion}); return static_cast<int16_t>(place++); };
    for (const auto& l : lines) {
        const auto r = at + states + i++ * action::kStateSize;
        f.set(r + action::off::State_Kind, static_cast<uint16_t>(l.kind));
        f.set(r + action::off::State_Motion, l.motion >= 0 ? add(l.motion) : int16_t{-1});
        f.set(r + action::off::State_Left, l.left >= 0 ? add(l.left) : int16_t{-1});
        f.set(r + action::off::State_Right, l.right >= 0 ? add(l.right) : int16_t{-1});
    }
    const uint32_t head[4]{states, n, motions, place};
    for (int k = 0; k < 4; ++k) f.set(at + 4u * k, head[k]);
    f.set(words + action::off::Data_Head, at);
    f.set(words + action::off::Data_Version, int32_t{action::kVersion});
    f.set(words + action::off::Data_Start, at);
}
uintptr_t part(int i) { return Act + action::off::Part_First + static_cast<uintptr_t>(i) * action::off::Part_Step; }

enum Body { stand, boost, hurt, light, broken, blown, dead, flinch, airStruck, kick, quick, assault, driven, homing };
enum Part { idle, plain, stance, held, slash, lunge, core, lost };
void build(Fake& f) {
    f.blocks[Chr] = std::vector<uint8_t>(0x1000);
    f.set(Chr + mem::off::Chr_Modules, Mods);
    f.set(Chr + mem::off::Chr_ChrCtrl, Ctrl);
    f.blocks[Mods] = std::vector<uint8_t>(0x400);
    f.set(Mods + mem::off::Mod_AimTurn, Act);
    f.blocks[Act] = std::vector<uint8_t>(0x40000);
    f.set(Act + action::off::Module_Owner, Chr);
    f.blocks[Ctrl] = std::vector<uint8_t>(0x800);
    f.set(Ctrl + action::off::Ctrl_Anim, Anim);
    f.blocks[Anim] = std::vector<uint8_t>(0x1700);
    f.blocks[BodyHandle] = std::vector<uint8_t>(0x40);
    f.blocks[PartHandle] = std::vector<uint8_t>(0x40);
    data(f, BodyData, BodyHandle + 8, {{0, 10}, {2, 20110}, {24, -1}, {200, 5400}, {40, 6010}, {111, 10102}, {180, 10000}, {0, 5303},
                                       {0, 106033}, {0, action::kKickMotion}, {9, 22710}, {130, 26801}, {0, 92}, {133, 100092}});
    data(f, PartData, PartHandle, {{0, -1}, {1, -1, 30040, 30020}, {1, 30124, 30144, 30124}, {0, 31022}, {1, 40010}, {1, 39000}, {1, 50100}, {1, 999}});
    f.set(Act + action::off::Body_Data, BodyHandle);
    f.set(Act + action::off::Body_Seconds, 0.25f);
    for (const int i : {0, 1, 3, 13}) f.set(part(i) + action::off::Part_Data, PartHandle);  // nothing on the left shoulder
}

int run() {
    // the numbers in the header
    for (size_t i = 1; i < std::size(action::kSwings); ++i) CHECK(action::kSwings[i - 1].motion < action::kSwings[i].motion);
    CHECK(action::shotSwing(215030124) == 78 && action::shotSwing(202030030) == 0 && action::shotSwing(0) == 0 && action::shotSwing(399999999) == 0);

    Fake f;
    build(f);
    const auto now = [&f] { return action::read(f, Act); };
    const auto body = [&f](int s) { f.set(Act + action::off::Body_State, int32_t{s}); };
    const auto arm = [&f](int i, int s) { f.set(part(i) + action::off::Part_State, int32_t{s}); };
    const auto layer = [&f](int i, int v) { f.set(Anim + static_cast<uintptr_t>(i) * action::off::Anim_Step, int32_t{v}); };

    // the whole body alone
    body(stand);
    CHECK(now().doer == Doer::none && now().kind == 0 && now().motion == 10 && now().seconds == .25f && now().machine == -1);
    for (const int s : {boost, light, quick, assault}) { body(s); CHECK(now().doer == Doer::none); }
    for (const int s : {hurt, broken, blown, dead, flinch, airStruck}) { body(s); CHECK(now().doer == Doer::foe && now().move == Move::struck && now().swing == 0); }
    body(hurt);
    CHECK(now().kind == 24);
    body(kick);
    CHECK(now().doer == Doer::own && now().move == Move::kick && now().motion == action::kKickMotion && now().swing == action::kKickSwing);

    // weapons. A shot counts by how far this very weapon turns the torso
    body(stand);
    arm(0, plain);
    layer(9, 202030040);
    CHECK(now().doer == Doer::none && now().motion == 10);
    layer(9, 206030040);  // another weapon, the same state
    CHECK(now().doer == Doer::own && now().move == Move::shot && now().motion == 30040 && now().swing == 50 && now().machine == 0 && now().kind == 1);
    arm(0, idle);
    CHECK(now().doer == Doer::none);  // the layer still names the last shot: the state decides
    arm(1, plain);
    CHECK(now().doer == Doer::none);  // the right arm plays 30020, not the left one's 30040
    layer(10, 206030020);
    CHECK(now().doer == Doer::own && now().machine == 1 && now().motion == 30020);
    arm(0, stance);
    layer(9, 215030144);
    CHECK(now().machine == 0 && now().swing == 78);  // the larger one of the two
    layer(9, 220030144);  // a set that does not turn the torso in this motion
    CHECK(now().machine == 1);
    arm(3, held);
    layer(14, 208031022);
    CHECK(now().machine == 1 && now().swing == 50);
    arm(1, idle);
    CHECK(now().machine == 3 && now().swing == 21 && now().kind == 0);
    arm(3, idle);
    arm(0, idle);

    // Weapon by weapon as the game itself played them (recordings of 12-24: strafe-legs-1 and bodycam-steady-1): which machine
    // went into a firing state, and what its layer was asked for (the shoulders there 30050 and 30030, the same two columns).
    {
        struct Seen { int machine, layer, motion; };
        f.set(part(2) + action::off::Part_Data, PartHandle);
        for (const int l : {9, 10, 13, 14}) layer(l, 0);
        for (const auto s : {Seen{0, 9, 30040}, Seen{1, 10, 30020}, Seen{2, 13, 30040}, Seen{3, 14, 30020}}) {
            layer(s.layer, 206000000 + s.motion);
            arm(s.machine, plain);
            CHECK(now().doer == Doer::own && now().machine == s.machine && now().motion == s.motion && now().swing == 50);
            arm(s.machine, idle);
            CHECK(now().doer == Doer::none);
            layer(s.layer, 0);
        }
    }

    // melee counts whatever the layers say, and before a shot that turns the torso
    arm(1, plain);
    layer(10, 206030020);
    CHECK(now().move == Move::shot && now().swing == 50);
    arm(3, slash);
    CHECK(now().doer == Doer::own && now().move == Move::melee && now().machine == 3 && now().motion == 40010);
    arm(3, idle);
    arm(0, slash);
    CHECK(now().move == Move::melee && now().machine == 0);
    arm(0, lunge);
    CHECK(now().move == Move::melee);
    arm(0, idle);
    arm(1, idle);
    arm(13, core);
    CHECK(now().doer == Doer::own && now().move == Move::core && now().machine == 13);
    arm(13, lost);
    CHECK(now().doer == Doer::none);
    arm(13, idle);

    // a weapon moves the whole body: a stance counts even when nothing says how far the torso turns
    body(driven);
    CHECK(now().doer == Doer::own && now().move == Move::shot && now().whole && now().machine == -1 && now().kind == 0 && now().seconds == .25f);
    arm(3, slash);
    CHECK(now().move == Move::melee && now().whole && now().machine == 3);
    body(homing);
    CHECK(now().move == Move::melee && now().whole);
    body(stand);
    CHECK(now().move == Move::melee && !now().whole);
    arm(3, idle);
    CHECK(now().doer == Doer::none && !now().whole);

    // the enemy comes first, in the very update in which the game changes the state; the light jerk does not
    arm(0, slash);
    CHECK(now().doer == Doer::own);
    body(light);
    CHECK(now().doer == Doer::own && now().move == Move::melee);
    body(broken);
    CHECK(now().doer == Doer::foe);
    body(stand);
    CHECK(now().doer == Doer::own);
    arm(0, idle);

    // what cannot be read
    body(200);
    CHECK(now().doer == Doer::unknown);
    body(-1);
    CHECK(now().doer == Doer::unknown);
    body(stand);
    arm(0, 5000);
    CHECK(now().doer == Doer::none);
    arm(0, plain);
    f.set(Act + action::off::Module_Owner, uintptr_t{0});  // no way to the layers: a shot stays unknown, a melee does not
    CHECK(now().doer == Doer::none);
    arm(0, slash);
    CHECK(now().doer == Doer::own);
    f.set(Act + action::off::Module_Owner, Chr);
    f.set(BodyHandle + 8 + action::off::Data_Version, int32_t{0x30008});  // another layout
    CHECK(now().doer == Doer::unknown);
    f.set(BodyHandle + 8 + action::off::Data_Version, int32_t{action::kVersion});
    f.set(Act + action::off::Body_Data, uintptr_t{0});
    CHECK(now().doer == Doer::unknown);
    CHECK(action::read(f, 0).doer == Doer::unknown && action::read(f, H + 0x900000).doer == Doer::unknown);

    // the direction of the lock sight: the same as the strafe part's
    CHECK(!action::sight(f, Ctrl) && !action::sight(f, 0));
    f.set(Ctrl + mem::off::Ctrl_Owner, Chr);
    f.set(Ctrl + mem::off::Ctrl_MoveCtrl, Pad);
    f.blocks[Pad] = std::vector<uint8_t>(0x400);
    f.blocks[Physics] = std::vector<uint8_t>(0x100);
    f.blocks[Turn] = std::vector<uint8_t>(0x100);
    f.set(Mods + mem::off::Mod_Physics, Physics);
    f.set(Mods + mem::off::Mod_Turn, Turn);
    f.set(Turn, f.base() + mem::rva::TurnVtable);
    f.set(Physics + mem::off::Phys_Orientation, mem::Quat{});
    f.set(Physics + mem::off::Phys_Position, mem::Vec3{100.f, 5.f, -40.f});
    strafe::Sample s;
    s.local = true;
    s.player = Chr;
    for (const auto& p : {mem::Vec3{130.f, 9.f, -40.f}, mem::Vec3{100.f, 5.f, 60.f}, mem::Vec3{-20.f, 50.f, -300.f}, mem::Vec3{100.5f, 5.f, -40.f}}) {
        f.set(Pad + mem::off::Ctl_AimPoint, p);
        const auto a = action::sight(f, Ctrl);
        const auto b = strafe::sampleRest(f, Ctrl, s).aimYaw;
        CHECK(a.has_value() == b.has_value() && (!a || (a->yaw == *b && a->point.x == p.x && a->point.y == p.y)));
    }
    f.set(Pad + mem::off::Ctl_AimPoint, mem::Vec3{130.f, 9.f, -40.f});
    CHECK(action::sight(f, Ctrl) && std::abs(action::sight(f, Ctrl)->yaw + 1.5707964f) < 1e-5f);
    CHECK(f.writes == 0);
    return 0;
}
}

int main() {
    if (run()) return 1;
    std::puts("ac6_action ok");
    return 0;
}
