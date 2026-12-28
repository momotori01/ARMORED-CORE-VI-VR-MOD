// Always-on aim-facing (src/ac6_mem.hpp, src/ac6_strafe.hpp, src/ac6_strafe_hook.hpp)
// on a fake address space laid out like AC6 1.09.0.0. No game, no display.
#include "ac6_strafe_hook.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

using namespace ac6;
#define CHECK(...) do{if(!(__VA_ARGS__)){std::printf("FAIL %d %s\n",__LINE__,#__VA_ARGS__);return 1;}}while(false)

namespace {
using mem::off::Chr_ChrCtrl;
using mem::off::Chr_LockTarget;
using mem::off::Chr_Modules;
using mem::off::Ctrl_CtlOverride;
using mem::off::Ctrl_MoveCtrl;
using mem::off::Ctrl_Owner;
using mem::off::Ctrl_TurnToMove;

struct Fake final : mem::Memory {
    struct Block { std::vector<uint8_t> bytes; bool writable{true}; };
    mutable std::map<uintptr_t, Block> blocks;
    mutable std::vector<std::pair<uintptr_t, size_t>> writes;
    uintptr_t imageBase{mem::kPreferredBase};

    Block* find(uintptr_t address, size_t size) const {
        auto it = blocks.upper_bound(address);
        if (it == blocks.begin()) return nullptr;
        --it;
        const auto end = it->first + it->second.bytes.size();
        return address + size <= end ? &it->second : nullptr;
    }
    bool read(uintptr_t address, void* out, size_t size) const noexcept override {
        auto it = blocks.upper_bound(address);
        const auto block = find(address, size);
        if (!block) return false;
        --it;
        std::memcpy(out, block->bytes.data() + (address - it->first), size);
        return true;
    }
    bool write(uintptr_t address, const void* in, size_t size) const noexcept override {
        auto it = blocks.upper_bound(address);
        const auto block = find(address, size);
        if (!block || !block->writable) return false;
        --it;
        std::memcpy(block->bytes.data() + (address - it->first), in, size);
        writes.emplace_back(address, size);
        return true;
    }
    uintptr_t base() const noexcept override { return imageBase; }

    void map(uintptr_t start, size_t size, bool writable = true) { blocks[start] = {std::vector<uint8_t>(size), writable}; }
    void unmap(uintptr_t start) { blocks.erase(start); }
    // Test setup path: ignores `writable`, not recorded.
    template<class T> void set(uintptr_t address, T value) {
        auto it = blocks.upper_bound(address);
        const auto block = find(address, sizeof(T));
        if (!block) { std::printf("bad test address %llx\n", static_cast<unsigned long long>(address)); std::abort(); }
        --it;
        std::memcpy(block->bytes.data() + (address - it->first), &value, sizeof(T));
    }
    template<class T> T at(uintptr_t address) const {
        T value{};
        if (!read(address, &value, sizeof(T))) { std::printf("bad test read %llx\n", static_cast<unsigned long long>(address)); std::abort(); }
        return value;
    }
};

constexpr uintptr_t kWcm = 0x20000000, kPlayer = 0x30000000, kCtrl = 0x31000000, kTable = 0x32000000,
                    kRide = 0x33000000, kRideState = 0x33100000, kPhysics = 0x34000000, kPad = 0x35000000,
                    kNpc = 0x36000000, kNpcCtrl = 0x37000000, kNpcCtl = 0x38000000, kGarageCtl = 0x39000000,
                    kOtherPad = 0x3A000000, kShoot = 0x3B000000, kShoot2 = 0x3C000000,
                    kAimTurn = 0x40000000, kLockMgr = 0x42000000, kAimCam = 0x43000000, kTurn = 0x44000000,
                    kTurnRow = 0x45000000, kFlags = 0x46000000;
constexpr uintptr_t kWeapons = kFlags + strafe::kActionFlag_Weapons;
constexpr uintptr_t kMoveState = kAimTurn + mem::off::AimTurn_MoveState;
constexpr uintptr_t kLockType = kAimTurn + mem::off::AimTurn_LockTypeOverride;
constexpr uintptr_t kRequests = kShoot + mem::off::Shoot_ActiveCount;

// A mission: local player on foot, driven by the pad, nothing locked (no handle, no fixed lock), no
// weapon firing (no request), no lock type override, game chose "turn toward travel". kGarageCtl (base class), kOtherPad (a pad controller owned by the
// NPC) and kShoot2 (a second shoot module) are mapped but unused.
Fake world() {
    Fake m;
    const auto b = m.imageBase;
    for (const auto& s : mem::kSignatures) {
        m.map(b + s.rva, s.size, false);
        for (uint8_t i = 0; i < s.size; ++i) m.set<uint8_t>(b + s.rva + i, s.bytes[i]);
    }
    for (const auto& s : strafe::kSignatures) {
        m.map(b + s.rva, s.size, false);
        for (uint8_t i = 0; i < s.size; ++i) m.set<uint8_t>(b + s.rva + i, s.bytes[i]);
    }
    m.map(b + mem::rva::ChrCtrlVtable, 0x100, false);
    m.set<uintptr_t>(b + mem::rva::ChrCtrlVtable + mem::off::Ctrl_VtPostModules, b + mem::rva::ChrCtrlPostModules);
    m.map(b + mem::rva::PadCtlVtable, 0x100, false);
    m.set<uintptr_t>(b + mem::rva::PadCtlVtable + mem::off::Ctl_VtUpdate, b + mem::rva::PadCtlUpdate);
    m.map(b + mem::rva::BehaviourConditions, 71 * 0x18, false);
    m.set<uintptr_t>(b + mem::rva::BehaviourConditions + mem::kLockTypeConditionRow * 0x18, b + mem::rva::LockTypeCondition);
    // The lock manager and the aim camera it holds: the fixed lock is off.
    m.map(b + mem::rva::LockTgtMan, 8);
    m.set<uintptr_t>(b + mem::rva::LockTgtMan, kLockMgr);
    m.map(kLockMgr, 0x31B0);
    m.set<uintptr_t>(kLockMgr + mem::off::LockMgr_AimCamera, kAimCam);
    m.map(kAimCam, 0x1200);
    const auto controllerObject = [&](uintptr_t at, uint32_t vtable, uintptr_t owner) {
        m.map(at, 0x400);
        m.set<uintptr_t>(at, b + vtable);
        m.set<uintptr_t>(at + mem::off::Ctl_Owner, owner);
    };
    controllerObject(kPad, mem::rva::PadCtlVtable, kPlayer);
    controllerObject(kNpcCtl, mem::rva::BaseCtlVtable, kNpc);
    controllerObject(kGarageCtl, mem::rva::BaseCtlVtable, kPlayer);
    controllerObject(kOtherPad, mem::rva::PadCtlVtable, kNpc);
    m.map(b + mem::rva::WorldChrMan, 8);
    m.set<uintptr_t>(b + mem::rva::WorldChrMan, kWcm);
    m.map(kWcm, 0xA5B0);
    m.set<uintptr_t>(kWcm + mem::off::WCM_LocalPlayer, kPlayer);
    for (const auto chr : {kPlayer, kNpc}) {
        const auto ctrl = chr == kPlayer ? kCtrl : kNpcCtrl;
        m.map(chr, 0x400);
        m.set<uintptr_t>(chr, b + mem::rva::PlayerInsVtable);
        m.set<uintptr_t>(chr + Chr_ChrCtrl, ctrl);
        m.set<uint64_t>(chr + Chr_LockTarget, mem::kNoHandle);
        m.map(ctrl, 0x700);
        m.set<uintptr_t>(ctrl, b + mem::rva::ChrCtrlVtable);
        m.set<uintptr_t>(ctrl + Ctrl_Owner, chr);
        m.set<uint8_t>(ctrl + Ctrl_TurnToMove, 1);
        m.set<uintptr_t>(ctrl + Ctrl_MoveCtrl, chr == kPlayer ? kPad : kNpcCtl);
        m.set<uintptr_t>(ctrl + Ctrl_CtlOverride, 0);
    }
    m.set<uintptr_t>(kPlayer + Chr_Modules, kTable);
    m.map(kTable, 0x200);
    m.set<uintptr_t>(kTable + mem::off::Mod_Ride, kRide);
    m.map(kFlags, 0x200);   // no weapon fires
    m.set<uintptr_t>(kTable + mem::off::Mod_ActionFlag, kFlags);
    m.set<uintptr_t>(kTable + mem::off::Mod_Physics, kPhysics);
    m.set<uintptr_t>(kTable + mem::off::Mod_Shoot, kShoot);
    for (const auto shoot : {kShoot, kShoot2}) {
        m.map(shoot, 0x80);
        m.set<uintptr_t>(shoot, b + mem::rva::ShootVtable);
    }
    m.map(kRide, 0x40);
    m.set<uintptr_t>(kRide + mem::off::Ride_State, kRideState);
    m.map(kRideState, 0x80);
    // The module that owns the movement state and the behaviour's lock type override:
    // ordinary movement (state 0, no override), lock type not overridden.
    m.set<uintptr_t>(kTable + mem::off::Mod_AimTurn, kAimTurn);
    m.map(kAimTurn, mem::off::AimTurn_LockTypeOverride + 0x10);
    // The turn module: no request, no one-shot speed, the animation asks for nothing.
    m.set<uintptr_t>(kTable + mem::off::Mod_Turn, kTurn);
    m.map(kTurn, 0x200);
    m.set<uintptr_t>(kTurn, b + mem::rva::TurnVtable);
    m.set<float>(kTurn + mem::off::Turn_BaseSpeed, 360.f);
    m.set<float>(kTurn + mem::off::Turn_AnimSpeed, -1.f);
    m.set<float>(kTurn + mem::off::Turn_OneShotSpeed, -1.f);
    m.set<uintptr_t>(kTurn + mem::off::Turn_Row, kTurnRow);  // the row of the walk: no limit of the turn's change
    m.map(kTurnRow, 0x80);
    m.set<float>(kTurnRow + mem::off::TurnRow_Accel, 9999999.f);
    m.set<float>(kTurn + mem::off::Turn_OneShotAccel, -1.f);
    m.map(kPhysics, 0x100);
    m.set(kPhysics + mem::off::Phys_Orientation, mem::Quat{0, -1, 0, 0});
    const float position[4]{0.125f, -2.5f, 1.25f, 1};
    for (int i = 0; i < 4; ++i) m.set(kPhysics + mem::off::Phys_Position + 4 * i, position[i]);
    return m;
}
strafe::State& ready(strafe::State& st, bool enabled = true) {
    st.supported = true;
    st.enabled = enabled;
    return st;
}
uint8_t flag(const Fake& m, uintptr_t ctrl = kCtrl) { return m.at<uint8_t>(ctrl + Ctrl_TurnToMove); }
int32_t requests(const Fake& m, uintptr_t shoot = kShoot) { return m.at<int32_t>(shoot + mem::off::Shoot_ActiveCount); }
int32_t lockType(const Fake& m) { return m.at<int32_t>(kLockType); }
// Both of ours are in: the request (in `shoot`) and the lock type override.
bool holds(const strafe::State& st, uintptr_t shoot = kShoot) {
    return st.heldPlayer == kPlayer && st.heldShoot == shoot && st.heldLockType == kLockType;
}
bool holdsNothing(const strafe::State& st) { return st.heldPlayer == 0 && st.heldShoot == 0 && st.heldLockType == 0; }
// The only writes this feature may make: the 4-byte request counter and the 4-byte lock type override.
bool wroteOnly(const Fake& m, size_t counterWrites, size_t typeWrites, uintptr_t shoot = kShoot) {
    size_t counter = 0, type = 0;
    for (const auto& w : m.writes) {
        if (w == std::pair<uintptr_t, size_t>(shoot + mem::off::Shoot_ActiveCount, 4)) ++counter;
        else if (w == std::pair<uintptr_t, size_t>(kLockType, 4)) ++type;
        else return false;
    }
    return counter == counterWrites && type == typeWrites;
}

// ---- the decision table and the two plans, checked at compile time
using strafe::Decision;
using strafe::Hold;
using strafe::Reason;
using strafe::Step;
constexpr strafe::Sample kFree{true, true, true, kPlayer, true, kShoot, 0, false, mem::kNoHandle, uint8_t{1},
                               std::nullopt, kLockType, 0, false};
constexpr bool is(strafe::Sample s, Reason r, strafe::Policy p = {}, Hold hold = {}) {
    const auto v = strafe::decide(s, p, hold);
    return v.reason == r && (v.decision == Decision::faceAim) == (r == Reason::holding);
}
constexpr strafe::Sample with(strafe::Sample s, auto change) { change(s); return s; }
static_assert(is(kFree, Reason::holding));
static_assert(is(with(kFree, [](auto& s) { s.supported = false; }), Reason::unsupported));
static_assert(is(with(kFree, [](auto& s) { s.enabled = false; }), Reason::disabled));
static_assert(is(with(kFree, [](auto& s) { s.local = false; }), Reason::notLocal));
static_assert(is(with(kFree, [](auto& s) { s.padDriven.reset(); }), Reason::notPadDriven));
static_assert(is(with(kFree, [](auto& s) { s.padDriven = false; }), Reason::notPadDriven));
static_assert(is(with(kFree, [](auto& s) { s.shoot = 0; }), Reason::shootUnknown));
static_assert(is(with(kFree, [](auto& s) { s.requests.reset(); }), Reason::countUnknown));
static_assert(is(with(kFree, [](auto& s) { s.requests = -1; }), Reason::countUnexpected));
static_assert(is(with(kFree, [](auto& s) { s.requests = strafe::kMaxRequests + 1; }), Reason::countUnexpected));
static_assert(is(with(kFree, [](auto& s) { s.requests = strafe::kMaxRequests; }), Reason::holding));
static_assert(is(with(kFree, [](auto& s) { s.riding.reset(); }), Reason::rideUnknown));
static_assert(is(with(kFree, [](auto& s) { s.riding = true; }), Reason::riding));
static_assert(is(with(kFree, [](auto& s) { s.motion = 10000; }), Reason::shutDown) && is(with(kFree, [](auto& s) { s.motion = 10104; }), Reason::shutDown));
static_assert(is(with(kFree, [](auto& s) { s.motion = 25200; }), Reason::holding) && is(with(kFree, [](auto& s) { s.motion = 9999; }), Reason::holding) &&
              is(with(kFree, [](auto& s) { s.motion = 10200; }), Reason::holding) && is(with(kFree, [](auto& s) { s.motion.reset(); }), Reason::holding));
static_assert(is(with(kFree, [](auto& s) { s.lockTarget.reset(); }), Reason::lockUnknown));
// The game's own choice for this update does not matter: the request is what makes it choose.
static_assert(is(with(kFree, [](auto& s) { s.turnToMove = uint8_t{0}; }), Reason::holding));
static_assert(is(with(kFree, [](auto& s) { s.turnToMove.reset(); }), Reason::holding));
// A target handle alone does not stop it (measured: with a handle held and no
// weapon firing the stock game still turns toward travel); one switch away.
static_assert(is(with(kFree, [](auto& s) { s.lockTarget = 0x1234; }), Reason::holding));
static_assert(is(with(kFree, [](auto& s) { s.lockTarget = 0x1234; }), Reason::targeted, {true}));
static_assert(is(kFree, Reason::holding, {true}));
// the game's own fixed lock: hands off. Not readable: hands off as well
static_assert(is(with(kFree, [](auto& s) { s.fixedLock = true; }), Reason::fixedLocked));
static_assert(is(with(kFree, [](auto& s) { s.fixedLock = true; }), Reason::holding, {false, true}));     // kFollowLocked: no exception
static_assert(is(with(kFree, [](auto& s) { s.fixedLock.reset(); }), Reason::fixedLockUnknown));
static_assert(is(with(kFree, [](auto& s) { s.fixedLock.reset(); }), Reason::fixedLockUnknown, {false, true}));
// the lock type override must be readable, and free or ours
constexpr Hold kOursType{kPlayer, 0, kLockType};
constexpr auto typed = [](int32_t n) { return with(kFree, [n](auto& s) { s.lockTypeNow = n; }); };
static_assert(is(with(kFree, [](auto& s) { s.lockType = 0; }), Reason::lockTypeUnknown));
static_assert(is(with(kFree, [](auto& s) { s.lockTypeNow.reset(); }), Reason::lockTypeUnknown));
static_assert(is(typed(mem::kLockTypeOverrideFixed), Reason::lockTypeForeign));             // 2, but not put there by us
static_assert(is(typed(mem::kLockTypeOverrideFixed), Reason::holding, {}, kOursType));      // ours
static_assert(is(typed(mem::kLockTypeOverrideFixed), Reason::lockTypeForeign, {}, {kNpc, 0, kLockType}));
static_assert(is(typed(mem::kLockTypeOverrideFixed), Reason::lockTypeForeign, {}, {kPlayer, 0, kLockType + 8}));
static_assert(is(typed(1), Reason::lockTypeForeign) && is(typed(3), Reason::lockTypeForeign) && is(typed(4), Reason::lockTypeForeign));
static_assert(is(typed(1), Reason::lockTypeForeign, {}, kOursType));                        // someone changed it under us
static_assert(is(typed(-1), Reason::lockTypeForeign));

constexpr bool plans(strafe::Sample s, Hold hold, Step step, int32_t value = 0, strafe::Policy p = {}) {
    const auto todo = strafe::plan(s, strafe::decide(s, p, hold), hold);
    return todo.step == step && (step == Step::none || step == Step::forget || todo.value == value);
}
constexpr Hold kOurs{kPlayer, kShoot};
constexpr auto counting = [](int32_t n) { return with(kFree, [n](auto& s) { s.requests = n; }); };
// in: once, on top of whatever the game itself holds
static_assert(plans(kFree, {}, Step::raise, 1));
static_assert(plans(counting(2), {}, Step::raise, 3));
static_assert(plans(counting(1), kOurs, Step::none));                 // ours alone
static_assert(plans(counting(3), kOurs, Step::none));                 // ours and two firing weapons
static_assert(plans(counting(0), kOurs, Step::restore, 1));           // module rebuilt in place
static_assert(plans(kFree, {kPlayer, kShoot2}, Step::raise, 1));      // new module: the old hold went with the old one
static_assert(plans(counting(1), {kNpc, kShoot}, Step::raise, 2));    // same address, another character
// out: exactly what went in, never below what the game holds itself
constexpr auto off = [](strafe::Sample s) { return with(s, [](auto& x) { x.enabled = false; }); };
static_assert(plans(off(counting(1)), kOurs, Step::release, 0));
static_assert(plans(off(counting(3)), kOurs, Step::release, 2));
static_assert(plans(off(counting(0)), kOurs, Step::forget));          // already gone: no -1
static_assert(plans(off(counting(-1)), kOurs, Step::forget));
static_assert(plans(off(counting(strafe::kMaxRequests + 1)), kOurs, Step::forget));
static_assert(plans(off(with(kFree, [](auto& s) { s.requests.reset(); })), kOurs, Step::forget));
static_assert(plans(off(counting(1)), {kPlayer, kShoot2}, Step::forget));  // not on this module: no write to it
static_assert(plans(off(counting(1)), {}, Step::none));
static_assert(plans(with(counting(1), [](auto& s) { s.riding = true; }), kOurs, Step::release, 0));
static_assert(plans(with(counting(1), [](auto& s) { s.padDriven = false; }), kOurs, Step::release, 0));
static_assert(plans(with(counting(2), [](auto& s) { s.lockTarget = 0x1234; }), kOurs, Step::release, 1, {true}));
static_assert(plans(with(counting(2), [](auto& s) { s.lockTarget = 0x1234; }), kOurs, Step::none));
// the shoot module is gone or is another class: nothing to write to
static_assert(plans(with(counting(1), [](auto& s) { s.shoot = 0; s.requests.reset(); }), kOurs, Step::forget));
// the lock type override: set once, cleared only where and while it is ours
using strafe::TypeStep;
constexpr bool typePlans(strafe::Sample s, Hold hold, TypeStep step) {
    return strafe::planType(s, strafe::decide(s, {}, hold), hold) == step;
}
static_assert(typePlans(kFree, {}, TypeStep::set));
static_assert(typePlans(kFree, kOursType, TypeStep::set));                                  // module rebuilt in place: back to 0
static_assert(typePlans(typed(2), kOursType, TypeStep::none));
static_assert(typePlans(off(typed(2)), kOursType, TypeStep::clear));
static_assert(typePlans(with(typed(2), [](auto& s) { s.fixedLock = true; }), kOursType, TypeStep::clear));
static_assert(typePlans(with(typed(2), [](auto& s) { s.riding = true; }), kOursType, TypeStep::clear));
static_assert(typePlans(off(typed(0)), kOursType, TypeStep::forget));                       // already gone: no write
static_assert(typePlans(typed(3), kOursType, TypeStep::forget));                            // changed under us: not ours to clear
static_assert(typePlans(off(typed(2)), {kPlayer, 0, kLockType + 8}, TypeStep::forget));     // not at this address
static_assert(typePlans(off(typed(2)), {kNpc, 0, kLockType}, TypeStep::forget));            // another character
static_assert(typePlans(off(with(typed(2), [](auto& s) { s.lockType = 0; s.lockTypeNow.reset(); })), kOursType, TypeStep::forget));
static_assert(typePlans(off(typed(2)), {}, TypeStep::none));
static_assert(typePlans(typed(2), {}, TypeStep::none));                                     // foreign 2: left alone

int versionCases() {
    auto m = world();
    CHECK(mem::supported(m) && strafe::hookable(m));
    for (const auto& s : mem::kSignatures)
        for (uint8_t i = 0; i < s.size; ++i) {
            auto other = world();
            other.set<uint8_t>(other.imageBase + s.rva + i, static_cast<uint8_t>(s.bytes[i] ^ 0x40));
            CHECK(!mem::supported(other) && !strafe::hookable(other));
        }
    for (const auto& s : strafe::kSignatures)
        for (uint8_t i = 0; i < s.size; ++i) {
            auto other = world();
            other.set<uint8_t>(other.imageBase + s.rva + i, static_cast<uint8_t>(s.bytes[i] ^ 0x40));
            CHECK(mem::supported(other) && !strafe::hookable(other));
        }
    {   // another build: a site is not mapped at all
        auto other = world();
        other.unmap(other.imageBase + mem::rva::SetTurnToMove);
        CHECK(!mem::supported(other) && !strafe::hookable(other));
    }
    {   // The ChrCtrl slot points elsewhere: our own hook after install, or another mod.
        // Other features keep working (mem::supported is code bytes only); a second install is refused.
        auto other = world();
        other.set<uintptr_t>(other.imageBase + mem::rva::ChrCtrlVtable + mem::off::Ctrl_VtPostModules, 0x7FF700001000ull);
        CHECK(mem::supported(other) && !strafe::hookable(other));
    }
    {   // the behaviour's lock type condition is not in row 35
        auto other = world();
        other.set<uintptr_t>(other.imageBase + mem::rva::BehaviourConditions + mem::kLockTypeConditionRow * 0x18, other.imageBase + 0x1000);
        CHECK(mem::supported(other) && !strafe::hookable(other));
        other.unmap(other.imageBase + mem::rva::BehaviourConditions);
        CHECK(!strafe::hookable(other));
    }
    {   // the pad controller's update is not the function that reads the flag
        auto other = world();
        other.set<uintptr_t>(other.imageBase + mem::rva::PadCtlVtable + mem::off::Ctl_VtUpdate, other.imageBase + 0x1000);
        CHECK(mem::supported(other) && !strafe::hookable(other));
        other.unmap(other.imageBase + mem::rva::PadCtlVtable);
        CHECK(!strafe::hookable(other));
    }
    {
        auto other = world();
        other.imageBase = 0;
        CHECK(!mem::supported(other) && !strafe::hookable(other));
    }
    return 0;
}

int resolverCases() {
    auto m = world();
    CHECK(mem::worldChrMan(m) == kWcm);
    CHECK(mem::localPlayer(m) == kPlayer);
    CHECK(mem::chrCtrl(m, kPlayer) == kCtrl);
    CHECK(mem::chrCtrl(m, kNpc) == kNpcCtrl);
    CHECK(mem::chrCtrl(m, 0) == 0);
    CHECK(mem::module(m, kPlayer, mem::off::Mod_Ride) == kRide);
    CHECK(mem::module(m, kPlayer, mem::off::Mod_Shoot) == kShoot && strafe::shootModule(m, kPlayer) == kShoot);
    CHECK(strafe::shootModule(m, kNpc) == 0 && strafe::shootModule(m, 0) == 0);
    {   // another class in the shoot slot is not a shoot module
        auto other = world();
        other.set<uintptr_t>(kShoot, other.imageBase + mem::rva::PadCtlVtable);
        CHECK(mem::module(other, kPlayer, mem::off::Mod_Shoot) == kShoot && strafe::shootModule(other, kPlayer) == 0);
    }
    CHECK(mem::module(m, kNpc, mem::off::Mod_Ride) == 0);
    const auto pose = mem::physicsPose(m, kPlayer);
    CHECK(pose && pose->orientation.y == -1 && pose->orientation.w == 0);
    CHECK(pose->position.x == 0.125f && pose->position.y == -2.5f && pose->position.z == 1.25f);
    CHECK(!mem::physicsPose(m, kNpc));
    CHECK(mem::lockTarget(m, kPlayer) == mem::kNoHandle);
    CHECK(!mem::lockTarget(m, 0));
    CHECK(!mem::lockTarget(m, 0x50000000));
    {   // the game's fixed lock test: manager -> aim camera -> byte
        auto other = world();
        CHECK(mem::fixedLock(other) == false);
        other.set<uint8_t>(kAimCam + mem::off::AimCam_FixedLock, 1);
        CHECK(mem::fixedLock(other) == true);
        other.set<uintptr_t>(kLockMgr + mem::off::LockMgr_AimCamera, 0);      // no camera: not locked, as in the game
        CHECK(mem::fixedLock(other) == false);
        other.set<uintptr_t>(kLockMgr + mem::off::LockMgr_AimCamera, 0x50000000);
        CHECK(!mem::fixedLock(other));
        other.set<uintptr_t>(other.imageBase + mem::rva::LockTgtMan, 0);      // title screen: no manager
        CHECK(!mem::fixedLock(other));
        other.unmap(other.imageBase + mem::rva::LockTgtMan);
        CHECK(!mem::fixedLock(other));
    }
    {   // title screen: no WorldChrMan
        auto other = world();
        other.set<uintptr_t>(other.imageBase + mem::rva::WorldChrMan, 0);
        CHECK(mem::worldChrMan(other) == 0 && mem::localPlayer(other) == 0);
    }
    {   // loading: no local player
        auto other = world();
        other.set<uintptr_t>(kWcm + mem::off::WCM_LocalPlayer, 0);
        CHECK(mem::localPlayer(other) == 0);
    }
    {   // something else in that slot
        auto other = world();
        other.set<uintptr_t>(kPlayer, other.imageBase + mem::rva::ChrCtrlVtable);
        CHECK(mem::localPlayer(other) == 0);
    }
    {   // misaligned and freed pointers
        auto other = world();
        other.set<uintptr_t>(kWcm + mem::off::WCM_LocalPlayer, kPlayer + 1);
        CHECK(mem::localPlayer(other) == 0);
        other.set<uintptr_t>(kWcm + mem::off::WCM_LocalPlayer, 0x50000000);
        CHECK(mem::localPlayer(other) == 0);
    }
    {   // which controller the game uses, and whether the pad drives it
        auto other = world();
        CHECK(mem::controller(other, kCtrl) == kPad && mem::padDriven(other, kCtrl) == true);
        CHECK(mem::controller(other, kNpcCtrl) == kNpcCtl && mem::padDriven(other, kNpcCtrl) == false);
        CHECK(mem::controller(other, 0) == 0 && !mem::padDriven(other, 0) && !mem::padDriven(other, 0x50000000));
        other.set<uintptr_t>(kCtrl + Ctrl_MoveCtrl, kGarageCtl);       // garage: base class
        CHECK(mem::controller(other, kCtrl) == kGarageCtl && mem::padDriven(other, kCtrl) == false);
        other.set<uintptr_t>(kCtrl + Ctrl_CtlOverride, kPad);          // the override wins
        CHECK(mem::controller(other, kCtrl) == kPad && mem::padDriven(other, kCtrl) == true);
        other.set<uintptr_t>(kCtrl + Ctrl_CtlOverride, kOtherPad);     // a pad controller owned by someone else
        CHECK(mem::padDriven(other, kCtrl) == false);
        other.set<uintptr_t>(kNpcCtrl + Ctrl_CtlOverride, kOtherPad);  // the game's "drive another character"
        CHECK(mem::controller(other, kNpcCtrl) == kOtherPad && mem::padDriven(other, kNpcCtrl) == true);
        other.set<uintptr_t>(kCtrl + Ctrl_CtlOverride, 0);
        other.set<uintptr_t>(kCtrl + Ctrl_MoveCtrl, 0);                // no controller at all
        CHECK(mem::controller(other, kCtrl) == 0 && mem::padDriven(other, kCtrl) == false);
        other.set<uintptr_t>(kCtrl + Ctrl_MoveCtrl, 0x50000000);       // freed
        CHECK(mem::controller(other, kCtrl) == 0x50000000 && !mem::padDriven(other, kCtrl));
        other.set<uintptr_t>(kCtrl + Ctrl_MoveCtrl, kPad + 4);         // not a pointer
        CHECK(mem::controller(other, kCtrl) == 0 && !mem::padDriven(other, kCtrl));
    }
    {   // ChrCtrl that belongs to someone else, or is another class
        auto other = world();
        other.set<uintptr_t>(kCtrl + Ctrl_Owner, kNpc);
        CHECK(mem::chrCtrl(other, kPlayer) == 0);
        other = world();
        other.set<uintptr_t>(kCtrl, other.imageBase + mem::rva::PlayerInsVtable);
        CHECK(mem::chrCtrl(other, kPlayer) == 0);
    }
    return 0;
}

int applyCases() {
    {   // movement states are read and counted, never written: 9 is the turn of a walk start
        auto m = world();
        strafe::State st;
        CHECK(strafe::apply(m, kCtrl, ready(st)).reason == Reason::holding && requests(m) == 1 && lockType(m) == 2);
        CHECK(st.counters.heldAnimTurn == 0 && st.counters.heldOtherState == 0);
        m.set<int32_t>(kMoveState + mem::off::MoveState_State, mem::kMoveStateAnimTurn);
        m.set<float>(kMoveState + mem::off::MoveState_Amount + 4, 0.5f);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding);
        CHECK(st.counters.heldAnimTurn == 1 && st.counters.heldOtherState == 0);
        m.set<int32_t>(kMoveState + mem::off::MoveState_State, 5);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding);
        CHECK(st.counters.heldAnimTurn == 1 && st.counters.heldOtherState == 1);
        m.set<int32_t>(kMoveState + mem::off::MoveState_Override, mem::kMoveStateAnimTurn);  // the override wins, as in the game
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding);
        CHECK(st.counters.heldAnimTurn == 2 && st.counters.heldOtherState == 1);
        m.set<int32_t>(kMoveState + mem::off::MoveState_Override, 0);
        m.set<int32_t>(kMoveState + mem::off::MoveState_State, 0);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding);
        CHECK(st.counters.heldAnimTurn == 2 && st.counters.heldOtherState == 1);
        CHECK(m.at<float>(kMoveState + mem::off::MoveState_Amount + 4) == 0.5f && wroteOnly(m, 1, 1) && requests(m) == 1);
        // The module is not there: all or nothing, so the request comes out as well. The old module is not written.
        m.set<uintptr_t>(kTable + mem::off::Mod_AimTurn, 0);
        m.set<int32_t>(kMoveState + mem::off::MoveState_State, mem::kMoveStateAnimTurn);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::lockTypeUnknown && requests(m) == 0 && holdsNothing(st));
        CHECK(lockType(m) == 2 && st.counters.typeForgotten == 1 && st.counters.heldAnimTurn == 2 && wroteOnly(m, 2, 1));
        // It is back with that value still in it, which is no longer ours: hands off.
        m.set<uintptr_t>(kTable + mem::off::Mod_AimTurn, kAimTurn);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::lockTypeForeign && requests(m) == 0 && lockType(m) == 2);
        // not holding (riding): not counted either
        m.set<int32_t>(kLockType, 0);
        m.set<int32_t>(kRideState + 0x50, 1);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::riding && requests(m) == 0 && lockType(m) == 0);
        CHECK(st.counters.heldAnimTurn == 2 && wroteOnly(m, 2, 1));
    }
    {   // free movement: the override and one request go in, nothing else is written, and both stay as they are
        auto m = world();
        strafe::State st;
        auto v = strafe::apply(m, kCtrl, ready(st));
        CHECK(v.decision == Decision::faceAim && v.reason == Reason::holding);
        CHECK(requests(m) == 1 && lockType(m) == mem::kLockTypeOverrideFixed && holds(st) && wroteOnly(m, 1, 1) && flag(m) == 1);
        // the override goes in before the request: the request is never in without it
        CHECK(m.writes.front() == std::pair<uintptr_t, size_t>(kLockType, 4));
        CHECK(st.counters.updates == 1 && st.counters.local == 1 && st.counters.raised == 1 && st.counters.writeFailed == 0);
        CHECK(st.counters.typeSet == 1 && st.counters.typeCleared == 0 && st.counters.typeForgotten == 0);
        CHECK(st.counters.heldTravel == 1 && st.counters.heldAim == 0);  // the game had decided before we came in
        CHECK(st.counters.lastReason == static_cast<uint8_t>(Reason::holding));
        for (int i = 0; i < 100; ++i) {
            m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 0);  // what the game now chooses
            v = strafe::apply(m, kCtrl, st);
            CHECK(v.reason == Reason::holding && requests(m) == 1);
        }
        CHECK(wroteOnly(m, 1, 1) && st.counters.raised == 1 && st.counters.typeSet == 1 && st.counters.heldAim == 100 &&
              st.counters.local == 101);
        // the game's own fixed lock comes on: both of ours come out, and go back in when it ends
        m.set<uint8_t>(kAimCam + mem::off::AimCam_FixedLock, 1);
        v = strafe::apply(m, kCtrl, st);
        CHECK(v.decision == Decision::native && v.reason == Reason::fixedLocked && requests(m) == 0 && lockType(m) == 0);
        CHECK(holdsNothing(st) && wroteOnly(m, 2, 2) && st.counters.released == 1 && st.counters.typeCleared == 1);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::fixedLocked && wroteOnly(m, 2, 2));
        m.set<uint8_t>(kAimCam + mem::off::AimCam_FixedLock, 0);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding && requests(m) == 1 && lockType(m) == 2 && holds(st));
        // the module was rebuilt in place (override back at 0): ours goes in again
        m.set<int32_t>(kLockType, 0);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding && lockType(m) == 2 && requests(m) == 1 && st.counters.typeSet == 3);
        // someone else changes the override while ours is in: everything of ours comes out, theirs stays
        m.set<int32_t>(kLockType, 4);
        v = strafe::apply(m, kCtrl, st);
        CHECK(v.reason == Reason::lockTypeForeign && lockType(m) == 4 && requests(m) == 0 && holdsNothing(st));
        CHECK(st.counters.typeForgotten == 1 && st.counters.released == 2);
    }
    struct Case { Reason reason; void (*change)(Fake&); bool nativeWhileTargeted; };
    const Case native[]{
        {Reason::riding, [](Fake& m) { m.set<int32_t>(kRideState + 0x50, 1); }, false},
        {Reason::rideUnknown, [](Fake& m) { m.unmap(kRideState); }, false},
        {Reason::rideUnknown, [](Fake& m) { m.set<uintptr_t>(kRide + mem::off::Ride_State, 0); }, false},
        // garage: base-class controller
        {Reason::notPadDriven, [](Fake& m) { m.set<uintptr_t>(kCtrl + Ctrl_MoveCtrl, kGarageCtl); }, false},
        {Reason::notPadDriven, [](Fake& m) { m.set<uintptr_t>(kCtrl + Ctrl_MoveCtrl, 0); }, false},
        {Reason::notPadDriven, [](Fake& m) { m.set<uintptr_t>(kCtrl + Ctrl_MoveCtrl, 0x50000000); }, false},
        {Reason::notPadDriven, [](Fake& m) { m.set<uintptr_t>(kCtrl + Ctrl_CtlOverride, kGarageCtl); }, false},
        {Reason::notPadDriven, [](Fake& m) { m.set<uintptr_t>(kCtrl + Ctrl_CtlOverride, kOtherPad); }, false},
        {Reason::notPadDriven, [](Fake& m) { m.set<uintptr_t>(kPad + mem::off::Ctl_Owner, kNpc); }, false},
        {Reason::shootUnknown, [](Fake& m) { m.set<uintptr_t>(kTable + mem::off::Mod_Shoot, 0); }, false},
        {Reason::shootUnknown, [](Fake& m) { m.set<uintptr_t>(kTable + mem::off::Mod_Shoot, 0x50000000); }, false},
        {Reason::shootUnknown, [](Fake& m) { m.set<uintptr_t>(kTable + mem::off::Mod_Shoot, kShoot + 4); }, false},
        {Reason::shootUnknown, [](Fake& m) { m.set<uintptr_t>(kShoot, m.imageBase + mem::rva::PadCtlVtable); }, false},
        {Reason::shootUnknown, [](Fake& m) { m.unmap(kTable); }, false},
        {Reason::shootUnknown, [](Fake& m) { m.set<uintptr_t>(kPlayer + Chr_Modules, 0); }, false},
        {Reason::countUnexpected, [](Fake& m) { m.set<int32_t>(kRequests, -1); }, false},
        {Reason::countUnexpected, [](Fake& m) { m.set<int32_t>(kRequests, 65); }, false},
        {Reason::countUnexpected, [](Fake& m) { m.set<int32_t>(kRequests, 0x3F800000); }, false},
        {Reason::targeted, [](Fake& m) { m.set<uint64_t>(kPlayer + Chr_LockTarget, 0x10FF0001ull); }, true},
        // the fixed lock (R3) is on, or cannot be read
        {Reason::fixedLocked, [](Fake& m) { m.set<uint8_t>(kAimCam + mem::off::AimCam_FixedLock, 1); }, false},
        {Reason::fixedLockUnknown, [](Fake& m) { m.unmap(kLockMgr); }, false},
        {Reason::fixedLockUnknown, [](Fake& m) { m.set<uintptr_t>(m.imageBase + mem::rva::LockTgtMan, 0); }, false},
        {Reason::fixedLockUnknown, [](Fake& m) { m.set<uintptr_t>(kLockMgr + mem::off::LockMgr_AimCamera, 0x50000000); }, false},
        {Reason::fixedLockUnknown, [](Fake& m) { m.set<uintptr_t>(kLockMgr + mem::off::LockMgr_AimCamera, kAimCam + 4); }, false},
        // the lock type override is not there, or holds a value that is not ours
        {Reason::lockTypeUnknown, [](Fake& m) { m.set<uintptr_t>(kTable + mem::off::Mod_AimTurn, 0); }, false},
        {Reason::lockTypeUnknown, [](Fake& m) { m.set<uintptr_t>(kTable + mem::off::Mod_AimTurn, 0x50000000); }, false},
        {Reason::lockTypeForeign, [](Fake& m) { m.set<int32_t>(kLockType, 1); }, false},
        {Reason::lockTypeForeign, [](Fake& m) { m.set<int32_t>(kLockType, mem::kLockTypeOverrideFixed); }, false},
        {Reason::lockTypeForeign, [](Fake& m) { m.set<int32_t>(kLockType, 4); }, false},
    };
    for (const auto& c : native) {
        auto m = world();
        c.change(m);
        strafe::State st;
        st.nativeWhileTargeted = c.nativeWhileTargeted;
        const auto v = strafe::apply(m, kCtrl, ready(st));
        if (v.decision != Decision::native || v.reason != c.reason || !m.writes.empty() || !holdsNothing(st)) {
            std::printf("FAIL native case %s got %s\n", strafe::name(c.reason), strafe::name(v.reason));
            return 1;
        }
        CHECK(st.counters.raised == 0 && st.counters.local == 1 && flag(m) == 1);
    }
    {   // no aim camera at all is "no fixed lock", as in the game's own test
        auto m = world();
        m.set<uintptr_t>(kLockMgr + mem::off::LockMgr_AimCamera, 0);
        strafe::State st;
        CHECK(strafe::apply(m, kCtrl, ready(st)).reason == Reason::holding && requests(m) == 1 && lockType(m) == 2);
    }
    {   // no ride module at all is "not riding"
        auto m = world();
        m.set<uintptr_t>(kTable + mem::off::Mod_Ride, 0);
        strafe::State st;
        CHECK(strafe::apply(m, kCtrl, ready(st)).reason == Reason::holding && requests(m) == 1);
    }
    {   // a target handle with no weapon firing: stock turns toward travel there, so ours goes in by default
        auto m = world();
        m.set<uint64_t>(kPlayer + Chr_LockTarget, 0x10FF0001ull);
        strafe::State st;
        CHECK(strafe::apply(m, kCtrl, ready(st)).reason == Reason::holding && requests(m) == 1);
    }
    {   // every other character keeps the native rule, even one the pad drives
        auto m = world();
        m.set<uintptr_t>(kNpc + Chr_Modules, kTable);  // worst case: it even shares the module table
        strafe::State st;
        auto v = strafe::apply(m, kNpcCtrl, ready(st));
        CHECK(v.reason == Reason::notLocal && m.writes.empty() && requests(m) == 0 && holdsNothing(st));
        m.set<uintptr_t>(kNpcCtrl + Ctrl_CtlOverride, kOtherPad);
        v = strafe::apply(m, kNpcCtrl, st);
        CHECK(v.reason == Reason::notLocal && m.writes.empty() && requests(m) == 0);
        m.set<uintptr_t>(kNpcCtrl + Ctrl_CtlOverride, 0);
        CHECK(st.counters.updates == 2 && st.counters.local == 0);
        for (const uintptr_t bad : {uintptr_t{0}, uintptr_t{0x1234}, kCtrl + 1, uintptr_t{0x50000000}, kPlayer, ~uintptr_t{0}}) {
            CHECK(strafe::apply(m, bad, st).reason == Reason::notLocal);
            CHECK(m.writes.empty());
        }
        // ... and their updates never take ours out again
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding && requests(m) == 1 && holds(st));
        CHECK(strafe::apply(m, kNpcCtrl, st).reason == Reason::notLocal && requests(m) == 1 && holds(st));
        CHECK(strafe::apply(m, 0, st).reason == Reason::notLocal && requests(m) == 1 && holds(st));
    }
    {   // the local player's slot holds a ChrCtrl whose owner is someone else
        auto m = world();
        m.set<uintptr_t>(kCtrl + Ctrl_Owner, kNpc);
        strafe::State st;
        CHECK(strafe::apply(m, kCtrl, ready(st)).reason == Reason::notLocal && m.writes.empty());
    }
    {   // unsupported build and the feature switch: no write happens
        auto m = world();
        strafe::State st;
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::unsupported && m.writes.empty());
        st.supported = true;
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::disabled && m.writes.empty() && requests(m) == 0);
        CHECK(st.counters.updates == 2 && st.counters.local == 0);
    }
    {   // the override cannot be written: nothing goes in, the request least of all
        auto m = world();
        m.blocks[kAimTurn].writable = false;
        strafe::State st;
        const auto v = strafe::apply(m, kCtrl, ready(st));
        CHECK(v.decision == Decision::native && v.reason == Reason::lockTypeUnknown);
        CHECK(requests(m) == 0 && lockType(m) == 0 && holdsNothing(st) && m.writes.empty());
        CHECK(st.counters.writeFailed == 1 && st.counters.raised == 0 && st.counters.typeSet == 0);
    }
    {   // the request cannot be written: counted, reported native. The override alone is in (the strafe
        // walk without the extra turn request, which is harmless), and the request is tried again.
        auto m = world();
        m.blocks[kShoot].writable = false;
        strafe::State st;
        auto v = strafe::apply(m, kCtrl, ready(st));
        CHECK(v.decision == Decision::native && v.reason == Reason::countUnknown);
        CHECK(requests(m) == 0 && lockType(m) == 2 && st.heldShoot == 0 && st.heldLockType == kLockType && st.heldPlayer == kPlayer);
        CHECK(st.counters.writeFailed == 1 && st.counters.raised == 0 && st.counters.typeSet == 1);
        m.blocks[kShoot].writable = true;
        v = strafe::apply(m, kCtrl, st);
        CHECK(v.reason == Reason::holding && requests(m) == 1 && holds(st) && st.counters.typeSet == 1);
        // and it all comes out together
        st.enabled = false;
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::disabled && requests(m) == 0 && lockType(m) == 0 && holdsNothing(st));
    }
    {   // observer for other workstreams: local player only, also while the feature is off
        static uintptr_t seenPlayer, seenCtrl;
        static int calls;
        seenPlayer = seenCtrl = 0;
        calls = 0;
        auto m = world();
        strafe::State st;
        ready(st, false).observer = [](uintptr_t player, uintptr_t ctrl) { seenPlayer = player; seenCtrl = ctrl; ++calls; };
        CHECK(strafe::apply(m, kNpcCtrl, st).reason == Reason::notLocal && calls == 0);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::disabled);
        CHECK(calls == 1 && seenPlayer == kPlayer && seenCtrl == kCtrl && m.writes.empty() && requests(m) == 0);
        st.enabled = true;
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding && calls == 2 && requests(m) == 1);
    }
    return 0;
}

// The game's own +1 / -1 (firing weapons) around ours, over a mission. `game`
// is what the game alone holds; the counter must always be game + ours, and
// must be exactly game again once ours is out.
int sequenceCases() {
    auto m = world();
    strafe::State st;
    ready(st);
    int32_t game = 0;
    const auto update = [&](Reason expect, int32_t ours) {
        const auto v = strafe::apply(m, kCtrl, st);
        if (v.reason != expect || requests(m) != game + ours || (ours ? !holds(st) : !holdsNothing(st))) {
            std::printf("FAIL sequence: %s (want %s), counter %d, game %d, ours %d\n", strafe::name(v.reason),
                        strafe::name(expect), requests(m), game, ours);
            return false;
        }
        return true;
    };
    const auto gameAdds = [&](int32_t d) { game += d; m.set<int32_t>(kRequests, requests(m) + d); };
    CHECK(update(Reason::holding, 1));
    CHECK(update(Reason::holding, 1));
    gameAdds(+1);                                   // right arm fires
    CHECK(update(Reason::holding, 1));
    gameAdds(+1);                                   // left arm too
    CHECK(update(Reason::holding, 1) && requests(m) == 3);
    gameAdds(-1);
    gameAdds(-1);                                   // both stop: ours keeps the body on the aim
    CHECK(update(Reason::holding, 1) && requests(m) == 1);
    m.set<int32_t>(kRideState + 0x50, 1);           // riding: ours comes out, the game's stay
    gameAdds(+1);
    CHECK(update(Reason::riding, 0) && requests(m) == 1);
    CHECK(update(Reason::riding, 0));
    m.set<int32_t>(kRideState + 0x50, 0);
    CHECK(update(Reason::holding, 1) && requests(m) == 2);
    gameAdds(-1);
    m.set<uintptr_t>(kCtrl + Ctrl_MoveCtrl, kGarageCtl);   // back in the garage
    CHECK(update(Reason::notPadDriven, 0) && requests(m) == 0);
    m.set<uintptr_t>(kCtrl + Ctrl_MoveCtrl, kPad);
    CHECK(update(Reason::holding, 1));
    // The switch goes off while a weapon fires: only ours comes out, once.
    gameAdds(+1);
    st.enabled = false;
    CHECK(update(Reason::disabled, 0) && requests(m) == 1);
    m.writes.clear();
    CHECK(update(Reason::disabled, 0) && m.writes.empty());
    gameAdds(-1);
    st.enabled = true;
    CHECK(update(Reason::holding, 1) && requests(m) == 1);
    CHECK(st.counters.raised == 4 && st.counters.released == 3 && st.counters.forgotten == 0 && st.counters.restored == 0);
    CHECK(st.counters.typeSet == 4 && st.counters.typeCleared == 3 && st.counters.typeForgotten == 0 && lockType(m) == 2);

    // Next mission: a new shoot module. Ours went away with the old one: nothing is written to the old
    // address, a fresh request goes into the new one.
    m.set<int32_t>(kRequests, 7);                   // the old memory now belongs to something else
    m.set<uintptr_t>(kTable + mem::off::Mod_Shoot, kShoot2);
    m.writes.clear();
    auto v = strafe::apply(m, kCtrl, st);
    CHECK(v.reason == Reason::holding && requests(m, kShoot2) == 1 && requests(m) == 7 && holds(st, kShoot2));
    CHECK(wroteOnly(m, 1, 0, kShoot2) && st.counters.raised == 5 && st.counters.typeSet == 4);
    // The same address is reused for the next module (counter starts at 0 again): ours is put back.
    m.set<int32_t>(kShoot2 + mem::off::Shoot_ActiveCount, 0);
    v = strafe::apply(m, kCtrl, st);
    CHECK(v.reason == Reason::holding && requests(m, kShoot2) == 1 && st.counters.restored == 1);
    // The shoot module disappears while ours is in (loading): the request is forgotten without a
    // write, the override (its module is still there) is cleared.
    m.set<uintptr_t>(kTable + mem::off::Mod_Shoot, 0);
    m.writes.clear();
    v = strafe::apply(m, kCtrl, st);
    CHECK(v.reason == Reason::shootUnknown && wroteOnly(m, 0, 1, kShoot2) && holdsNothing(st) && st.counters.forgotten == 1);
    CHECK(requests(m, kShoot2) == 1 && lockType(m) == 0 && st.counters.typeCleared == 4);

    // release(): from another thread, at unload
    m.set<uintptr_t>(kTable + mem::off::Mod_Shoot, kShoot);
    m.set<int32_t>(kRequests, 2);
    CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding && requests(m) == 3 && holds(st));
    CHECK(lockType(m) == 2);
    CHECK(strafe::release(m, st) && requests(m) == 2 && lockType(m) == 0 && holdsNothing(st));
    CHECK(!strafe::release(m, st) && requests(m) == 2);                       // only once
    CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding && requests(m) == 3);
    m.set<uintptr_t>(kWcm + mem::off::WCM_LocalPlayer, 0);                    // the player is gone
    CHECK(!strafe::release(m, st) && requests(m) == 3 && lockType(m) == 2 && holdsNothing(st));
    m.set<uintptr_t>(kWcm + mem::off::WCM_LocalPlayer, kPlayer);
    st.heldPlayer = kPlayer;
    st.heldShoot = kShoot;
    m.set<int32_t>(kRequests, 0);                                             // nothing left to take out
    CHECK(!strafe::release(m, st) && requests(m) == 0 && holdsNothing(st));
    // the override alone, and only while the value is still ours
    st.heldPlayer = kPlayer;
    st.heldLockType = kLockType;
    CHECK(lockType(m) == 2 && strafe::release(m, st) && lockType(m) == 0 && holdsNothing(st));
    st.heldPlayer = kPlayer;
    st.heldLockType = kLockType;
    m.set<int32_t>(kLockType, 3);
    const auto forgotten = st.counters.typeForgotten.load();
    CHECK(!strafe::release(m, st) && lockType(m) == 3 && holdsNothing(st) && st.counters.typeForgotten == forgotten + 1);
    st.heldPlayer = kPlayer;
    st.heldLockType = kLockType + 8;                                          // not where the module is now
    m.set<int32_t>(kLockType, 2);
    CHECK(!strafe::release(m, st) && lockType(m) == 2 && holdsNothing(st));
    return 0;
}

// The real in-process accessor, on this test process.
uint32_t gInImage = 0x11223344;
int processCases() {
    const auto& m = mem::process();
    CHECK(m.base() == reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
    uint32_t local = 5, out = 0;
    CHECK(mem::get(m, reinterpret_cast<uintptr_t>(&local), out) && out == 5);
    CHECK(mem::put<uint32_t>(m, reinterpret_cast<uintptr_t>(&local), 9) && local == 9);
    // unmapped memory: a failed copy, not a crash
    const auto hole = reinterpret_cast<uintptr_t>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE, PAGE_NOACCESS));
    CHECK(hole && !mem::get(m, hole, out) && !mem::put<uint32_t>(m, hole, 1));
    CHECK(!mem::get(m, 0, out) && !mem::get(m, 0x1000, out) && mem::ptr(m, hole) == 0);
    // read-only heap page: refused without changing protection
    const auto page = static_cast<uint32_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    CHECK(page);
    *page = 7;
    DWORD old{};
    CHECK(VirtualProtect(page, 0x1000, PAGE_READONLY, &old));
    CHECK(!mem::put<uint32_t>(m, reinterpret_cast<uintptr_t>(page), 8) && *page == 7);
    MEMORY_BASIC_INFORMATION info{};
    CHECK(VirtualQuery(page, &info, sizeof(info)) && info.Protect == PAGE_READONLY);
    // the image is never written, writable section or not
    const auto global = reinterpret_cast<uintptr_t>(&gInImage);
    CHECK(global >= m.base() && global < m.base() + mem::ProcessMemory::imageSize());
    CHECK(mem::get(m, global, out) && out == 0x11223344);
    CHECK(!mem::put<uint32_t>(m, global, 1) && gInImage == 0x11223344);
    // this process is not AC6 1.09: nothing is installed, nothing is held
    CHECK(!mem::supported(m));
    CHECK(strafe::install() == strafe::Install::unsupported);
    CHECK(!strafe::state().supported && !strafe::enabled());
    VirtualFree(reinterpret_cast<void*>(hole), 0, MEM_RELEASE);
    VirtualFree(page, 0, MEM_RELEASE);
    return 0;
}

// ---- turning at rest
using strafe::RestMode;
constexpr strafe::Verdict kHolding{Decision::faceAim, Reason::holding};
constexpr Hold kBoth{kPlayer, kShoot, kLockType};
// Standing with both values in, the game chose "face the aim", the aim is a quarter turn to the left of the
// body (yaw 0 -> 1.5), the animation holds the turn speed at 0, nothing is waiting in the turn module.
constexpr strafe::Sample kStanding = with(kFree, [](auto& s) { s.turnToMove = uint8_t{0}; s.requests = 1; s.lockTypeNow = 2; });
constexpr strafe::RestSample with(strafe::RestSample r, auto change) { change(r); return r; }
constexpr strafe::RestSample kQuarter{kTurn, 0.f, 1.5f, 360.f, 0.f, 0.f, uint8_t{0}, uint8_t{0}};
constexpr strafe::RestPolicy kRest{RestMode::requestAndSpeed, 0.f, false, false};
constexpr strafe::RestPlan rest(strafe::RestSample r, strafe::RestPolicy p = kRest, strafe::Sample s = kStanding,
                                strafe::Verdict v = kHolding, Hold h = kBoth, strafe::RestMemo memo = {}) {
    return strafe::planRest(s, r, v, h, p, memo);
}
constexpr bool nothing(strafe::RestPlan p) { return !p.request && !p.speed && !p.drop && !p.foreign && !p.settle; }
static_assert(strafe::wrapPi(0.25f) == 0.25f && strafe::wrapPi(4.f) < -2.28f && strafe::wrapPi(4.f) > -2.29f);
static_assert(strafe::wrapPi(-4.f) > 2.28f && strafe::wrapPi(1e9f) == 0.f && strafe::wrapPi(std::numeric_limits<float>::quiet_NaN()) == 0.f);
// the full plan: the aim's yaw as the request, the game's own base speed as the one-shot
static_assert(rest(kQuarter).request && rest(kQuarter).yaw == 1.5f && rest(kQuarter).speed && rest(kQuarter).degPerSecond == 360.f);
static_assert(!rest(kQuarter).drop && !rest(kQuarter).foreign);
// off, not holding, only one of ours in, the game chose "turn toward travel", no turn module: nothing
static_assert(nothing(rest(kQuarter, {RestMode::off, 0.f, false, false})));
static_assert(nothing(rest(kQuarter, kRest, kStanding, {Decision::native, Reason::fixedLocked})));
static_assert(nothing(rest(kQuarter, kRest, kStanding, kHolding, Hold{kPlayer, kShoot, 0})));
static_assert(nothing(rest(kQuarter, kRest, kStanding, kHolding, Hold{kPlayer, 0, kLockType})));
static_assert(nothing(rest(kQuarter, kRest, with(kStanding, [](auto& s) { s.turnToMove = uint8_t{1}; }))));
static_assert(nothing(rest(kQuarter, kRest, with(kStanding, [](auto& s) { s.turnToMove.reset(); }))));
static_assert(nothing(rest(with(kQuarter, [](auto& r) { r.turn = 0; }))));
// the wind-up of an assault boost is the game's: nothing is asked, given or stopped, and what still waits is taken back
constexpr strafe::Sample kWindUp = with(kStanding, [](auto& s) { s.motion = 26800; });
static_assert(nothing(rest(kQuarter, kRest, kWindUp)) && !rest(kQuarter, kRest, kWindUp).active);
static_assert(nothing(rest(kQuarter, kRest, with(kStanding, [](auto& s) { s.motion = 126800; }))));
static_assert(nothing(rest(kQuarter, {RestMode::requestAndSpeed, 0.f, true, true}, kWindUp)));
static_assert(rest(with(kQuarter, [](auto& r) { r.requestOn = uint8_t{1}; r.requestYaw = 1.25f; }), kRest, kWindUp, kHolding, kBoth, {kTurn, 1.25f}).drop);
static_assert(rest(kQuarter, kRest, with(kStanding, [](auto& s) { s.motion = 26820; })).request && rest(kQuarter, kRest, with(kStanding, [](auto& s) { s.motion = 26801; })).request);
// so is the turn of a blade that is raised, whatever motion is read then
constexpr strafe::RestSample kRaised = with(kQuarter, [](auto& r) { r.baseSpeed = 1500.f; });
static_assert(nothing(rest(kRaised, kRest, with(kStanding, [](auto& s) { s.motion = std::nullopt; }))) && nothing(rest(kRaised)));
static_assert(rest(with(kRaised, [](auto& r) { r.requestOn = uint8_t{1}; r.requestYaw = 1.25f; }), kRest, kStanding, kHolding, kBoth, {kTurn, 1.25f}).drop);
static_assert(rest(with(kQuarter, [](auto& r) { r.baseSpeed = 1200.f; })).request);  // turning on the spot is not a blade
// ... unless it is the sideways-walk state that stays behind after a walk, in a row that cannot turn (measured with a
// real camera turn right after walking: +0x255 = 1, state 1, base speed 0, no animation speed)
constexpr strafe::Sample kAfterWalk = with(kStanding, [](auto& s) { s.turnToMove = uint8_t{1}; s.moveState = 1; });
constexpr strafe::RestSample kStopped = with(kQuarter, [](auto& r) { r.baseSpeed = 0.f; r.animSpeed = -1.f; });
static_assert(rest(kStopped, kRest, kAfterWalk).request && rest(kStopped, kRest, kAfterWalk).speed &&
              rest(kStopped, kRest, kAfterWalk).degPerSecond == strafe::kRestDefaultSpeed);
static_assert(nothing(rest(kQuarter, kRest, kAfterWalk)));  // walking: the row turns by itself
static_assert(nothing(rest(with(kStopped, [](auto& r) { r.baseSpeed.reset(); }), kRest, kAfterWalk)));
static_assert(nothing(rest(kStopped, kRest, with(kAfterWalk, [](auto& s) { s.moveState = 4; }))));  // the peak of a quick boost
static_assert(nothing(rest(kStopped, kRest, with(kAfterWalk, [](auto& s) { s.moveState = 9; }))));
static_assert(nothing(rest(kStopped, kRest, with(kAfterWalk, [](auto& s) { s.moveState = 0; }))));
static_assert(nothing(rest(kStopped, kRest, with(kAfterWalk, [](auto& s) { s.moveState.reset(); }))));
static_assert(nothing(rest(kStopped, kRest, kAfterWalk, {Decision::native, Reason::fixedLocked})));
// facing the aim with a turning speed left over (309 degrees per second in a mission): put to 0, nothing else
constexpr strafe::RestSample kArrived = with(kStopped, [](auto& r) { r.bodyYaw = 1.5f; r.accel = 999999.f; r.velocity = -5.4f; });
constexpr bool settlesOnly(strafe::RestPlan p) { return p.settle && !p.request && !p.speed && !p.drop && !p.foreign; }
static_assert(settlesOnly(rest(kArrived)) && settlesOnly(rest(kArrived, kRest, kAfterWalk)));
static_assert(settlesOnly(rest(with(kArrived, [](auto& r) { r.velocity = 3.5f; }))));
static_assert(nothing(rest(with(kArrived, [](auto& r) { r.velocity = 0.f; }))));
static_assert(nothing(rest(with(kArrived, [](auto& r) { r.velocity.reset(); }))));
static_assert(nothing(rest(with(kArrived, [](auto& r) { r.velocity = std::numeric_limits<float>::quiet_NaN(); }))));
static_assert(nothing(rest(with(kArrived, [](auto& r) { r.accel = 450.f; }))));  // boosting: a real, slowing turn
static_assert(nothing(rest(with(kArrived, [](auto& r) { r.accel.reset(); }))));
static_assert(!rest(with(kArrived, [](auto& r) { r.bodyYaw = 1.4f; })).settle);  // still turning
static_assert(!rest(with(kArrived, [](auto& r) { r.requestOn = uint8_t{1}; r.requestYaw = 0.3f; })).settle);
static_assert(nothing(rest(kArrived, {RestMode::off, 0.f, false, false})));
static_assert(nothing(rest(kArrived, kRest, kStanding, {Decision::native, Reason::fixedLocked})));
static_assert(nothing(rest(kArrived, kRest, kStanding, kHolding, Hold{kPlayer, kShoot, 0})));
// the last update of a walk (its row still turns, the state is back to 0) counts too; walking on does not
constexpr strafe::RestSample kWalkRow = with(kArrived, [](auto& r) { r.baseSpeed = 360.f; r.accel = 9999999.f; });
static_assert(settlesOnly(rest(kWalkRow, kRest, with(kAfterWalk, [](auto& s) { s.moveNow = 0; }))));
static_assert(nothing(rest(kWalkRow, kRest, with(kAfterWalk, [](auto& s) { s.moveNow = 1; }))));
static_assert(nothing(rest(kWalkRow, kRest, kAfterWalk)));
static_assert(nothing(rest(kWalkRow, kRest, with(kAfterWalk, [](auto& s) { s.moveNow = 0; s.moveState = 4; }))));
// ... and while the camera was turning the body has not taken this update's turn yet: the aim is asked for, with the
// speed of the walk, so that the next update can stop there. Not over an animation's own speed or a boost's limit.
constexpr strafe::Sample kWalkEnd = with(kAfterWalk, [](auto& s) { s.moveNow = 0; });
constexpr strafe::RestSample kWalkTurning = with(kWalkRow, [](auto& r) { r.bodyYaw = 1.4f; });
static_assert(rest(kWalkTurning, kRest, kWalkEnd).request && rest(kWalkTurning, kRest, kWalkEnd).yaw == 1.5f);
static_assert(rest(kWalkTurning, kRest, kWalkEnd).speed && rest(kWalkTurning, kRest, kWalkEnd).degPerSecond == 360.f);
static_assert(!rest(kWalkTurning, kRest, kWalkEnd).settle);
static_assert(nothing(rest(kWalkTurning, kRest, with(kWalkEnd, [](auto& s) { s.moveNow = 1; }))));
static_assert(!rest(with(kWalkTurning, [](auto& r) { r.animSpeed = 15.f; }), kRest, kWalkEnd).speed);
static_assert(nothing(rest(with(kWalkTurning, [](auto& r) { r.accel = 450.f; }), kRest, kWalkEnd)));
static_assert(nothing(rest(kWalkTurning, kRest, kWalkEnd, {Decision::native, Reason::fixedLocked})));
// ... or every movement state is allowed
static_assert(rest(kQuarter, {RestMode::requestAndSpeed, 0.f, true, false},
                   with(kStanding, [](auto& s) { s.turnToMove = uint8_t{1}; })).request);
// An animation that holds the turn at 0: overruled where the AC stands or moves about (kQuarter is one), not where the animation
// carries or plants the body, also not in a row that cannot turn. The aim is asked for all the same: the turn begins with the next motion.
constexpr bool turnsIn(int32_t motion, strafe::RestSample r = kQuarter) { return rest(r, kRest, with(kStanding, [=](auto& s) { s.motion = motion; })).speed; }
static_assert(turnsIn(0) && turnsIn(10) && turnsIn(24010) && turnsIn(22550) && turnsIn(25200) && turnsIn(26830) && turnsIn(28210) && turnsIn(127000));
static_assert(!turnsIn(6000) && !turnsIn(6010) && !turnsIn(106010) && !turnsIn(92) && !turnsIn(100092));  // a hit; a blade or a stance
// a blade and a stance are the game's altogether: no request either, one of ours that still waits is taken back, a leftover speed stays
constexpr strafe::Sample kBlade = with(kStanding, [](auto& s) { s.motion = 100092; });
static_assert(nothing(rest(kQuarter, kRest, kBlade)) && nothing(rest(with(kQuarter, [](auto& r) { r.animSpeed = 180.f; }), kRest, with(kStanding, [](auto& s) { s.motion = 92; }))));
constexpr strafe::RestSample kOursWaits = with(kQuarter, [](auto& r) { r.requestOn = uint8_t{1}; r.requestYaw = 1.25f; });
static_assert(rest(kOursWaits, kRest, kBlade, kHolding, kBoth, {kTurn, 1.25f}).drop && !rest(kOursWaits, kRest, kBlade, kHolding, kBoth, {kTurn, 1.25f}).request);
static_assert(rest(kQuarter, kRest, with(kStanding, [](auto& s) { s.motion = 10; })).request && rest(kQuarter, kRest, with(kStanding, [](auto& s) { s.motion = 6000; })).request);
static_assert(!turnsIn(4200) && !turnsIn(4210) && !turnsIn(5200) && !turnsIn(105000) && !turnsIn(10200) && !turnsIn(30030) && !turnsIn(39001) && !turnsIn(40100) && !turnsIn(50110) && !turnsIn(80000));
static_assert(rest(kQuarter, kRest, with(kStanding, [](auto& s) { s.motion = 5200; })).request);
constexpr strafe::RestSample kPlanted = with(kQuarter, [](auto& r) { r.baseSpeed = 0.f; });
static_assert(turnsIn(24010, kPlanted) && !turnsIn(5200, kPlanted) && turnsIn(50000, with(kPlanted, [](auto& r) { r.animSpeed = -1.f; })));
// already on the aim (also across the +-pi seam): nothing
static_assert(nothing(rest(with(kQuarter, [](auto& r) { r.bodyYaw = 1.4995f; }))));
static_assert(nothing(rest(with(kQuarter, [](auto& r) { r.bodyYaw = -3.1413f; r.aimYaw = 3.1413f; }))));
static_assert(rest(with(kQuarter, [](auto& r) { r.bodyYaw = 1.498f; })).request);
// an aim yaw of exactly 0 would read as "no request": nudged
static_assert(rest(with(kQuarter, [](auto& r) { r.bodyYaw = 1.f; r.aimYaw = 0.f; })).yaw == 1e-6f);
// body, aim or the request byte unreadable: nothing
static_assert(nothing(rest(with(kQuarter, [](auto& r) { r.bodyYaw.reset(); }))));
static_assert(nothing(rest(with(kQuarter, [](auto& r) { r.aimYaw.reset(); }))));
static_assert(nothing(rest(with(kQuarter, [](auto& r) { r.requestOn.reset(); }))));
// the speed: only where the animation holds it at 0, never over a waiting one-shot, never out of range
static_assert(rest(with(kQuarter, [](auto& r) { r.animSpeed = -1.f; })).request && !rest(with(kQuarter, [](auto& r) { r.animSpeed = -1.f; })).speed);
static_assert(!rest(with(kQuarter, [](auto& r) { r.animSpeed = 90.f; })).speed);
static_assert(!rest(with(kQuarter, [](auto& r) { r.animSpeed.reset(); })).speed);
static_assert(rest(with(kQuarter, [](auto& r) { r.animSpeed = -1.f; }), {RestMode::requestAndSpeed, 0.f, false, true}).speed);
static_assert(!rest(with(kQuarter, [](auto& r) { r.oneShotOn = uint8_t{1}; })).speed);
static_assert(!rest(with(kQuarter, [](auto& r) { r.oneShotOn.reset(); })).speed);
static_assert(!rest(with(kQuarter, [](auto& r) { r.baseSpeed.reset(); })).speed);
// a mission at rest: the standing state's row has base speed 0 and no animation speed (-1)
constexpr strafe::RestSample kMissionRest = with(kQuarter, [](auto& r) { r.baseSpeed = 0.f; r.animSpeed = -1.f; });
static_assert(rest(kMissionRest).request && rest(kMissionRest).speed && rest(kMissionRest).degPerSecond == strafe::kRestDefaultSpeed);
static_assert(rest(kMissionRest, {RestMode::requestAndSpeed, 120.f, false, false}).degPerSecond == 120.f);
static_assert(rest(kMissionRest, {RestMode::speedOnly, 0.f, false, false}).speed && !rest(kMissionRest, {RestMode::requestOnly, 0.f, false, false}).speed);
static_assert(rest(with(kMissionRest, [](auto& r) { r.baseSpeed = 0.5f; })).speed);
static_assert(!rest(with(kMissionRest, [](auto& r) { r.baseSpeed = -1.f; })).speed);
static_assert(!rest(with(kMissionRest, [](auto& r) { r.baseSpeed = std::numeric_limits<float>::quiet_NaN(); })).speed);
static_assert(!rest(with(kMissionRest, [](auto& r) { r.oneShotOn = uint8_t{1}; })).speed);
// within the dead zone nothing is written there either
static_assert(nothing(rest(with(kMissionRest, [](auto& r) { r.bodyYaw = 1.4995f; }))));
static_assert(!rest(with(kQuarter, [](auto& r) { r.baseSpeed = 1e6f; })).speed);
static_assert(rest(kQuarter, {RestMode::requestAndSpeed, 120.f, false, false}).degPerSecond == 120.f);
// the other two modes
static_assert(rest(kQuarter, {RestMode::requestOnly, 0.f, false, false}).request && !rest(kQuarter, {RestMode::requestOnly, 0.f, false, false}).speed);
static_assert(!rest(kQuarter, {RestMode::speedOnly, 0.f, false, false}).request && rest(kQuarter, {RestMode::speedOnly, 0.f, false, false}).speed);
// a waiting request: ours is rewritten, one that is not ours stops everything
constexpr strafe::RestSample kWaiting = with(kQuarter, [](auto& r) { r.requestOn = uint8_t{1}; r.requestYaw = 1.25f; });
static_assert(rest(kWaiting).foreign && !rest(kWaiting).request && !rest(kWaiting).speed && !rest(kWaiting).drop);
static_assert(rest(kWaiting, kRest, kStanding, kHolding, kBoth, {kTurn, 1.25f}).request);
static_assert(rest(kWaiting, kRest, kStanding, kHolding, kBoth, {kTurn, 1.5f}).foreign);
static_assert(rest(kWaiting, kRest, kStanding, kHolding, kBoth, {kTurn + 8, 1.25f}).foreign);
// ours is taken back as soon as it is no longer wanted; one that is not ours is never touched
static_assert(rest(kWaiting, kRest, kStanding, {Decision::native, Reason::fixedLocked}, kBoth, {kTurn, 1.25f}).drop);
static_assert(rest(kWaiting, {RestMode::off, 0.f, false, false}, kStanding, kHolding, kBoth, {kTurn, 1.25f}).drop);
static_assert(rest(with(kWaiting, [](auto& r) { r.bodyYaw = 1.5f; }), kRest, kStanding, kHolding, kBoth, {kTurn, 1.25f}).drop);
static_assert(nothing(rest(kWaiting, kRest, kStanding, {Decision::native, Reason::fixedLocked})));

// ---- turning while boosting (planFollow)
// Boosting to the side while the camera turned: state 1, "turn toward travel", the row 540 / 450, 0.2 rad behind the aim.
constexpr strafe::Sample kBoosting = with(kStanding, [](auto& s) { s.turnToMove = uint8_t{1}; s.moveState = 1; s.moveNow = 1; s.motion = 20210; });
constexpr strafe::RestSample kBoostRow = with(kQuarter, [](auto& r) {
    r.bodyYaw = 1.3f; r.baseSpeed = 540.f; r.animSpeed = -1.f; r.accel = 450.f; r.rowAccel = 450.f; r.velocity = 0.5f; });
constexpr strafe::RestPlan follow(strafe::RestSample r, strafe::Sample s = kBoosting, uint8_t what = strafe::kFollowAll,
                                  strafe::Verdict v = kHolding, Hold h = kBoth, strafe::RestMemo memo = {}) {
    return strafe::planFollow(s, r, v, h, what, memo);
}
constexpr bool speedOnly(strafe::RestPlan p, float speed) {
    return p.speed && p.degPerSecond == speed && !p.request && !p.drop && !p.foreign && !p.settle;
}
static_assert(nothing(rest(kBoostRow, kRest, kBoosting)) && !rest(kBoostRow, kRest, kBoosting).active);  // not turning at rest
static_assert(speedOnly(follow(kBoostRow), 540.f));
static_assert(speedOnly(follow(with(kBoostRow, [](auto& r) { r.baseSpeed = 180.f; r.rowAccel = 360.f; })), 540.f));  // in the air
static_assert(speedOnly(follow(with(kBoostRow, [](auto& r) { r.baseSpeed = 1080.f; })), 1080.f));                    // never slower than the row
static_assert(speedOnly(follow(with(kBoostRow, [](auto& r) { r.bodyYaw = 1.5f; })), 540.f));  // aligned: it must be able to stop
// aligned with a speed left over from our own unlimited turn: put to 0 as well
static_assert(follow(with(kBoostRow, [](auto& r) { r.bodyYaw = 1.5f; r.accel = 999999.f; })).settle);
static_assert(!follow(with(kBoostRow, [](auto& r) { r.accel = 999999.f; })).settle);
// the row of the walk needs nothing; an unknown row, or one that cannot turn at all, is left alone
static_assert(nothing(follow(with(kBoostRow, [](auto& r) { r.rowAccel = 9999999.f; }))));
static_assert(nothing(follow(with(kBoostRow, [](auto& r) { r.rowAccel.reset(); }))));
static_assert(nothing(follow(with(kBoostRow, [](auto& r) { r.rowAccel = 0.f; }))));
// the motions that end a boost hold the turn at 15 degrees per second; other animation speeds are the animation's business
constexpr strafe::Sample kBoostEnd = with(kBoosting, [](auto& s) { s.motion = 25200; });
constexpr strafe::RestSample kHeldBack = with(kBoostRow, [](auto& r) { r.baseSpeed = 360.f; r.animSpeed = 15.f; r.rowAccel = 9999999.f; });
static_assert(speedOnly(follow(kHeldBack, kBoostEnd), 540.f) && speedOnly(follow(kHeldBack, kBoostEnd, strafe::kFollowBrake), 540.f));
static_assert(nothing(follow(kHeldBack, kBoostEnd, strafe::kFollowBoost | strafe::kFollowQuick)));
static_assert(nothing(follow(with(kHeldBack, [](auto& r) { r.animSpeed = 90.f; }), kBoostEnd)));
static_assert(nothing(follow(with(kHeldBack, [](auto& r) { r.animSpeed.reset(); }), kBoostEnd)));
// the peak of a quick boost: the aim is asked for in every update, also when aligned (the game would turn to the thrust)
constexpr strafe::Sample kQuick = with(kBoosting, [](auto& s) { s.moveState = 4; s.moveNow = 4; s.motion = 22712; });
constexpr strafe::RestSample kQuickRow = with(kBoostRow, [](auto& r) { r.baseSpeed = 360.f; r.rowAccel = 9999999.f; });
static_assert(follow(kQuickRow, kQuick).request && follow(kQuickRow, kQuick).yaw == 1.5f && follow(kQuickRow, kQuick).speed);
static_assert(follow(with(kQuickRow, [](auto& r) { r.bodyYaw = 1.5f; }), kQuick).request);
static_assert(follow(with(kQuickRow, [](auto& r) { r.aimYaw = 0.f; }), kQuick).yaw == 1e-6f);
static_assert(nothing(follow(kQuickRow, kQuick, strafe::kFollowBoost | strafe::kFollowBrake)));
// each part alone, all off
static_assert(speedOnly(follow(kBoostRow, kBoosting, strafe::kFollowBoost), 540.f));
static_assert(nothing(follow(kBoostRow, kBoosting, strafe::kFollowBrake | strafe::kFollowQuick)) && nothing(follow(kBoostRow, kBoosting, 0)));
// only in motions of moving about: on the ground and in the air, not in assault boost, a blade, the end of a walk, unknown
static_assert(strafe::movingMotion(20113) && strafe::movingMotion(20213) && strafe::movingMotion(22710) && strafe::movingMotion(25003) &&
              strafe::movingMotion(25203) && strafe::movingMotion(122210) && strafe::movingMotion(122803) && strafe::movingMotion(100002) &&
              strafe::movingMotion(100012));
// four legs hovering: standing in the air, moving, quick boosts
static_assert(strafe::movingMotion(127000) && strafe::movingMotion(127213) && strafe::movingMotion(127723) && !strafe::movingMotion(27000) && !strafe::movingMotion(128000));
static_assert(speedOnly(follow(with(kBoostRow, [](auto& r) { r.baseSpeed = 720.f; r.rowAccel = 360.f; }), with(kBoosting, [](auto& s) { s.motion = 127210; })), 720.f));
static_assert(follow(kQuickRow, with(kQuick, [](auto& s) { s.motion = 127711; })).request);
static_assert(!strafe::movingMotion(26810) && !strafe::movingMotion(24010) && !strafe::movingMotion(0) && !strafe::movingMotion(10) &&
              !strafe::movingMotion(-1) && !strafe::movingMotion(10011) && !strafe::movingMotion(4200) && !strafe::movingMotion(80000) &&
              !strafe::movingMotion(30000) && !strafe::movingMotion(126810) && !strafe::movingMotion(220210));
static_assert(!strafe::movingMotion(92) && !strafe::movingMotion(100092) && !strafe::freeToTurn(100092) && strafe::movingMotion(100091));
static_assert(nothing(follow(kBoostRow, with(kBoosting, [](auto& s) { s.motion = 26810; }))));
static_assert(nothing(follow(kBoostRow, with(kBoosting, [](auto& s) { s.motion.reset(); }))));
// other movement states, unreadable values, not ours: nothing
static_assert(nothing(follow(kBoostRow, with(kBoosting, [](auto& s) { s.moveState = 9; }))));
static_assert(nothing(follow(kBoostRow, with(kBoosting, [](auto& s) { s.moveState = 11; }))));
static_assert(nothing(follow(kBoostRow, with(kBoosting, [](auto& s) { s.moveState = 0; }))));
static_assert(nothing(follow(kBoostRow, with(kBoosting, [](auto& s) { s.moveState.reset(); }))));
static_assert(nothing(follow(with(kBoostRow, [](auto& r) { r.turn = 0; }))));
static_assert(nothing(follow(with(kBoostRow, [](auto& r) { r.bodyYaw.reset(); }))));
static_assert(nothing(follow(with(kBoostRow, [](auto& r) { r.aimYaw.reset(); }))));
static_assert(nothing(follow(with(kBoostRow, [](auto& r) { r.oneShotOn = uint8_t{1}; }))));
static_assert(nothing(follow(with(kBoostRow, [](auto& r) { r.baseSpeed = std::numeric_limits<float>::quiet_NaN(); }))));
static_assert(nothing(follow(with(kBoostRow, [](auto& r) { r.baseSpeed = 1e6f; }))));
static_assert(nothing(follow(kBoostRow, kBoosting, strafe::kFollowAll, {Decision::native, Reason::fixedLocked})));
static_assert(nothing(follow(kBoostRow, kBoosting, strafe::kFollowAll, kHolding, Hold{kPlayer, kShoot, 0})));
static_assert(nothing(follow(kBoostRow, kBoosting, strafe::kFollowAll, kHolding, Hold{kPlayer, 0, kLockType})));
// a request that is not ours stops everything; ours is rewritten
constexpr strafe::RestSample kQuickWaiting = with(kQuickRow, [](auto& r) { r.requestOn = uint8_t{1}; r.requestYaw = 1.25f; });
static_assert(follow(kQuickWaiting, kQuick).foreign && !follow(kQuickWaiting, kQuick).request && !follow(kQuickWaiting, kQuick).speed);
static_assert(follow(kQuickWaiting, kQuick, strafe::kFollowAll, kHolding, kBoth, {kTurn, 1.25f}).request);

// Falling, and flying without the stick (planAir): the ordinary state in the row of the air. planRest asks, this turns.
constexpr strafe::Sample kFalling = with(kStanding, [](auto& s) { s.motion = 100002; });
constexpr strafe::RestSample kAirRow = with(kBoostRow, [](auto& r) { r.baseSpeed = 180.f; r.accel = 360.f; r.rowAccel = 360.f; });
constexpr strafe::RestPlan falling(strafe::RestSample r, strafe::Sample s = kFalling, uint8_t what = strafe::kFollowAll) {
    return strafe::planAir(s, r, what, rest(r, kRest, s));
}
static_assert(rest(kAirRow, kRest, kFalling).active && rest(kAirRow, kRest, kFalling).request && !rest(kAirRow, kRest, kFalling).speed);
static_assert(falling(kAirRow).request && falling(kAirRow).yaw == 1.5f && falling(kAirRow).speed && falling(kAirRow).degPerSecond == 540.f);
static_assert(!falling(with(kAirRow, [](auto& r) { r.bodyYaw = 1.5f; })).request && falling(with(kAirRow, [](auto& r) { r.bodyYaw = 1.5f; })).speed);
static_assert(falling(with(kAirRow, [](auto& r) { r.bodyYaw = 1.5f; r.accel = 999999.f; })).settle);
static_assert(!falling(kAirRow, kFalling, 0).speed && !falling(kAirRow, kFalling, strafe::kFollowBrake | strafe::kFollowQuick).speed);
// standing up again, hit, or with a weapon: as planRest has it; so with an animation that says how fast
static_assert(!falling(kAirRow, with(kFalling, [](auto& s) { s.motion = 10001; })).speed && !falling(kAirRow, with(kFalling, [](auto& s) { s.motion.reset(); })).speed);
static_assert(!falling(with(kAirRow, [](auto& r) { r.animSpeed = 90.f; })).speed && !falling(with(kAirRow, [](auto& r) { r.rowAccel = 9999999.f; })).speed);
static_assert(!falling(with(kAirRow, [](auto& r) { r.oneShotOn = uint8_t{1}; })).speed);
static_assert(falling(with(kAirRow, [](auto& r) { r.requestOn = uint8_t{1}; r.requestYaw = 1.25f; })).foreign && !falling(with(kAirRow, [](auto& r) { r.requestOn = uint8_t{1}; r.requestYaw = 1.25f; })).speed);
static_assert(!strafe::planAir(kFalling, kAirRow, strafe::kFollowAll, {}).speed);          // not an update of planRest
// the end of a boost after the stick was let go: held at 15 degrees per second in the ordinary state, in a row without a limit
constexpr strafe::Sample kBoostLeft = with(kStanding, [](auto& s) { s.motion = 25200; });
static_assert(rest(kHeldBack, kRest, kBoostLeft).active && !rest(kHeldBack, kRest, kBoostLeft).speed);
static_assert(falling(kHeldBack, kBoostLeft).speed && falling(kHeldBack, kBoostLeft).degPerSecond == 540.f && falling(kHeldBack, kBoostLeft).request);
static_assert(!falling(kHeldBack, kBoostLeft, strafe::kFollowBoost | strafe::kFollowQuick).speed && !falling(kHeldBack, with(kBoostLeft, [](auto& s) { s.motion = 5302; })).speed);
// ... and falling with the stick is the state of walking
static_assert(speedOnly(follow(kAirRow, with(kBoosting, [](auto& s) { s.motion = 100012; })), 540.f));

// A weapon that moves all of the AC, in the air (217): a blade above all. With a target or the fixed lock on, in every state of moving, the lunge is the game's. It goes to the target.
constexpr bool leavesTheLunge() {
    for (const int32_t motion : {92, 100092})
        for (const bool fixed : {false, true})
            for (const int32_t state : {0, static_cast<int32_t>(mem::kMoveStateFaceAim), static_cast<int32_t>(mem::kMoveStateQuickBoost)})
                for (const uint8_t toMove : {uint8_t{0}, uint8_t{1}})
                    for (const auto& row : {kBoostRow, kAirRow, kHeldBack, kQuickRow, kQuarter}) {
                        strafe::Sample s = kBoosting;
                        s.motion = motion, s.fixedLock = fixed, s.lockTarget = 0x1234, s.weapons = 0, s.turnToMove = toMove;
                        s.moveState = static_cast<uint8_t>(state);
                        // as restStep has it: one after the other
                        strafe::RestPlan plan = rest(row, kRest, s);
                        if (!plan.active) plan = strafe::planFollow(s, row, kHolding, kBoth, strafe::kFollowMost);
                        plan = strafe::planLocked(s, row, kHolding, kBoth, strafe::kFollowMost, strafe::planAir(s, row, strafe::kFollowMost, plan));
                        if (plan.request || plan.speed || plan.settle) return false;
                        s.tank = true;
                        const strafe::RestPlan hull = strafe::planTank(s, row, kHolding, kBoth, plan);
                        if (hull.request || hull.speed || hull.settle) return false;
                    }
    return true;
}
static_assert(leavesTheLunge());

// ---- the fixed lock (planLocked)
constexpr strafe::Sample kLockedOn = with(kBoosting, [](auto& s) { s.fixedLock = true; s.lockTarget = 0x1234; s.weapons = 0; });
constexpr strafe::RestPlan locked(strafe::RestSample r, strafe::Sample s = kLockedOn, uint8_t what = strafe::kFollowLocked,
                                  strafe::RestPlan before = {}, strafe::Verdict v = kHolding, Hold h = kBoth, strafe::RestMemo memo = {}) {
    return strafe::planLocked(s, r, v, h, what, before, memo);
}
static_assert(locked(kBoostRow).request && locked(kBoostRow).yaw == 1.5f && !locked(kBoostRow).speed && !locked(kBoostRow).drop);
static_assert(locked(with(kBoostRow, [](auto& r) { r.bodyYaw = 1.5f; })).request);                       // aligned: still
static_assert(locked(with(kBoostRow, [](auto& r) { r.aimYaw = 0.f; })).yaw == 1e-6f);
static_assert(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.motion = 127210; })).request);            // four legs hovering
static_assert(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.fixedLock = false; })).request);          // a target: ahead of the lock
static_assert(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.lockTarget = mem::kNoHandle; })).request); // the lock without one
static_assert(nothing(locked(kBoostRow, kBoosting)));                                                     // neither: as without this part
static_assert(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.moveState = 0; s.turnToMove = uint8_t{0}; s.motion = 10; })).request);  // at rest
static_assert(nothing(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.moveState = 0; s.turnToMove = uint8_t{0}; s.motion = 4200; }))));  // hit, or with the blade
static_assert(strafe::standingMotion(0) && strafe::standingMotion(24110) && !strafe::standingMotion(30000) && !strafe::standingMotion(20110) && !strafe::standingMotion(26810) &&
              !strafe::standingMotion(92) && !strafe::standingMotion(100092) && strafe::standingMotion(10) && strafe::standingMotion(91));
static_assert(nothing(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.moveState = 0; s.turnToMove = uint8_t{0}; s.motion = 92; }))));  // with the blade: to the target
static_assert(nothing(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.moveState = 0; s.turnToMove = uint8_t{0}; s.motion = 100092; }))) &&
              nothing(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.motion = 100092; }))));               // ... in the air, too
static_assert(nothing(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.moveState = 0; }))));             // the game turns toward travel
static_assert(nothing(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.moveState = 4; }))));             // a quick boost: its own part
static_assert(nothing(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.motion = 26810; }))));            // an assault boost: the game's
static_assert(nothing(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.motion.reset(); }))));
static_assert(nothing(locked(kBoostRow, kLockedOn, strafe::kFollowAll)) && nothing(locked(kBoostRow, kLockedOn, 0)));
static_assert(nothing(locked(kBoostRow, kLockedOn, strafe::kFollowLocked, {}, {Decision::native, Reason::riding})));
static_assert(nothing(locked(kBoostRow, kLockedOn, strafe::kFollowLocked, {}, kHolding, Hold{kPlayer, kShoot, 0})));
static_assert(nothing(locked(with(kBoostRow, [](auto& r) { r.turn = 0; }))) && nothing(locked(with(kBoostRow, [](auto& r) { r.aimYaw.reset(); }))));
// the speed and the stop of the two others stay; a request that is not ours stops everything; ours is rewritten
static_assert(locked(kBoostRow, kLockedOn, strafe::kFollowMost, follow(kBoostRow, kLockedOn)).request &&
              locked(kBoostRow, kLockedOn, strafe::kFollowMost, follow(kBoostRow, kLockedOn)).degPerSecond == 540.f);
constexpr strafe::RestSample kLockWaiting = with(kBoostRow, [](auto& r) { r.requestOn = uint8_t{1}; r.requestYaw = 1.25f; });
static_assert(locked(kLockWaiting).foreign && !locked(kLockWaiting).request);
static_assert(locked(kLockWaiting, kLockedOn, strafe::kFollowLocked, {}, kHolding, kBoth, {kTurn, 1.25f}).request);
// a weapon fires at the target, or nobody knows: the game's turn, and the speed of the others stays; unless asked for
constexpr uint8_t kGamesFiring = strafe::kFollowAll | strafe::kFollowLocked;  // the game turns the body while a weapon fires
constexpr strafe::Sample kFiring = with(kLockedOn, [](auto& s) { s.weapons = 1; });
static_assert(nothing(locked(kBoostRow, kFiring)) && nothing(locked(kBoostRow, with(kLockedOn, [](auto& s) { s.weapons.reset(); }))));
static_assert(!locked(kBoostRow, kFiring, kGamesFiring, follow(kBoostRow, kFiring)).request && locked(kBoostRow, kFiring, kGamesFiring, follow(kBoostRow, kFiring)).speed);
static_assert(locked(kBoostRow, kFiring, strafe::kFollowDefault, follow(kBoostRow, kFiring)).request);
static_assert(locked(kBoostRow, kFiring, strafe::kFollowLocked | strafe::kFollowFiring).request && nothing(locked(kBoostRow, kFiring, strafe::kFollowFiring)));
static_assert(strafe::kFollowDefault == 31 && strafe::kFollowMost == 31);

float f32(const Fake& m, uintptr_t address) { return m.at<float>(address); }
size_t turnWrites(const Fake& m) {
    size_t n = 0;
    for (const auto& w : m.writes) n += w.first >= kTurn && w.first < kTurn + 0x200;
    return n;
}
void aimAt(Fake& m, float dx, float dz) {  // the aim point, relative to the body
    const float aim[3]{0.125f + dx, 0.f, 1.25f + dz};
    for (int i = 0; i < 3; ++i) m.set(kPad + mem::off::Ctl_AimPoint + 4 * i, aim[i]);
}
void face(Fake& m, float yaw) { m.set(kPhysics + mem::off::Phys_Orientation, mem::Quat{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}); }
// The game's side of it, as recorded: an update turns the body to the request that waits, else to where the boost will go.
// Returns how often the body turned back, and where it ended.
struct Tug { int back{}; float body{}; };
Tug tug(int32_t motion, float goes, float aim, float row = 1080.f) {
    Tug t;
    float last{};
    strafe::RestSample r = with(kQuarter, [&](auto& v) { v.baseSpeed = row; v.animSpeed = -1.f; v.accel = 1e6f; v.velocity = 0.f; });
    strafe::RestMemo memo;
    const auto s = with(kStanding, [&](auto& v) { v.motion = motion; });
    for (int i = 0; i < 64; ++i) {
        const float to = *r.requestOn ? *r.requestYaw : goes, turn = std::clamp(to - t.body, -.126f, .126f);
        r.requestOn = uint8_t{0};
        r.bodyYaw = t.body;   // we run before the body takes this update's turn
        r.aimYaw = aim;
        const auto plan = rest(r, kRest, s, kHolding, kBoth, memo);
        if (plan.request) { r.requestOn = uint8_t{1}; r.requestYaw = plan.yaw; memo = {kTurn, plan.yaw}; }
        t.body += turn;
        if (turn * last < 0 && std::abs(turn) > .02f && std::abs(last) > .02f) ++t.back;
        if (turn != 0) last = turn;
    }
    return t;
}
int restCases() {
    CHECK(tug(26800, -.125f, 0.f).back == 0 && std::abs(tug(26800, -.125f, 0.f).body + .125f) < 1e-4f);
    CHECK(tug(26800, .056f, 0.f).back == 0 && tug(126800, -.2f, 0.f).back == 0);
    CHECK(tug(-1, -.18f, 0.f, 1500.f).back == 0 && tug(-1, -.18f, 0.f).back > 10);  // a blade
    CHECK(tug(26810, -.125f, 0.f).back > 10);  // what the rule is for: the same game with the aim asked for
    using namespace mem::off;

    {   // the yaw convention: forward(yaw) = (-sin, 0, -cos), world +X is to the left
        auto m = world();
        const auto s = strafe::sample(m, kCtrl, true, true);
        aimAt(m, 0, -10);
        face(m, 0.75f);
        auto r = strafe::sampleRest(m, kCtrl, s);
        CHECK(r.turn == kTurn && r.bodyYaw && std::fabs(*r.bodyYaw - 0.75f) < 1e-5f && r.aimYaw && std::fabs(*r.aimYaw) < 1e-6f);
        CHECK(r.baseSpeed == 360.f && r.animSpeed == -1.f && r.requestOn == uint8_t{0} && r.oneShotOn == uint8_t{0});
        aimAt(m, -10, 0);   // straight to the right
        r = strafe::sampleRest(m, kCtrl, s);
        CHECK(r.aimYaw && std::fabs(*r.aimYaw - strafe::kPi / 2) < 1e-5f);
        aimAt(m, 0.5f, 0.5f);  // too near: no yaw
        CHECK(!strafe::sampleRest(m, kCtrl, s).aimYaw);
        m.set<uintptr_t>(kTurn, m.imageBase + mem::rva::ShootVtable);  // not the turn module
        CHECK(strafe::sampleRest(m, kCtrl, s).turn == 0);
    }
    {   // the switch: on unless the environment says 0; anything that is not a number in range keeps the default
        const auto modeFor = [](const wchar_t* text) {
            SetEnvironmentVariableW(L"AC6VR_FACE_AIM_REST", text);
            strafe::State st;
            strafe::configureRest(st);
            SetEnvironmentVariableW(L"AC6VR_FACE_AIM_REST", nullptr);
            return static_cast<RestMode>(st.restMode.load());
        };
        CHECK(modeFor(nullptr) == RestMode::requestAndSpeed && modeFor(L"0") == RestMode::off);
        CHECK(modeFor(L"1") == RestMode::requestAndSpeed && modeFor(L"3") == RestMode::requestOnly);
        CHECK(modeFor(L"4") == RestMode::requestAndSpeed && modeFor(L"x") == RestMode::requestAndSpeed);
        const auto followFor = [](const wchar_t* text) {
            SetEnvironmentVariableW(L"AC6VR_FACE_AIM_MOVE", text);
            strafe::State st;
            strafe::configureRest(st);
            SetEnvironmentVariableW(L"AC6VR_FACE_AIM_MOVE", nullptr);
            return st.follow.load();
        };
        CHECK(followFor(nullptr) == strafe::kFollowDefault && followFor(L"0") == 0 && followFor(L"3") == 3 && followFor(L"7") == strafe::kFollowAll);
        CHECK(followFor(L"8") == strafe::kFollowLocked && followFor(L"15") == (strafe::kFollowAll | strafe::kFollowLocked) && followFor(L"31") == strafe::kFollowMost);
        CHECK(followFor(L"32") == strafe::kFollowDefault && followFor(L"x") == strafe::kFollowDefault);
    }
    {   // off: the turn module is never written, whatever the game does
        auto m = world();
        strafe::State st;
        ready(st);
        aimAt(m, -10, 0);
        m.set<float>(kTurn + Turn_AnimSpeed, 0.f);
        for (int i = 0; i < 3; ++i) {
            m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 0);
            CHECK(strafe::apply(m, kCtrl, st).decision == Decision::faceAim);
        }
        CHECK(holds(st) && turnWrites(m) == 0 && st.restTurn == 0);
    }
    {   // on, as measured in a mission at rest: the standing state's row has base speed 0, no animation speed
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        aimAt(m, -10, 0);
        face(m, 0);
        m.set<float>(kTurn + Turn_BaseSpeed, 0.f);
        strafe::apply(m, kCtrl, st);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 0);
        strafe::apply(m, kCtrl, st);
        CHECK(m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 && std::fabs(f32(m, kTurn + Turn_Request + 4) - strafe::kPi / 2) < 1e-5f);
        CHECK(m.at<uint8_t>(kTurn + Turn_OneShotOn) == 1 && f32(m, kTurn + Turn_OneShotSpeed) == strafe::kRestDefaultSpeed &&
              f32(m, kTurn + Turn_OneShotAccel) == 0.f);
        CHECK(st.counters.restRequests == 1 && st.counters.restSpeeds == 1 && turnWrites(m) == 5);
        // a speed chosen with AC6VR_FACE_AIM_REST_SPEED replaces the default
        m.set<uint8_t>(kTurn + Turn_RequestOn, 0);
        m.set<uint8_t>(kTurn + Turn_OneShotOn, 0);
        st.restSpeed = 120.f;
        strafe::apply(m, kCtrl, st);
        CHECK(f32(m, kTurn + Turn_OneShotSpeed) == 120.f && st.counters.restSpeeds == 2);
        // facing the aim: nothing more goes in
        m.set<uint8_t>(kTurn + Turn_RequestOn, 0);
        m.set<uint8_t>(kTurn + Turn_OneShotOn, 0);
        face(m, strafe::kPi / 2);
        const auto before = turnWrites(m);
        strafe::apply(m, kCtrl, st);
        CHECK(turnWrites(m) == before && st.restTurn == 0);
    }
    {   // on, right after a walk: state 1 is still there and the game still reports "turn toward travel"
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        aimAt(m, -10, 0);
        face(m, 0);
        m.set<int32_t>(kAimTurn + AimTurn_MoveState + MoveState_Override, 1);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 1);
        m.set<float>(kTurn + Turn_BaseSpeed, 360.f);
        strafe::apply(m, kCtrl, st);
        strafe::apply(m, kCtrl, st);
        CHECK(holds(st) && turnWrites(m) == 0);  // still walking
        m.set<float>(kTurn + Turn_BaseSpeed, 0.f);
        strafe::apply(m, kCtrl, st);
        CHECK(m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 && f32(m, kTurn + Turn_OneShotSpeed) == strafe::kRestDefaultSpeed);
        CHECK(st.counters.restRequests == 1 && st.counters.restSpeeds == 1);
    }
    {   // shot down in the middle of a turn: it stops, what is ours comes out, and the wreck does not turn after the camera
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        m.set<int32_t>(kAimTurn + AimTurn_MoveState + MoveState_State, 0);
        m.set<int32_t>(kAimTurn + AimTurn_MoveState + MoveState_Override, 0);
        m.set<float>(kTurn + Turn_BaseSpeed, 0.f);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 0);
        face(m, 0);
        aimAt(m, 100, 0);
        for (int i = 0; i < 3; ++i) strafe::apply(m, kCtrl, st);
        CHECK(m.at<uint8_t>(kTurn + Turn_OneShotOn) == 1 && m.at<uint8_t>(kTurn + Turn_RequestOn) == 1);
        m.set<float>(kTurn + Turn_Velocity, 5.f);
        m.set<int32_t>(kAimTurn + AimTurn_Motion, 10000);
        m.set<float>(kTurn + Turn_AnimSpeed, 0.f);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::shutDown && !holds(st) && requests(m) == 0 && lockType(m) == 0);
        CHECK(m.at<uint8_t>(kTurn + Turn_OneShotOn) == 0 && m.at<uint8_t>(kTurn + Turn_RequestOn) == 0 && f32(m, kTurn + Turn_Velocity) == 0.f);
        m.writes.clear();
        m.set<int32_t>(kAimTurn + AimTurn_Motion, 10001);
        for (int i = 0; i < 20; ++i) {
            aimAt(m, 100, static_cast<float>(10 * i));
            CHECK(strafe::apply(m, kCtrl, st).reason == Reason::shutDown);
        }
        CHECK(m.writes.empty());
        m.set<int32_t>(kAimTurn + AimTurn_Motion, 25200);  // gets up: as before
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding && holds(st));
    }
    {   // arrived with a turning speed left over: put to 0 once, then nothing more
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        aimAt(m, -10, 0);
        face(m, strafe::kPi / 2);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 0);
        m.set<float>(kTurn + Turn_BaseSpeed, 0.f);
        m.set<float>(kTurn + Turn_MaxAccel, 999999.f);
        m.set<float>(kTurn + Turn_Velocity, 5.4f);
        strafe::apply(m, kCtrl, st);
        strafe::apply(m, kCtrl, st);
        CHECK(f32(m, kTurn + Turn_Velocity) == 0.f && st.counters.restSettled == 1 && turnWrites(m) == 1);
        CHECK(st.counters.restRequests == 0 && st.counters.restSpeeds == 0 && st.restTurn == 0);
        // the last update of a walk, through the game's own movement state object
        m.set<int32_t>(kAimTurn + AimTurn_MoveState + MoveState_Override, 1);
        m.set<int32_t>(kAimTurn + AimTurn_MoveState + MoveState_State, 1);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 1);
        m.set<float>(kTurn + Turn_BaseSpeed, 360.f);
        m.set<float>(kTurn + Turn_Velocity, -3.5f);
        strafe::apply(m, kCtrl, st);
        CHECK(f32(m, kTurn + Turn_Velocity) == -3.5f && turnWrites(m) == 1);  // still walking
        m.set<int32_t>(kAimTurn + AimTurn_MoveState + MoveState_State, 0);
        strafe::apply(m, kCtrl, st);
        CHECK(f32(m, kTurn + Turn_Velocity) == 0.f && st.counters.restSettled == 2 && turnWrites(m) == 2);
    }
    for (const float perUpdate : {2.5f, -3.6f, 5.4f, -6.6f}) {  // degrees the camera turns in one update
        // The game's own order, as recorded in missions: the turn is worked out toward the new aim, our hook runs, the
        // body takes the turn. A walk with a turning camera; stick and camera are let go together, or the camera
        // turns on for a while. The body never leaves an aim that stands still.
        for (const int turnOn : {0, 1, 4}) {
            auto m = world();
            strafe::State st;
            ready(st);
            st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
            m.set<int32_t>(kAimTurn + AimTurn_MoveState + MoveState_Override, 1);
            m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 1);
            m.set<float>(kTurn + Turn_AnimSpeed, -1.f);
            m.set<float>(kTurn + Turn_Velocity, 0.f);
            constexpr float rad = strafe::kPi / 180, dt = 1.f / 45;
            constexpr int kWalk = 15;
            float body = 0, aim = 0, worst = 0;
            for (int n = 0; n < 40; ++n) {
                if (n < kWalk + turnOn) aim += perUpdate * rad;
                const bool walkRow = n < kWalk, once = m.at<uint8_t>(kTurn + Turn_OneShotOn) == 1;
                const float base = walkRow ? 360.f : 0.f, top = (once ? f32(m, kTurn + Turn_OneShotSpeed) : base) * rad;
                const float accel = once ? 999999.f : walkRow ? 9999999.f : 0.f;
                const float target = m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 ? f32(m, kTurn + Turn_Request + 4) : aim;
                const float was = f32(m, kTurn + Turn_Velocity), step = accel * rad * dt;
                float now = std::clamp(2 * strafe::wrapPi(target - body) / dt - 2 * was, -step, step) + was;
                now = std::clamp(now, -top, top);
                const float turn = (was + now) / 2 * dt;
                m.set<float>(kTurn + Turn_BaseSpeed, base);
                m.set<float>(kTurn + Turn_MaxAccel, accel);
                m.set<float>(kTurn + Turn_Velocity, now);
                m.set<uint8_t>(kTurn + Turn_OneShotOn, 0);
                m.set<uint8_t>(kTurn + Turn_RequestOn, 0);
                m.set<int32_t>(kAimTurn + AimTurn_MoveState + MoveState_State, n < kWalk - 1 ? 1 : 0);
                face(m, body);
                aimAt(m, -100 * std::sin(aim), -100 * std::cos(aim));
                strafe::apply(m, kCtrl, st);
                const bool wasOnAim = std::fabs(strafe::wrapPi(aim - body)) < 0.1f * rad;
                body = strafe::wrapPi(body + turn);
                if (wasOnAim) worst = std::max(worst, std::fabs(strafe::wrapPi(aim - body)));
            }
            if (worst > 0.1f * rad) std::printf("camera %.1f deg/update, on for %d more: %.2f deg off a still aim\n", perUpdate, turnOn, worst / rad);
            CHECK(worst <= 0.1f * rad && std::fabs(strafe::wrapPi(aim - body)) < 0.1f * rad);
        }
    }
    // A boost while the camera turns and stops, with the game's own turn limiter (exe+0x8FAA70, see turn_sim.py): the turn is
    // worked out, our hook runs, the body takes the turn. Ours stays within one update of the aim and does not swing past it.
    for (const bool ours : {false, true}) for (const float perSecond : {60.f, -120.f, 200.f, 300.f}) for (const float hz : {30.f, 60.f, 120.f}) {
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        st.follow = ours ? strafe::kFollowAll : uint8_t{0};
        m.set<int32_t>(kMoveState + MoveState_State, 1);
        m.set<int32_t>(kAimTurn + AimTurn_Motion, 20210);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 1);
        m.set<float>(kTurn + Turn_BaseSpeed, 540.f);
        m.set<float>(kTurn + Turn_Velocity, 0.f);
        m.set<float>(kTurnRow + TurnRow_Accel, 450.f);
        constexpr float rad = strafe::kPi / 180;
        const float dt = 1 / hz;
        float body = 0, aim = 0, late = 0, past = 0;
        for (int n = 0; n < 2 * hz; ++n) {
            const bool turning = n >= 3 && n < hz;
            if (turning) aim += perSecond * rad * dt;
            const bool once = m.at<uint8_t>(kTurn + Turn_OneShotOn) == 1;
            const float top = (once ? f32(m, kTurn + Turn_OneShotSpeed) : 540.f) * rad, accel = once ? 999999.f : 450.f, a = accel * rad;
            const float was = f32(m, kTurn + Turn_Velocity), left = strafe::wrapPi(aim - body), remaining = std::fabs(left), step = a * dt;
            float change = std::clamp(2 * left / dt - 2 * was, -step, step);
            const float next = std::clamp(was + change, -top, top);
            if (remaining > 1.2e-7f && next * next / (2 * remaining) > a) {
                const float slow = was * was / (2 * remaining);
                change = std::clamp(dt * (was > 0 ? -slow : slow), -step, step);
            }
            float now = std::clamp(was + change, -top, top);
            float turn = (was + now) / 2 * dt;
            if (now * was < 0 && std::fabs(turn) >= remaining) { turn = left; now = 0; }
            m.set<float>(kTurn + Turn_MaxAccel, accel);
            m.set<float>(kTurn + Turn_Velocity, now);
            m.set<uint8_t>(kTurn + Turn_OneShotOn, 0);
            face(m, body);
            aimAt(m, -100 * std::sin(aim), -100 * std::cos(aim));
            strafe::apply(m, kCtrl, st);
            body = strafe::wrapPi(body + turn);
            const float error = strafe::wrapPi(aim - body) / rad;
            if (turning) late = std::max(late, std::fabs(error));
            else if (n >= hz) past = std::max(past, perSecond > 0 ? -error : error);
        }
        if (ours && (late > std::fabs(perSecond) * dt + 0.1f || past > 0.1f))
            std::printf("boost, camera %.0f/s at %.0f Hz: %.2f deg late, %.2f deg past\n", perSecond, hz, late, past);
        if (ours) CHECK(late <= std::fabs(perSecond) * dt + 0.1f && past <= 0.1f);
        else CHECK(std::fabs(perSecond) < 100 || late > 10.f);  // the game alone, as measured in a mission
        CHECK((st.counters.followSpeeds > 0) == ours && st.counters.followRequests == 0 && turnWrites(m) >= (ours ? 3u : 0u));
        if (!ours) CHECK(turnWrites(m) == 0);
    }
    // A fight, as recorded on 12-23: the pilot swings the view with short pushes of the right stick. While it is pushed the
    // lock is off, at rest it is on, and the target is 6 degrees beside where the aim started. Walking (the row has no acceleration limit)
    // and standing. The game alone jumps between the two; ours follows the view, one update late at most.
    for (const bool ours : {false, true}) for (const bool walking : {true, false}) for (const float hz : {60.f, 90.f}) {
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        st.follow = ours ? strafe::kFollowLocked : uint8_t{0};
        m.set<uint64_t>(kPlayer + Chr_LockTarget, 0x1234);
        m.set<int32_t>(kMoveState + MoveState_State, walking ? 1 : 0);
        m.set<int32_t>(kAimTurn + AimTurn_Motion, walking ? 20110 : 10);
        m.set<float>(kTurn + Turn_BaseSpeed, walking ? 360.f : 0.f);
        m.set<float>(kTurn + Turn_MaxAccel, 1e7f);
        m.set<float>(kTurn + Turn_Velocity, 0.f);
        m.set<float>(kTurnRow + TurnRow_Accel, 1e7f);
        constexpr float rad = strafe::kPi / 180;
        const float dt = 1 / hz;
        float body = 0, aim = 0, worst = 0;
        int flips = 0;
        bool was = false;
        for (int n = 0; n < 6 * hz; ++n) {
            const int part = n % 24;                       // 9 updates one way, 3 at rest, 9 back, 3 at rest
            const bool pushed = n >= 6 && part % 12 < 9, on = !pushed;
            if (pushed) aim += (part < 12 ? 90.f : -90.f) * rad * dt;
            flips += on != was, was = on;
            m.set<uint8_t>(kAimCam + AimCam_FixedLock, on);
            const float target = -6 * rad;
            // the game's turn: our request first, then the lock's target, then the aim
            const bool asked = m.at<uint8_t>(kTurn + Turn_RequestOn) == 1, once = m.at<uint8_t>(kTurn + Turn_OneShotOn) == 1;
            const float to = asked ? f32(m, kTurn + Turn_Request + 4) : on ? target : aim;
            const float top = (once ? f32(m, kTurn + Turn_OneShotSpeed) : walking ? 360.f : 0.f) * rad;
            const float left = strafe::wrapPi(to - body), v = f32(m, kTurn + Turn_Velocity);
            float next = std::clamp(2 * left / dt - v, -top, top);
            float turn = (v + next) / 2 * dt;
            if (next * v < 0 && std::fabs(turn) >= std::fabs(left)) { turn = left; next = 0; }
            m.set<float>(kTurn + Turn_Velocity, next);
            m.set<uint8_t>(kTurn + Turn_RequestOn, 0);
            m.set<uint8_t>(kTurn + Turn_OneShotOn, 0);
            // the game's choice for the next update: "face the aim" at rest needs the request in the shoot module
            m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, !walking && requests(m) > 0 ? 0 : 1);
            face(m, body);
            aimAt(m, -100 * std::sin(aim), -100 * std::cos(aim));
            CHECK(strafe::apply(m, kCtrl, st).reason == (on && !ours ? Reason::fixedLocked : Reason::holding));
            body = strafe::wrapPi(body + turn);
            if (n > 12) worst = std::max(worst, std::fabs(strafe::wrapPi(aim - body)) / rad);
        }
        if (ours && worst > 90 * dt + 0.1f) std::printf("lock, %s at %.0f Hz: %.2f deg off the aim\n", walking ? "walking" : "standing", hz, worst);
        if (ours) CHECK(worst <= 90 * dt + 0.1f && st.counters.released == 0 && st.counters.typeCleared == 0 && st.counters.lockedRequests > 20);
        else CHECK((!walking || worst > 4.f) && st.counters.released > 10 && st.counters.lockedRequests == 0);
        CHECK(flips > 20 && st.counters.writeFailed == 0);
    }
    // Firing at a target at the side: the game turns the body there, and back to the aim when it is over. With bit 16 it stays on the aim.
    for (const bool all : {false, true}) {
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        st.follow = all ? strafe::kFollowMost : kGamesFiring;
        m.set<uint64_t>(kPlayer + Chr_LockTarget, 0x1234);
        m.set<int32_t>(kMoveState + MoveState_State, 1);
        m.set<int32_t>(kAimTurn + AimTurn_Motion, 20110);
        m.set<float>(kTurnRow + TurnRow_Accel, 1e7f);
        aimAt(m, -10, 0);
        face(m, strafe::kPi / 2);
        for (int n = 0; n < 60; ++n) {
            const bool fires = n >= 20 && n < 40;
            m.set<uint8_t>(kTurn + Turn_RequestOn, 0);         // the game has used it
            m.set<uint8_t>(kTurn + Turn_OneShotOn, 0);
            m.set<int32_t>(kWeapons, fires ? 2 : 0);
            strafe::apply(m, kCtrl, st);
            if (n > 2) CHECK((m.at<uint8_t>(kTurn + Turn_RequestOn) == 1) == (all || !fires));
        }
        CHECK(st.counters.writeFailed == 0 && st.counters.restForeign == 0 && m.at<int32_t>(kWeapons) == 0);
    }
    {   // the peak of a quick boost: request and speed; when it is over the waiting request is taken back
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        st.follow = strafe::kFollowAll;
        aimAt(m, -10, 0);
        face(m, 0);
        m.set<int32_t>(kAimTurn + AimTurn_Motion, 22712);
        m.set<int32_t>(kMoveState + MoveState_State, 4);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 1);
        strafe::apply(m, kCtrl, st);
        CHECK(holds(st) && m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 && f32(m, kTurn + Turn_OneShotSpeed) == strafe::kFollowSpeed);
        CHECK(st.restTurn == kTurn && st.counters.followRequests >= 1);
        m.set<int32_t>(kMoveState + MoveState_State, 1);
        m.set<int32_t>(kAimTurn + AimTurn_Motion, 20110);
        m.set<uint8_t>(kTurn + Turn_OneShotOn, 0);
        strafe::apply(m, kCtrl, st);
        CHECK(m.at<uint8_t>(kTurn + Turn_RequestOn) == 0 && st.restTurn == 0 && st.counters.restDropped == 1);
        CHECK(m.at<uint8_t>(kTurn + Turn_OneShotOn) == 0 && st.counters.writeFailed == 0);
    }
    {   // on: standing a quarter turn away from the aim
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        aimAt(m, -10, 0);
        face(m, 0);
        m.set<float>(kTurn + Turn_AnimSpeed, 0.f);
        // the update that puts our two values in: the game still chose "turn toward travel"
        CHECK(strafe::apply(m, kCtrl, st).decision == Decision::faceAim && holds(st) && turnWrites(m) == 0);
        // the game now chooses "face the aim": request and speed go in
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 0);
        strafe::apply(m, kCtrl, st);
        const float yaw = f32(m, kTurn + Turn_Request + 4);
        CHECK(std::fabs(yaw - strafe::kPi / 2) < 1e-5f && f32(m, kTurn + Turn_Request) == 0 && f32(m, kTurn + Turn_Request + 8) == 0);
        CHECK(m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 && m.at<uint8_t>(kTurn + Turn_OneShotOn) == 1);
        CHECK(f32(m, kTurn + Turn_OneShotSpeed) == 360.f && f32(m, kTurn + Turn_OneShotAccel) == 0.f);
        CHECK(st.restTurn == kTurn && st.restYaw == yaw && st.counters.restRequests == 1 && st.counters.restSpeeds == 1);
        CHECK(turnWrites(m) == 5);
        // the game has not run its turn update yet: ours is rewritten, the waiting one-shot is left alone
        strafe::apply(m, kCtrl, st);
        CHECK(st.counters.restRequests == 2 && st.counters.restSpeeds == 1 && turnWrites(m) == 7);
        // the game used both and turned the body half the way
        m.set<uint8_t>(kTurn + Turn_RequestOn, 0);
        m.set<uint8_t>(kTurn + Turn_OneShotOn, 0);
        face(m, strafe::kPi / 4);
        strafe::apply(m, kCtrl, st);
        CHECK(m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 && m.at<uint8_t>(kTurn + Turn_OneShotOn) == 1);
        CHECK(st.counters.restRequests == 3 && st.counters.restSpeeds == 2);
        // arrived: nothing more is asked, nothing of ours is left
        m.set<uint8_t>(kTurn + Turn_RequestOn, 0);
        m.set<uint8_t>(kTurn + Turn_OneShotOn, 0);
        face(m, strafe::kPi / 2);
        const auto before = turnWrites(m);
        strafe::apply(m, kCtrl, st);
        CHECK(turnWrites(m) == before && st.restTurn == 0 && m.at<uint8_t>(kTurn + Turn_RequestOn) == 0);
        // a request that is not ours: left alone, with its speed
        face(m, 0);
        m.set<float>(kTurn + Turn_Request + 4, 0.3f);
        m.set<uint8_t>(kTurn + Turn_RequestOn, 1);
        strafe::apply(m, kCtrl, st);
        CHECK(turnWrites(m) == before && st.counters.restForeign == 1 && f32(m, kTurn + Turn_Request + 4) == 0.3f);
        m.set<uint8_t>(kTurn + Turn_RequestOn, 0);
        // ours is waiting when the game's own fixed lock comes on: taken back together with the two holds
        strafe::apply(m, kCtrl, st);
        CHECK(m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 && st.restTurn == kTurn);
        m.set<uint8_t>(kAimCam + AimCam_FixedLock, 1);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::fixedLocked);
        CHECK(holdsNothing(st) && m.at<uint8_t>(kTurn + Turn_RequestOn) == 0 && st.restTurn == 0 && st.counters.restDropped == 1);
        CHECK(st.counters.writeFailed == 0);
    }
    {   // the animation does not hold the speed: request only. Unloading takes a waiting request back
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        aimAt(m, 10, 0);
        face(m, 0);
        strafe::apply(m, kCtrl, st);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 0);
        strafe::apply(m, kCtrl, st);
        CHECK(m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 && std::fabs(f32(m, kTurn + Turn_Request + 4) + strafe::kPi / 2) < 1e-5f);
        CHECK(m.at<uint8_t>(kTurn + Turn_OneShotOn) == 0 && f32(m, kTurn + Turn_OneShotSpeed) == -1.f && st.counters.restSpeeds == 0);
        CHECK(strafe::release(m, st));
        CHECK(m.at<uint8_t>(kTurn + Turn_RequestOn) == 0 && holdsNothing(st) && st.restTurn == 0 && st.counters.restDropped == 1);
        CHECK(requests(m) == 0 && lockType(m) == 0);
        // a request the game already used, or one that is not ours, is not touched by unloading
        st.restTurn = kTurn;
        st.restYaw = 0.5f;
        m.set<float>(kTurn + Turn_Request + 4, 0.25f);
        m.set<uint8_t>(kTurn + Turn_RequestOn, 1);
        CHECK(!strafe::release(m, st) && m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 && st.restTurn == 0);
    }
    {   // the turn module cannot be written: counted, nothing remembered, the two holds are unaffected
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        aimAt(m, -10, 0);
        face(m, 0);
        m.set<float>(kTurn + Turn_AnimSpeed, 0.f);
        m.blocks[kTurn].writable = false;
        strafe::apply(m, kCtrl, st);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 0);
        CHECK(strafe::apply(m, kCtrl, st).decision == Decision::faceAim);
        CHECK(holds(st) && st.restTurn == 0 && st.counters.writeFailed == 2 && turnWrites(m) == 0);
    }
    return 0;
}

// The pilot goes to the game's own view and back (view_mode.hpp), at any moment.
namespace viewmode = ac6::viewmode;
void choose(viewmode::View v) {
    viewmode::want(v);
    (void)viewmode::present(true, 0);
}
int viewCases() {
    using namespace mem::off;
    using viewmode::View;
    CHECK(viewmode::cockpit());
    {   // what is ours comes out in the first update of the normal view, the game's own request stays, and after that
        // nothing is written until the cockpit is back
        auto m = world();
        strafe::State st;
        ready(st);
        CHECK(strafe::update(m, kCtrl, st).reason == Reason::holding && holds(st));
        m.set<int32_t>(kRequests, 2);  // a weapon fires
        choose(View::normal);
        m.writes.clear();
        CHECK(strafe::update(m, kCtrl, st).reason == Reason::disabled && holdsNothing(st) && st.normalView);
        CHECK(requests(m) == 1 && lockType(m) == 0 && wroteOnly(m, 1, 1) && st.enabled);
        m.writes.clear();
        for (int i = 0; i < 5; ++i) CHECK(strafe::update(m, kCtrl, st).decision == Decision::native);
        CHECK(m.writes.empty());
        m.set<int32_t>(kRequests, 0);
        choose(View::cockpit);
        CHECK(strafe::update(m, kCtrl, st).reason == Reason::holding && holds(st) && requests(m) == 1 && lockType(m) == 2);
        // switched off for good stays off in both views
        st.enabled = false;
        strafe::update(m, kCtrl, st);
        m.writes.clear();
        for (const auto v : {View::normal, View::cockpit}) {
            choose(v);
            CHECK(strafe::update(m, kCtrl, st).reason == Reason::disabled && m.writes.empty());
        }
    }
    {   // a turn asked for and not begun yet does not begin in the normal view
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        m.set<int32_t>(kMoveState + MoveState_State, 0);
        m.set<float>(kTurn + Turn_BaseSpeed, 0.f);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 0);
        face(m, 0);
        aimAt(m, 100, 0);
        for (int i = 0; i < 3; ++i) strafe::update(m, kCtrl, st);
        CHECK(m.at<uint8_t>(kTurn + Turn_OneShotOn) == 1 && m.at<uint8_t>(kTurn + Turn_RequestOn) == 1);
        choose(View::normal);
        strafe::update(m, kCtrl, st);
        CHECK(m.at<uint8_t>(kTurn + Turn_OneShotOn) == 0 && m.at<uint8_t>(kTurn + Turn_RequestOn) == 0 && holdsNothing(st));
        choose(View::cockpit);
    }
    {   // started in the normal view: never a write
        auto m = world();
        strafe::State st;
        ready(st).restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        st.follow = strafe::kFollowAll;
        choose(View::normal);
        for (int i = 0; i < 5; ++i) strafe::update(m, kCtrl, st);
        CHECK(m.writes.empty() && holdsNothing(st));
        choose(View::cockpit);
    }
    // The switch in the middle of a fast turn to the aim, standing and boosting, with the game's own turn limiter (as in
    // restCases). In the normal view the game wants the body to stay where it is: it must not swing on. Back in the
    // cockpit the body goes on from there, never faster than our own speed, and ends on the aim.
    for (const bool boost : {false, true}) for (const float hz : {30.f, 60.f, 120.f}) {
        auto m = world();
        strafe::State st;
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        st.follow = strafe::kFollowAll;
        const float rowSpeed = boost ? 540.f : 0.f, rowAccel = boost ? 450.f : 9999999.f;
        const float fastest = boost ? strafe::kFollowSpeed : strafe::kRestDefaultSpeed;
        m.set<int32_t>(kMoveState + MoveState_State, boost ? 1 : 0);
        m.set<int32_t>(kAimTurn + AimTurn_Motion, boost ? 20210 : 0);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, boost ? 1 : 0);
        m.set<float>(kTurn + Turn_BaseSpeed, rowSpeed);
        m.set<float>(kTurn + Turn_AnimSpeed, boost ? -1.f : 0.f);
        m.set<float>(kTurn + Turn_Velocity, 0.f);
        m.set<float>(kTurnRow + TurnRow_Accel, rowAccel);
        constexpr float rad = strafe::kPi / 180;
        const float dt = 1 / hz;
        const int off = 4, on = off + static_cast<int>(hz), end = on + static_cast<int>(hz);
        float body = 0, atSwitch = 0, swung = 0, fastestSeen = 0;
        const float aim = 170 * rad;
        for (int n = 0; n < end; ++n) {
            if (n == off) { choose(View::normal); atSwitch = body; }
            if (n == on) choose(View::cockpit);
            const bool normal = n > off && n <= on;  // the first update after a switch still has the turn of before
            const bool once = m.at<uint8_t>(kTurn + Turn_OneShotOn) == 1;
            const float top = (once ? f32(m, kTurn + Turn_OneShotSpeed) : rowSpeed) * rad, accel = once ? 999999.f : rowAccel, a = accel * rad;
            const float target = normal ? atSwitch : boost || m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 ? aim : body;
            const float was = f32(m, kTurn + Turn_Velocity), left = strafe::wrapPi(target - body), remaining = std::fabs(left), step = a * dt;
            float change = std::clamp(2 * left / dt - 2 * was, -step, step);
            const float next = std::clamp(was + change, -top, top);
            if (remaining > 1.2e-7f && next * next / (2 * remaining) > a) {
                const float slow = was * was / (2 * remaining);
                change = std::clamp(dt * (was > 0 ? -slow : slow), -step, step);
            }
            float now = std::clamp(was + change, -top, top);
            float turn = (was + now) / 2 * dt;
            if (now * was < 0 && std::fabs(turn) >= remaining) { turn = left; now = 0; }
            m.set<float>(kTurn + Turn_MaxAccel, accel);
            m.set<float>(kTurn + Turn_Velocity, now);
            m.set<uint8_t>(kTurn + Turn_OneShotOn, 0);
            m.set<uint8_t>(kTurn + Turn_RequestOn, 0);
            face(m, body);
            aimAt(m, -100 * std::sin(aim), -100 * std::cos(aim));
            strafe::update(m, kCtrl, st);
            body = strafe::wrapPi(body + turn);
            fastestSeen = std::max(fastestSeen, std::fabs(turn));
            if (n >= off && n < on) swung = std::max(swung, std::fabs(strafe::wrapPi(body - atSwitch)));
            if (n == off) CHECK(holdsNothing(st) && f32(m, kTurn + Turn_Velocity) == 0.f);
            if (n > off && n < on) CHECK(m.at<uint8_t>(kTurn + Turn_OneShotOn) == 0 && m.at<uint8_t>(kTurn + Turn_RequestOn) == 0);
        }
        const float one = fastest * dt + 0.1f;  // degrees in one update
        if (swung > one * rad || fastestSeen > one * rad || std::fabs(strafe::wrapPi(aim - body)) > 0.1f * rad)
            std::printf("view switch, %s at %.0f Hz: swung on %.2f deg, fastest %.2f deg per update, ended %.2f deg off the aim\n",
                        boost ? "boost" : "standing", hz, swung / rad, fastestSeen / rad, strafe::wrapPi(aim - body) / rad);
        CHECK(swung <= one * rad && fastestSeen <= one * rad && std::fabs(strafe::wrapPi(aim - body)) <= 0.1f * rad);
        CHECK(st.counters.writeFailed == 0 && st.counters.restForeign == 0);
    }
    choose(View::cockpit);
    return 0;
}

// An AC on tracks: known by its row of the turn, and the three rules for it.
constexpr strafe::Sample kDriving = with(kFree, [](auto& s) { s.tank = true; s.motion = 20110; });
constexpr strafe::Policy tanks(strafe::TankRule t) { strafe::Policy p; p.tank = t; return p; }
static_assert(strafe::decide(kDriving, tanks(strafe::TankRule::off)).reason == Reason::tracks);
static_assert(strafe::decide(kDriving, tanks(strafe::TankRule::type)).typeOnly && !strafe::decide(kDriving, tanks(strafe::TankRule::own)).typeOnly);
static_assert(!strafe::decide(kFree, tanks(strafe::TankRule::type)).typeOnly && strafe::decide(kFree, tanks(strafe::TankRule::off)).reason == Reason::holding);
static_assert(strafe::tankRow(13000000) && strafe::tankRow(13200100) && !strafe::tankRow(12000020) && !strafe::legsRow(-1) && !strafe::legsRow(0) && strafe::legsRow(11000090));
int tankCases() {
    using namespace mem::off;
    using strafe::TankRule;
    const auto tank = [](int row, float speed, float accel, int motion) {
        auto m = world();
        m.set<int32_t>(kTurn + Turn_RowId, row);
        m.set<int32_t>(kAimTurn + AimTurn_Motion, motion);
        m.set<uint8_t>(kCtrl + Ctrl_TurnToMove, 0);
        m.set<float>(kTurn + Turn_BaseSpeed, 60.f);        // what the row has while the aim is asked for
        m.set<float>(kTurnRow + TurnRow_Speed, speed);
        m.set<float>(kTurnRow + TurnRow_Accel, accel);
        aimAt(m, 100, 0);
        return m;
    };
    const auto on = [](strafe::State& st, TankRule rule) {
        ready(st);
        st.restMode = static_cast<uint8_t>(RestMode::requestAndSpeed);
        st.follow = strafe::kFollowDefault;
        st.tankRule = static_cast<uint8_t>(rule);
    };
    // Off: nothing of ours, and what other legs left in is taken out.
    {
        auto m = tank(13000000, 320.f, 350.f, 20110);
        strafe::State st;
        on(st, TankRule::off);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::tracks && m.writes.empty() && holdsNothing(st));
        m.set<int32_t>(kTurn + Turn_RowId, 11000000);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding && holds(st) && requests(m) == 1);
        m.set<int32_t>(kTurn + Turn_RowId, 13200020);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::tracks && holdsNothing(st) && requests(m) == 0 && lockType(m) == 0);
        m.set<int32_t>(kTurn + Turn_RowId, -1);            // a motion without a row: the legs are still the same
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::tracks && holdsNothing(st));
    }
    // The lock type alone: no request, no speed, no facing request.
    {
        auto m = tank(13100000, 320.f, 350.f, 20110);
        strafe::State st;
        on(st, TankRule::type);
        for (int i = 0; i < 5; ++i) CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding);
        CHECK(lockType(m) == mem::kLockTypeOverrideFixed && requests(m) == 0 && st.heldShoot == 0 && st.heldLockType == kLockType);
        CHECK(m.at<uint8_t>(kTurn + Turn_OneShotOn) == 0 && m.at<uint8_t>(kTurn + Turn_RequestOn) == 0 && st.counters.restRequests == 0);
        strafe::release(m, st);
        CHECK(lockType(m) == 0 && holdsNothing(st));
    }
    // Both: driving, in the air, in an assault boost and braking the hull has the row's own speed and limit; standing as other legs.
    for (const int motion : {20110, 20520, 122900, 26810, 28210}) {
        auto m = tank(13000020, 200.f, 250.f, motion);
        strafe::State st;
        on(st, TankRule::own);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding && holds(st));
        CHECK(m.at<uint8_t>(kTurn + Turn_RequestOn) == 1 && m.at<uint8_t>(kTurn + Turn_OneShotOn) == 1);
        CHECK(f32(m, kTurn + Turn_OneShotSpeed) == 200.f && f32(m, kTurn + Turn_OneShotAccel) == 250.f);
        // The same on other legs: no limit where the row has one.
        auto o = tank(12000020, 200.f, 250.f, 20210);
        strafe::State other;
        on(other, TankRule::own);
        CHECK(strafe::apply(o, kCtrl, other).reason == Reason::holding && o.at<uint8_t>(kTurn + Turn_OneShotOn) == 1);
        CHECK(f32(o, kTurn + Turn_OneShotSpeed) == strafe::kFollowSpeed && f32(o, kTurn + Turn_OneShotAccel) == 0.f);
    }
    // A row without a limit has none; an animation that asks for a speed, a blade and a stagger keep theirs.
    {
        auto m = tank(13000080, 400.f, 9999999.f, 20110);
        strafe::State st;
        on(st, TankRule::own);
        CHECK(strafe::apply(m, kCtrl, st).reason == Reason::holding && f32(m, kTurn + Turn_OneShotSpeed) == 400.f && f32(m, kTurn + Turn_OneShotAccel) == 0.f);
        for (const float anim : {0.f, 15.f, 90.f}) {
            auto h = tank(13000020, 200.f, 250.f, 25200);
            h.set<float>(kTurn + Turn_AnimSpeed, anim);
            strafe::State s2;
            on(s2, TankRule::own);
            CHECK(strafe::apply(h, kCtrl, s2).reason == Reason::holding && h.at<uint8_t>(kTurn + Turn_OneShotOn) == 0);
        }
        for (const int motion : {39000, 5300}) {
            auto h = tank(13000000, 200.f, 250.f, motion);
            strafe::State s2;
            on(s2, TankRule::own);
            CHECK(strafe::apply(h, kCtrl, s2).reason == Reason::holding && h.at<uint8_t>(kTurn + Turn_OneShotOn) == 0);
        }
    }
    return 0;
}

// The vtable-slot replacement itself: the stub must hand `this` to the handler
// and then run the game's function with untouched arguments (rcx, xmm1).
struct Object;
using PostModules = void (*)(Object*, float);
struct Object { const PostModules* vtable; int calls; float dt; Object* self; uint8_t flagAtCall; uint8_t flag; };
void gamePostModules(Object* self, float dt) {
    ++self->calls;
    self->dt = dt;
    self->self = self;
    self->flagAtCall = self->flag;
}
void testHandler(ervr::MidHookRegs* regs, void* userdata) {
    auto self = reinterpret_cast<Object*>(regs->rcx);
    if (userdata == self) self->flag = 0;  // what apply() does for the local player
}
int stubCases() {
    // a read-only "vtable" page like .rdata
    const auto table = static_cast<PostModules*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    CHECK(table);
    PostModules volatile original = gamePostModules;
    table[13] = original;  // +0x68
    DWORD old{};
    CHECK(VirtualProtect(table, 0x1000, PAGE_READONLY, &old));
    Object player{table, 0, 0, nullptr, 9, 1}, other{table, 0, 0, nullptr, 9, 1};
    const auto slot = reinterpret_cast<uintptr_t>(table) + mem::off::Ctrl_VtPostModules;
    CHECK(slot == reinterpret_cast<uintptr_t>(&table[13]));

    const auto stub = ervr::MidHookMakeStub(reinterpret_cast<void*>(static_cast<PostModules>(original)), testHandler, &player);
    CHECK(stub);
    CHECK(strafe::detail::writeSlot(slot, reinterpret_cast<uintptr_t>(stub)));
    MEMORY_BASIC_INFORMATION info{};
    CHECK(VirtualQuery(table, &info, sizeof(info)) && info.Protect == PAGE_READONLY);  // protection restored
    CHECK(reinterpret_cast<void*>(table[13]) == stub);

    Object* volatile a = &player;
    Object* volatile b = &other;
    a->vtable[13](a, 0.25f);
    b->vtable[13](b, 0.5f);
    CHECK(player.calls == 1 && player.dt == 0.25f && player.self == &player);
    CHECK(other.calls == 1 && other.dt == 0.5f && other.self == &other);
    // the handler ran before the game's function, and only touched its own object
    CHECK(player.flagAtCall == 0 && other.flagAtCall == 1);

    // the production handler on a non-AC6 process: counts the update, changes nothing
    const auto before = strafe::state().counters.updates.load();
    const auto real = ervr::MidHookMakeStub(reinterpret_cast<void*>(static_cast<PostModules>(original)),
                                            strafe::detail::onPostModules, nullptr);
    CHECK(real && strafe::detail::writeSlot(slot, reinterpret_cast<uintptr_t>(real)));
    player.flag = 1;
    a->vtable[13](a, 0.125f);
    CHECK(player.calls == 2 && player.dt == 0.125f && player.flagAtCall == 1);
    CHECK(strafe::state().counters.updates.load() == before + 1);

    // the slow status line: only after a local update, at most once per period
    auto& counters = strafe::state().counters;
    CHECK(!strafe::report(0));
    counters.local = 5;
    counters.raised = 3;
    counters.heldAim = 4;
    counters.lastReason = static_cast<uint8_t>(Reason::holding);
    const auto first = strafe::report(1000);
    CHECK(first && first->local == 5 && first->raised == 3 && first->heldAim == 4 && first->writeFailed == 0);
    CHECK(first->last == Reason::holding && !first->holding && !first->strafing && first->typeSet == 0);
    const auto line = strafe::text(*first);
    CHECK(std::string_view(line.data()).find("local=5 holding=0 strafing=0 raised=3 ") != std::string_view::npos);
    CHECK(std::string_view(line.data()).find(" typeSet=0 typeCleared=0 typeForgotten=0 writeFailed=0 ") != std::string_view::npos);
    CHECK(std::string_view(line.data()).find(" heldAim=4 heldTravel=0 heldAnimTurn=0 heldOtherState=0 last=holding target=0 targetAsked=") != std::string_view::npos);
    CHECK(std::string_view(line.data()).ends_with("rest=0 restRequests=0 restSpeeds=0 restDropped=0 restForeign=0 restSettled=0 move=0 moveSpeeds=0 moveRequests=0 lockRequests=0 view=cockpit"));
    counters.local = 6;
    CHECK(!strafe::report(10999));
    CHECK(strafe::report(11000) && !strafe::report(30000));
    counters.local = 0;
    counters.raised = 0;
    counters.heldAim = 0;
    strafe::uninstall();  // nothing installed, nothing held: no effect

    // restore, as uninstall() does
    CHECK(strafe::detail::writeSlot(slot, reinterpret_cast<uintptr_t>(static_cast<PostModules>(original))));
    a->vtable[13](a, 1.f);
    CHECK(player.calls == 3 && player.dt == 1.f);
    CHECK(!strafe::detail::writeSlot(0x1000, 0));  // unmapped slot: reported, no crash
    return 0;
}

// 217: a melee lunge has to be as long with the strafe as without it. A character in this process, with what the condition reads;
// the game's condition as exe+0x7D92D0 has it; and the way from the lunge to the swing as in the tables of the ten weapons.
struct Chr {
    uintptr_t vtable[0xE0]{};
    alignas(8) uint8_t body[0x400]{}, modules[0x200]{};
    std::vector<uint8_t> weapons = std::vector<uint8_t>(0x3C500);
    int asks[4]{};
    bool passed{};
    static Chr*& now() { static Chr* c{}; return c; }
    bool target{}, fixed{};
    Chr() {
        const auto at = [](void* p) { return reinterpret_cast<uintptr_t>(p); };
        const auto put = [](void* p, uintptr_t v) { std::memcpy(p, &v, sizeof(v)); };
        vtable[0x640 / 8] = vtable[0x698 / 8] = reinterpret_cast<uintptr_t>(+[](uintptr_t) { return now()->target; });
        vtable[0x648 / 8] = reinterpret_cast<uintptr_t>(+[](uintptr_t) { return now()->fixed; });
        vtable[0x650 / 8] = reinterpret_cast<uintptr_t>(+[](uintptr_t) { return false; });
        put(body, at(vtable));
        put(body + Chr_Modules, at(modules));
        put(modules + mem::off::Mod_AimTurn, at(weapons.data()));
        now() = this;
    }
    [[nodiscard]] uintptr_t address() { return reinterpret_cast<uintptr_t>(body); }
    void override_(int32_t n) { std::memcpy(weapons.data() + mem::off::AimTurn_LockTypeOverride, &n, sizeof(n)); }
};
bool gameCondition(void* self, uintptr_t chr, const int32_t* kind, uintptr_t fourth) {
    auto& c = *Chr::now();
    c.passed = self == &c && fourth == 77;
    ++c.asks[*kind];
    int32_t over{};
    std::memcpy(&over, c.weapons.data() + mem::off::AimTurn_LockTypeOverride, sizeof(over));
    if (over) return over != 4 && *kind == over - 1;
    const auto vt = *reinterpret_cast<const uintptr_t*>(chr);
    const auto own = [&](uint32_t at) { return (*reinterpret_cast<const lockkind::TargetHeld*>(vt + at))(chr); };
    return *kind == 0 ? own(0x698) : *kind == 1 ? own(0x648) : *kind == 2 ? own(0x640) && own(0x648) : own(0x650);
}
struct Row { lockkind::Condition ask; uintptr_t rest[2]; };
// Metres until the swing begins, `away` metres in front of the enemy: 214 m/s, 60 updates a second, at most 0.72 s.
float lunge(const Row& row, Chr& c, float away) {
    const int32_t targetHeld = 0;
    float gone = 0;
    for (int update = 1; update < 1000; ++update) {
        gone += 214.f / 60;
        const bool there = gone >= away - 10 || update >= 43;  // 17. 22 is there from the first update on, as in the game
        if (there || !row.ask(&c, c.address(), &targetHeld, 77)) break;
    }
    return gone;
}
int lungeCases() {
    const auto page = static_cast<Row*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    CHECK(page);
    page[0] = {gameCondition, {1, 2}};
    DWORD old{};
    CHECK(VirtualProtect(page, 0x1000, PAGE_READONLY, &old));
    const Row& row = *page;
    const auto slot = reinterpret_cast<uintptr_t>(page);
    Chr c;
    constexpr int32_t ours = mem::kLockTypeOverrideFixed;
    const auto run = [&](bool strafing, bool target, bool fixed, float away) {
        c.target = target;
        c.fixed = fixed;
        c.override_(strafing ? ours : 0);
        return lunge(row, c, away);
    };
    // the fault, with the game's function alone: a target in front, and the lunge of one update
    CHECK(run(false, true, false, 80) > 65 && run(true, true, false, 80) < 5);
    CHECK(lockkind::attach(slot, gameCondition));
    CHECK(!lockkind::attach(slot, gameCondition));  // once
    CHECK(page[0].ask == &lockkind::answer && page[0].rest[0] == 1 && page[0].rest[1] == 2 && lockkind::inPlace(mem::process(), slot));
    for (const bool target : {false, true})
        for (const bool fixed : {false, true})
            for (const float away : {15.f, 40.f, 80.f, 120.f, 200.f}) {
                const float own = run(false, target, fixed, away), strafing = run(true, target, fixed, away);
                CHECK(own == strafing);
                CHECK(target ? own > std::min(away - 10, 150.f) - .1f : own < 5);
            }
    CHECK(lockkind::asked.load() > 0 && lockkind::held.load() > 0 && lockkind::held.load() < lockkind::asked.load());
    // Every other question goes to the game's function, and so does kind 0 under any override but ours: the walk is what it was.
    for (int32_t over = 0; over <= 4; ++over)
        for (int32_t kind = 0; kind < 4; ++kind)
            for (const bool target : {false, true})
                for (const bool fixed : {false, true}) {
                    c.target = target;
                    c.fixed = fixed;
                    c.override_(over);
                    const int before = c.asks[kind];
                    const bool said = page[0].ask(&c, c.address(), &kind, 77), mine = over == ours && kind == 0;
                    CHECK(c.asks[kind] == before + (mine ? 0 : 1));
                    CHECK(mine || c.passed);  // all four arguments as they came
                    CHECK(said == (mine ? target : gameCondition(&c, c.address(), &kind, 77)));
                }
    CHECK(lockkind::detach(slot) && page[0].ask == gameCondition && !lockkind::inPlace(mem::process(), slot));
    lockkind::original = nullptr;
    // which game it goes into: the row and the player's own answer have to be the ones we know
    Fake m = world();
    const auto b = m.imageBase;
    CHECK(!lockkind::hookable(m));
    m.map(b + lockkind::kSignature.rva, lockkind::kSignature.size, false);
    for (uint8_t i = 0; i < lockkind::kSignature.size; ++i) m.set<uint8_t>(b + lockkind::kSignature.rva + i, lockkind::kSignature.bytes[i]);
    m.map(b + mem::rva::PlayerInsVtable, 0x700, false);
    CHECK(!lockkind::hookable(m));
    m.set<uintptr_t>(b + mem::rva::PlayerInsVtable + lockkind::kVtTargetHeld, b + lockkind::kTargetHeldRva);
    CHECK(lockkind::hookable(m));
    m.set<uintptr_t>(b + lockkind::kRow, 0x1234);
    CHECK(!lockkind::hookable(m) && !lockkind::attach(m) && !lockkind::original.load());
    return 0;
}
}  // namespace

int main() {
    CHECK(lungeCases() == 0);
    CHECK(versionCases() == 0);
    CHECK(resolverCases() == 0);
    CHECK(applyCases() == 0);
    CHECK(sequenceCases() == 0);
    CHECK(processCases() == 0);
    CHECK(restCases() == 0);
    CHECK(viewCases() == 0);
    CHECK(tankCases() == 0);
    CHECK(stubCases() == 0);
    std::printf("locomotion_strafe ok\n");
    return 0;
}
