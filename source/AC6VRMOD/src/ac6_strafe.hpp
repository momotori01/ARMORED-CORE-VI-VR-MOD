#pragma once
// Always-on aim-facing for the local AC ("strafe" movement without the fixed lock).
//
// Stock AC6 walks and boosts toward the stick and turns the body that way,
// unless the fixed lock (R3) is on: then the body stays on the aim and the
// left stick moves the AC sideways and backward with the game's own strafe
// animations and speeds. This file makes the game choose that second way of
// moving all the time, by holding two values of the local player:
//
//  1. The behaviour's lock type override (module at Mod_AimTurn, int +0x3C460)
//     = 2. The behaviour condition exe+0x7D92D0 then answers "the fixed lock is
//     on", which is what selects the strafe walk instead of walk-and-turn.
//     Nothing about the lock itself changes: no target, no lock state, no
//     camera value is written.
//  2. One "turn the body to the aim" request in the shoot module
//     (CSChrShootModule+0x20, +1 once, -1 when it ends). Firing weapons use the
//     same counter. While it is above zero the turn module keeps the body on
//     the aim point (exe+0x8FB68A).
//
// Speed, acceleration, animation and the movement vector stay the game's: the
// add-on writes no position, velocity or input.
//
// Both are held only while the pad drives the local player, and never during
// the game's own fixed lock (then everything is stock). If either value cannot
// be read, or the override holds a value that is not ours, nothing is held:
// the request alone would turn the body to the aim while the AC still walks
// "forward", which moves it where the stick does not point (measured).
//
// Measured on the game (docs/locomotion_strafe.md): with both held, left and
// right stick presses move the AC straight sideways with the body within 0.06
// degrees of the aim, also at the start of a walk from rest. Not covered: at
// rest the body does not turn when the camera turns (measured), and boost has
// not been measured.
//
// Turning at rest (third part, RestPolicy, on by default, AC6VR_FACE_AIM_REST=0
// switches it off):
// while the AC stands, the two values above do not turn the body. Measured in
// a mission: the standing state picks a row of turn numbers whose speed is 0
// (CSChrTurnModule+0x10 = 11000090; walking uses 11000000, 360 degrees per
// second). The turn module accepts a facing request (+0xA0, used once per
// update) and a one-shot turn speed (+0xB8/+0xBC/+0xC0, the setter its
// animation events use). With the mode on, in updates where the game itself
// chose "face the aim" - or in the sideways-walk state that stays behind for a
// second or two after a walk, where the game aims at the same point but with
// turn speed 0 - the add-on writes the aim's yaw as that request and,
// where the row in use has no speed, the walking row's speed as the one-shot.
// Both are consumed by the game in the same update, so nothing stays behind.
//
// Turning while boosting (fourth part, planFollow, AC6VR_FACE_AIM_MOVE): the body already turns to the aim there, but
// late. The rows for boost and air limit how fast the turn may speed up (450 and 360 degrees per second squared, walking
// has no limit), the motion that ends a boost holds the turn at 15 degrees per second, and the peak of a quick boost
// turns to the thrust instead. The headset's view sits on the torso, so the view was late too: 10 to 60 degrees behind
// the stick. The same two inputs as at rest give those updates the turn of the walk. Movement stays the game's. Only in
// the motions of walking, boosting and quick boosting: assault boost, weapons and blades keep their own turning.
//
// The fixed lock (planLocked, kFollowLocked of AC6VR_FACE_AIM_MOVE): with it on, the game turns the body to the target
// and leaves the pilot's view where it is. The lock is off while the right stick moves the view and on again as soon as
// the stick rests: 228 times in one fight, and the body swung 6 degrees between target and view each time. With this
// part on, the lock changes nothing here: both values stay in, and as long as there is a target the body is asked to face
// the aim. Also before the lock comes on: a request counts from the next update on, and in the one between the body would
// jump 2 degrees. (So with a target in sight the body follows the stick one update late.) The lock itself, its camera and
// the weapons stay the game's. While a weapon fires at the target the turn is the game's, too (kFollowFiring): it brings the
// arms round to a target at the side.
//
// The normal view (view_mode.hpp, State::normalView): the game as it is. Same as switched off, at any moment, also in
// a mission: what is ours comes out in that update, and a turn still running at the speed we gave it stops where the
// body is. Back in the cockpit the body turns from there to the aim, as fast as the walk turns.
//
// Evidence, offsets and the measurements are in docs/ac6_memory_map.md and
// docs/locomotion_strafe.md. Offline only.
#include "ac6_mem.hpp"
#include <atomic>
#include <cmath>

namespace ac6::strafe {

// The counter is a handful at most (one per firing weapon). Anything outside
// this range is not the field we know: leave it alone.
constexpr int32_t kMaxRequests = 64;

// One character update of the local player, as far as it could be read.
// nullopt / 0 always means "could not be read": the decision is then native.
struct Sample {
    bool supported{};                  // 1.09 sites matched (hookable at install)
    bool enabled{};                    // feature switch
    bool local{};                      // this ChrCtrl is the local player's
    uintptr_t player{};                // the local PlayerIns
    std::optional<bool> padDriven;     // its controller is the pad-driven class (mem::padDriven).
                                       // The garage AC is not.
    uintptr_t shoot{};                 // its CSChrShootModule (vtable checked), 0 = not there
    std::optional<int32_t> requests;   // Shoot+0x20 as it is now, ours included
    std::optional<bool> riding;        // CSChrRideModule engaged
    std::optional<uint64_t> lockTarget;// PlayerIns+0x2F0, mem::kNoHandle = none
    std::optional<uint8_t> turnToMove; // ChrCtrl+0x255 as the game just wrote it. Statistics only
    std::optional<int32_t> moveState;  // movement state as the game reads it (0 = ordinary). Used by planRest and statistics
    uintptr_t lockType{};              // address of the behaviour's lock type override, 0 = module not there
    std::optional<int32_t> lockTypeNow;// its value, ours included (0 = none)
    std::optional<bool> fixedLock;     // the game's own fixed lock (R3) is on
    std::optional<int32_t> moveNow;    // MoveState_State alone: back to 0 one update before a walk's row goes away
    std::optional<int32_t> motion;     // the motion playing now. Used by planFollow
    std::optional<int32_t> weapons;    // how many weapons fire just now (ActionFlag+0x54). Used by planLocked
    bool tank{};                       // it drives on tracks (tankRow)
};
// Tracks have no motions of going sideways: they drive, forward or back. And their rows of the turn (docs/locomotion_strafe.md) know
// 60 degrees a second while the aim is asked for, 230 to 400 for driving. What of ours an AC on tracks gets:
enum class TankRule : uint8_t {
    off,   // nothing: it drives as the game has it
    type,  // the lock type override alone, as under the game's fixed lock
    own    // both, and the turn has the driving speed and the limit of the row in use (planTank)
};
constexpr TankRule kTankRule = TankRule::type;
// The rows of the turn by legs: 10000000 two legs, 11000000 reverse joints, 12000000 four legs, 13000000 to 13200000 tracks.
[[nodiscard]] constexpr bool legsRow(int32_t id) noexcept { return id >= 10'000'000 && id < 14'000'000; }
[[nodiscard]] constexpr bool tankRow(int32_t id) noexcept { return id >= 13'000'000 && id < 14'000'000; }
constexpr uint32_t kActionFlag_Weapons = 0x54;
struct Policy {
    // Hold no request while the FCS holds a target handle (the stock rule then
    // applies: face the aim only while firing).
    bool nativeWhileTargeted{};
    // The fixed lock is no exception: hold both, and planLocked keeps the body on the aim.
    bool holdWhileLocked{};
    TankRule tank{kTankRule};
};
enum class Decision : uint8_t { native, faceAim };
enum class Reason : uint8_t {
    none, unsupported, disabled, notLocal, notPadDriven, shootUnknown, countUnknown, countUnexpected,
    rideUnknown, riding, lockUnknown, targeted, holding,
    fixedLockUnknown, fixedLocked, lockTypeUnknown, lockTypeForeign, shutDown, tracks
};
struct Verdict {
    Decision decision{Decision::native};
    Reason reason{Reason::none};
    bool typeOnly{};  // faceAim without the request (TankRule::type)
};

// Where our two values currently sit. The modules die with their character, so
// a hold on another player or module needs no release: it is simply gone.
struct Hold {
    uintptr_t player{}, shoot{};
    uintptr_t lockType{};  // where we set the lock type override, 0 = not set by us
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return shoot != 0 || lockType != 0; }
    [[nodiscard]] constexpr bool on(const Sample& s) const noexcept {
        return shoot != 0 && shoot == s.shoot && player == s.player;
    }
    [[nodiscard]] constexpr bool typeOn(const Sample& s) const noexcept {
        return lockType != 0 && lockType == s.lockType && player == s.player;
    }
};

// The game's motions of an AC that is shot down, on the ground and in the air (docs/downed_ac.md). In a sortie with friends it
// lies there with AP 1 and is still driven by the pad (coop_down_native.hpp), but a machine without power does not turn.
[[nodiscard]] constexpr bool shutDownMotion(int32_t motion) noexcept { return motion >= 10000 && motion < 10200; }

// Should our two values be in the game after this update?
[[nodiscard]] constexpr Verdict decide(const Sample& s, Policy policy = {}, Hold hold = {}) noexcept {
    if (!s.supported) return {Decision::native, Reason::unsupported};
    if (!s.enabled) return {Decision::native, Reason::disabled};
    if (!s.local) return {Decision::native, Reason::notLocal};
    // Garage, demo and anything not driven by the pad.
    if (!s.padDriven || !*s.padDriven) return {Decision::native, Reason::notPadDriven};
    if (!s.shoot) return {Decision::native, Reason::shootUnknown};
    if (!s.requests) return {Decision::native, Reason::countUnknown};
    if (*s.requests < 0 || *s.requests > kMaxRequests) return {Decision::native, Reason::countUnexpected};
    // The game's own rule puts riding before everything else.
    if (!s.riding) return {Decision::native, Reason::rideUnknown};
    if (*s.riding) return {Decision::native, Reason::riding};
    if (s.motion && shutDownMotion(*s.motion)) return {Decision::native, Reason::shutDown};
    if (s.tank && policy.tank == TankRule::off) return {Decision::native, Reason::tracks};
    if (!s.lockTarget) return {Decision::native, Reason::lockUnknown};
    if (policy.nativeWhileTargeted && *s.lockTarget != mem::kNoHandle)
        return {Decision::native, Reason::targeted};
    // The fixed lock is the game's own version of all this, but it faces the target, not the aim.
    if (!s.fixedLock) return {Decision::native, Reason::fixedLockUnknown};
    if (*s.fixedLock && !policy.holdWhileLocked) return {Decision::native, Reason::fixedLocked};
    // The override must be free (0) or already ours. Without it the request
    // alone would be worse than stock, so it is all or nothing.
    if (!s.lockType || !s.lockTypeNow) return {Decision::native, Reason::lockTypeUnknown};
    if (*s.lockTypeNow != 0 && !(*s.lockTypeNow == mem::kLockTypeOverrideFixed && hold.typeOn(s)))
        return {Decision::native, Reason::lockTypeForeign};
    return {Decision::faceAim, Reason::holding, s.tank && policy.tank == TankRule::type};
}

enum class Step : uint8_t {
    none,
    raise,    // put our request in: counter + 1
    restore,  // ours should be in but the counter is 0 (the module was rebuilt in place): counter = 1
    release,  // take ours out: counter - 1
    forget    // ours went away with its module, or the counter cannot be trusted: no write
};
struct Plan {
    Step step{Step::none};
    int32_t value{};  // what Shoot+0x20 becomes for raise / restore / release
};
[[nodiscard]] constexpr Plan plan(const Sample& s, Verdict verdict, Hold hold) noexcept {
    if (verdict.decision == Decision::faceAim && !verdict.typeOnly) {
        if (!hold.on(s)) return {Step::raise, *s.requests + 1};
        if (*s.requests == 0) return {Step::restore, 1};
        return {};
    }
    if (!hold.shoot) return {};
    // Take it out only where we put it in, and only while the counter still
    // has room for it. Otherwise the game's own -1 would end up below zero.
    if (hold.on(s) && s.requests && *s.requests >= 1 && *s.requests <= kMaxRequests)
        return {Step::release, *s.requests - 1};
    return {Step::forget, 0};
}
// The same for the lock type override.
enum class TypeStep : uint8_t {
    none,
    set,     // the override is 0 and should be ours: write kLockTypeOverrideFixed
    clear,   // ours is in and should not be: write 0
    forget   // ours went away with its module, or the value is no longer ours: no write
};
[[nodiscard]] constexpr TypeStep planType(const Sample& s, Verdict verdict, Hold hold) noexcept {
    if (verdict.decision == Decision::faceAim)  // decide() made sure it is 0 or ours
        return *s.lockTypeNow == mem::kLockTypeOverrideFixed ? TypeStep::none : TypeStep::set;
    if (!hold.lockType) return TypeStep::none;
    return hold.typeOn(s) && s.lockTypeNow && *s.lockTypeNow == mem::kLockTypeOverrideFixed ? TypeStep::clear
                                                                                              : TypeStep::forget;
}

// Sites and vtable slots this feature depends on, beyond mem::supported().
constexpr std::array<mem::Signature, 16> kSignatures{{
    // TurnVelocityReset: mov dword [rcx+8],0 ; ret, and its use in TurnAmount: lea rcx,[rsi+0x58] ; call it
    {mem::rva::TurnVelocityReset, 8, {0xC7, 0x41, 0x08, 0x00, 0x00, 0x00, 0x00, 0xC3}},
    {mem::rva::TurnVelocityUse, 9, {0x48, 0x8D, 0x4E, 0x58, 0xE8, 0x4A, 0xDD, 0xFF, 0xFF}},
    // TurnAmount: cmp byte [rcx+0xB0],0 ; je (no request)
    {mem::rva::TurnAmountRequest, 9, {0x80, 0xB9, 0xB0, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x84}},
    // TurnUpdate: mov eax,[rcx+0x18C] ; mov rcx,rsi ; mov [rsi+0x30],eax
    {mem::rva::TurnUpdateAnimSpeed, 12, {0x8B, 0x81, 0x8C, 0x01, 0x00, 0x00, 0x48, 0x8B, 0xCE, 0x89, 0x46, 0x30}},
    // TurnUpdate: cmp byte [rsi+0xB8],0 ; je +0x58
    {mem::rva::TurnUpdateOneShot, 9, {0x80, 0xBE, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x74, 0x58}},
    // TurnUpdate: mov byte [rsi+0xB8],0
    {mem::rva::TurnUpdateOneShotEnd, 7, {0xC6, 0x86, 0xB8, 0x00, 0x00, 0x00, 0x00}},
    // TurnOneShotSet: movss [rcx+0xBC],xmm1 ; movss [rcx+0xC0],xmm2 (then mov byte [rcx+0xB8],1 ; ret)
    {mem::rva::TurnOneShotSet, 16, {0xF3, 0x0F, 0x11, 0x89, 0xBC, 0x00, 0x00, 0x00, 0xF3, 0x0F, 0x11, 0x91, 0xC0, 0x00, 0x00, 0x00}},
    // ShootAddRequest / ShootDropRequest: the counter is a plain +1 / -1
    {mem::rva::ShootAddRequest, 4, {0xFF, 0x41, 0x20, 0xC3}},
    {mem::rva::ShootDropRequest, 4, {0xFF, 0x49, 0x20, 0xC3}},
    // AimRequested: mov rcx,[rcx+0x320] ; mov rax,[rcx+0x130] ; cmp dword [rax+0x20],0
    {mem::rva::AimRequested + 0x0D, 16, {0x48, 0x8B, 0x89, 0x20, 0x03, 0x00, 0x00, 0x48, 0x8B, 0x81, 0x30, 0x01, 0x00, 0x00, 0x83, 0x78}},
    // CSChrTurnModule update: mov rcx,rsi ; call owner ; mov rcx,rax ; call AimRequested
    {mem::rva::TurnUpdateAimTest, 16, {0x48, 0x8B, 0xCE, 0xE8, 0x8E, 0xA3, 0xF3, 0xFF, 0x48, 0x8B, 0xC8, 0xE8, 0x76, 0x43, 0xE4, 0xFF}},
    // PadCtlUpdate: cmp byte [r8+0x255],0 ; je +7 ; call free path ; jmp +5 ; call strafe path
    {mem::rva::PadCtlUpdate + 0xCB, 15, {0x41, 0x80, 0xB8, 0x55, 0x02, 0x00, 0x00, 0x00, 0x74, 0x07, 0xE8, 0xC6, 0x35, 0x00, 0x00}},
    // MoveStateGet: mov edx,[rcx+0x40] ; test edx,edx ; mov eax,[rcx+0x20] ; cmovne eax,edx ; ret
    {mem::rva::MoveStateGet, 12, {0x8B, 0x51, 0x40, 0x85, 0xD2, 0x8B, 0x41, 0x20, 0x0F, 0x45, 0xC2, 0xC3}},
    // AimTurnDecide: add rcx,0x3BD00 ; call MoveStateGet ; test eax,eax
    {mem::rva::AimTurnDecideState, 14, {0x48, 0x81, 0xC1, 0x00, 0xBD, 0x03, 0x00, 0xE8, 0x40, 0xCE, 0xFA, 0xFF, 0x85, 0xC0}},
    // LockTypeCondition: mov rcx,[rax+0x28] ; mov eax,[rcx+0x3C460] ; test eax,eax
    {mem::rva::LockTypeCondition + 0x10, 12, {0x48, 0x8B, 0x48, 0x28, 0x8B, 0x81, 0x60, 0xC4, 0x03, 0x00, 0x85, 0xC0}},
    // FixedLockTest: mov rax,[rcx+0x31A0] ; test rax,rax ; je ; cmp byte [rax+0x1140],0
    {mem::rva::FixedLockTest, 16, {0x48, 0x8B, 0x81, 0xA0, 0x31, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x0C, 0x80, 0xB8, 0x40, 0x11}},
}};
// True when the game is the supported build, the two vtable slots still hold
// the game's own functions (nothing is installed yet, by us or anyone) and the
// behaviour's lock type condition is where we know it.
[[nodiscard]] inline bool hookable(const mem::Memory& m) noexcept {
    if (!mem::supported(m)) return false;
    for (const auto& s : kSignatures)
        if (!mem::matches(m, s)) return false;
    uintptr_t post{}, update{}, condition{};
    return mem::get(m, m.base() + mem::rva::BehaviourConditions + mem::kLockTypeConditionRow * 0x18, condition) &&
           condition == m.base() + mem::rva::LockTypeCondition &&
           mem::get(m, m.base() + mem::rva::ChrCtrlVtable + mem::off::Ctrl_VtPostModules, post) &&
           post == m.base() + mem::rva::ChrCtrlPostModules &&
           mem::get(m, m.base() + mem::rva::PadCtlVtable + mem::off::Ctl_VtUpdate, update) &&
           update == m.base() + mem::rva::PadCtlUpdate;
}

// The character's CSChrShootModule, 0 unless the slot holds exactly that class.
[[nodiscard]] inline uintptr_t shootModule(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto shoot = mem::module(m, chr, mem::off::Mod_Shoot);
    uintptr_t vtable{};
    return shoot && mem::get(m, shoot, vtable) && vtable == m.base() + mem::rva::ShootVtable ? shoot : 0;
}

// Reads one sample for `ctrl` (the ChrCtrl being updated right now).
[[nodiscard]] inline Sample sample(const mem::Memory& m, uintptr_t ctrl, bool supported, bool enabled) noexcept {
    Sample s;
    s.supported = supported;
    s.enabled = enabled;
    if (!supported || !mem::plausible(ctrl)) return s;
    const auto player = mem::localPlayer(m);
    uintptr_t owner{};
    if (!player || !mem::get(m, ctrl + mem::off::Ctrl_Owner, owner) || owner != player ||
        mem::chrCtrl(m, player) != ctrl) return s;
    s.local = true;
    s.player = player;
    s.padDriven = mem::padDriven(m, ctrl);
    s.shoot = shootModule(m, player);
    if (int32_t count{}; s.shoot && mem::get(m, s.shoot + mem::off::Shoot_ActiveCount, count)) s.requests = count;
    s.lockTarget = mem::lockTarget(m, player);
    if (uint8_t flag{}; mem::get(m, ctrl + mem::off::Ctrl_TurnToMove, flag)) s.turnToMove = flag;
    if (const auto aimTurn = mem::module(m, player, mem::off::Mod_AimTurn)) {
        const auto object = aimTurn + mem::off::AimTurn_MoveState;
        int32_t now{}, over{};
        if (mem::get(m, object + mem::off::MoveState_State, now) && mem::get(m, object + mem::off::MoveState_Override, over)) {
            s.moveState = over ? over : now;
            s.moveNow = now;
        }
        if (int32_t motion{}; mem::get(m, aimTurn + mem::off::AimTurn_Motion, motion)) s.motion = motion;
        s.lockType = aimTurn + mem::off::AimTurn_LockTypeOverride;
        if (int32_t type{}; mem::get(m, s.lockType, type)) s.lockTypeNow = type;
    }
    s.fixedLock = mem::fixedLock(m);
    if (const auto flags = mem::module(m, player, mem::off::Mod_ActionFlag))
        if (int32_t count{}; mem::get(m, flags + kActionFlag_Weapons, count)) s.weapons = count;
    uintptr_t table{}, ride{};
    if (mem::get(m, player + mem::off::Chr_Modules, table) && mem::plausible(table) &&
        mem::get(m, table + mem::off::Mod_Ride, ride)) {
        if (!ride) s.riding = false;
        else if (uintptr_t state{}; mem::plausible(ride) &&
                 mem::get(m, ride + mem::off::Ride_State, state) && mem::plausible(state)) {
            int32_t value{};
            if (mem::get(m, state + 0x50, value)) s.riding = value != 0;
        }
    }
    return s;
}

// ---------------------------------------------------------------- turning at rest
enum class RestMode : uint8_t {
    off,
    requestAndSpeed,  // the aim's yaw as a facing request, plus the one-shot speed where the row in use has none
    speedOnly,        // only the one-shot speed: the game's own turn target decides (it has a dead zone at rest)
    requestOnly       // only the facing request
};
constexpr float kPi = 3.14159265358979f;
// Into -pi..pi. Anything that is not an angle (NaN, huge) becomes 0.
[[nodiscard]] constexpr float wrapPi(float a) noexcept {
    if (!(a == a) || a > 64.f || a < -64.f) return 0.f;
    while (a > kPi) a -= 2.f * kPi;
    while (a < -kPi) a += 2.f * kPi;
    return a;
}
constexpr float kRestDeadZone = 0.001f;     // rad (0.06 degrees): closer to the aim than this, nothing is asked
// Rows that turn at once (walking 1e7, our one-shot 999999); boosting has 450. Degrees per second squared.
constexpr float kFreeAccel = 1e5f;
constexpr float kRestMinSpeed = 1.f, kRestMaxSpeed = 3600.f;  // degrees per second we are willing to write
// Base speed of the row the game uses while walking (11000000; read in the garage and in a mission).
constexpr float kRestDefaultSpeed = 360.f;
// Used unless AC6VR_FACE_AIM_REST says otherwise. Measured in missions: at rest the body follows the aim with no
// error left, and it stays out of the way while the AC walks, quick boosts, climbs and assault boosts.
constexpr RestMode kRestDefaultMode = RestMode::requestAndSpeed;
constexpr float kMinAimDistance = 1.f;      // m, horizontal: a nearer aim point has no usable yaw

// What the turn module of the local player holds in this update. nullopt / 0 = could not be read.
struct RestSample {
    uintptr_t turn{};                  // its CSChrTurnModule (vtable checked), 0 = not there
    std::optional<float> bodyYaw;      // rad, from the physics orientation
    std::optional<float> aimYaw;       // rad, yaw of (aim point - body)
    std::optional<float> baseSpeed;    // Turn_BaseSpeed
    std::optional<float> animSpeed;    // Turn_AnimSpeed
    std::optional<float> requestYaw;   // Turn_Request[1] as it is now
    std::optional<uint8_t> requestOn, oneShotOn;
    std::optional<float> accel;        // Turn_MaxAccel, as the last update left it
    std::optional<float> velocity;     // Turn_Velocity, rad per second
    std::optional<float> rowAccel;     // the same limit as the row in use has it, whatever a one-shot made of it
    std::optional<float> rowSpeed;     // the row's speed while the aim is not asked for
};
// The facing request we wrote last and where. turn 0 = none.
struct RestMemo {
    uintptr_t turn{};
    float yaw{};
};
struct RestPolicy {
    RestMode mode{RestMode::off};
    float speed{};       // degrees per second for the one-shot. 0 = the row's own, kRestDefaultSpeed where it has none
    bool anyState{};     // false: only in updates where the game itself chose "face the aim" (ChrCtrl+0x255 == 0)
    bool alwaysSpeed{};  // false: give the speed only where the row in use has none (or an animation holds it at 0)
};
struct RestPlan {
    bool request{};      // write Turn_Request = (0, yaw, 0) and Turn_RequestOn = 1
    float yaw{};
    bool speed{};        // write the one-shot speed
    float degPerSecond{};
    float accel{};       // with this limit of its change, degrees per second squared. 0 = none
    bool drop{};         // our last request is still waiting and no longer wanted: Turn_RequestOn = 0
    bool foreign{};      // a request that is not ours is waiting: everything is left alone
    bool settle{};       // write Turn_Velocity = 0
    bool active{};       // turning at rest was this update's business (planFollow stays out)
};
// The body faces the aim, yet the game still keeps a turning speed for the next update. Each update turns by the
// mean of the old and the new speed, so without an acceleration limit an update that must not turn answers +v with
// -v, and so on for good. Harmless until the row of the standing state (speed 0) comes in: that update then turns by
// v/2, away from the aim (measured: up to 4.4 degrees, back again in the next update). The game itself puts the
// speed to 0 when a turn is over (TurnVelocityReset); so do we, only while facing the aim.
[[nodiscard]] constexpr bool leftoverSpeed(const RestSample& r) noexcept {
    if (!r.bodyYaw || !r.aimYaw || !r.accel || !r.velocity || !r.requestOn || *r.requestOn != 0) return false;
    const float away = wrapPi(*r.aimYaw - *r.bodyYaw), v = *r.velocity;
    return away <= kRestDeadZone && away >= -kRestDeadZone && *r.accel >= kFreeAccel &&
           (v > 0.01f || v < -0.01f) && v < 100.f && v > -100.f;
}
// The row in use limits how fast the turn may speed up (boost, air).
[[nodiscard]] constexpr bool softRow(const RestSample& r) noexcept {
    return r.rowAccel && *r.rowAccel > 0.f && *r.rowAccel < kFreeAccel;
}
// The body's part while a weapon moves all of the AC: a blade from its lunge on, the stance of a heavy weapon. The weapon's
// own motion lies over it (docs/ac6_memory_map.md). The game holds the turn, or leads the blade to its target itself.
[[nodiscard]] constexpr bool weaponMotion(int32_t motion) noexcept { return motion == 92 || motion == 100092; }
// Motions of moving about (docs/ac6_memory_map.md): walk 201xx, boost 202xx, quick boost 227xx and 228xx, start and end
// of a boost 250xx and 252xx; in the air the same + 100000, and falling 1000xx; four legs hovering 127xxx. Not among
// them: 24xxx (the end of a walk, planRest), 268xx (assault boost: its row turns at 360 degrees per second without a
// limit), anything with a weapon: in the air (100092) that lies among the falling ones and is none of them.
[[nodiscard]] constexpr bool movingMotion(int32_t motion) noexcept {
    const int32_t m = motion >= 100000 && motion < 200000 ? motion - 100000 : motion;
    return (m >= 20000 && m < 24000) || (m >= 25000 && m < 25300) || (motion >= 100000 && motion < 100100 && !weaponMotion(motion)) ||
           (motion >= 127000 && motion < 128000);
}
// The wind-up of an assault boost, half a second. The game turns the body once to where the boost will go, a target or the
// view, and the boost goes there. Asking for the aim meanwhile is a tug-of-war: there, the request taken back, away again.
[[nodiscard]] constexpr bool windUp(int32_t motion) noexcept { return motion == 26800 || motion == 126800; }
// A blade is raised: the row that turns at 1500 degrees a second is that of nothing else, and the game leads the body to where
// the blade will go, up to the lunge (weaponMotion) and in it. The next one below it, turning on the spot, has 1200.
constexpr float kBladeSpeed = 1400.f;
[[nodiscard]] constexpr bool bladeRaised(const RestSample& r) noexcept { return r.baseSpeed && *r.baseSpeed >= kBladeSpeed; }
// Standing, and the end of a walk. Not a blade, a hit taken or a landing: those turn as the game has them.
[[nodiscard]] constexpr bool standingMotion(int32_t motion) noexcept {
    const int32_t m = motion >= 100000 && motion < 200000 ? motion - 100000 : motion;
    return ((m >= 0 && m < 100) && !weaponMotion(motion)) || (m >= 24000 && m < 25000);
}
// Where an animation that holds the turn at 0 is only in the way: the two above, and assault boost with its end (268xx, on
// tracks 282xx too). Everything else that holds the turn carries the body itself or plants it: a stagger, a hit (60xx is
// one), a blade, the catapult, the stance of a heavy weapon. With the lock on the game does not turn those either.
[[nodiscard]] constexpr bool freeToTurn(int32_t motion) noexcept {
    const int32_t m = motion >= 100000 && motion < 200000 ? motion - 100000 : motion;
    return movingMotion(motion) || standingMotion(motion) || (m >= 26800 && m < 26900) || (m >= 28200 && m < 28300);
}
// Only while both of our values are in (after this update's writes), so that
// every stock exception of decide() also switches this off.
[[nodiscard]] constexpr RestPlan planRest(const Sample& s, const RestSample& r, Verdict verdict, Hold hold,
                                          RestPolicy policy, RestMemo memo = {}) noexcept {
    RestPlan plan;
    const bool oursWaiting = memo.turn != 0 && memo.turn == r.turn && r.requestOn && *r.requestOn != 0 &&
                             r.requestYaw && *r.requestYaw == memo.yaw;
    // The sideways-walk state left over after a walk: the game's own target is the aim there too, but the row in use
    // cannot turn. While really walking the row turns by itself (360 degrees per second) and nothing is needed.
    const bool walkLeftOver = s.moveState && *s.moveState == mem::kMoveStateFaceAim && r.baseSpeed &&
                              *r.baseSpeed >= 0.f && *r.baseSpeed < kRestMinSpeed;
    // A walk that has just ended: its row still turned the body in this update, the next one has the row that cannot
    // turn, and would answer the speed kept from this one with half a step past the aim (measured: 2 to 3 degrees when
    // the camera turned until the end). We run after this update's turn was worked out and before the body takes it, so
    // the aim is new and the body is not: asking for the aim now gives the next update a row that can stop.
    // Only in the row of the walk (no acceleration limit): our one-shot would lift the limit of a boost.
    const bool walkEnded = s.moveState && *s.moveState == mem::kMoveStateFaceAim && s.moveNow && *s.moveNow == 0 &&
                           r.accel && *r.accel >= kFreeAccel && !softRow(r);
    const bool active = policy.mode != RestMode::off && verdict.decision == Decision::faceAim && hold.on(s) &&
                        hold.typeOn(s) && r.turn != 0 && !(s.motion && (weaponMotion(*s.motion) || windUp(*s.motion))) && !bladeRaised(r) &&
                        (policy.anyState || walkLeftOver || walkEnded || (s.turnToMove && *s.turnToMove == 0));
    plan.active = active;
    plan.settle = active && leftoverSpeed(r);
    if (!active) {
        plan.drop = oursWaiting;
        return plan;
    }
    const bool wantRequest = policy.mode == RestMode::requestAndSpeed || policy.mode == RestMode::requestOnly;
    const bool wantSpeed = policy.mode == RestMode::requestAndSpeed || policy.mode == RestMode::speedOnly;
    bool turning = !wantRequest;
    if (wantRequest) {
        if (!r.requestOn || !r.bodyYaw || !r.aimYaw) {
            plan.drop = oursWaiting;
            return plan;
        }
        if (*r.requestOn != 0 && !oursWaiting) {
            plan.foreign = true;
            return plan;
        }
        const float away = wrapPi(*r.aimYaw - *r.bodyYaw);
        if (away > kRestDeadZone || away < -kRestDeadZone) {
            plan.request = true;
            // (0,0,0) means "no request" to the game
            plan.yaw = *r.aimYaw < 1e-6f && *r.aimYaw > -1e-6f ? 1e-6f : *r.aimYaw;
            turning = true;
        } else {
            plan.drop = oursWaiting;
        }
    }
    // A one-shot that is already waiting (the game's own, from an animation event) is left alone.
    if (wantSpeed && turning && r.oneShotOn && *r.oneShotOn == 0 && r.baseSpeed) {
        // The row the standing state picked does not turn (a mission at rest: base speed 0).
        const bool still = r.animSpeed && *r.animSpeed >= 0.f && *r.animSpeed < 0.5f;
        const bool mine = !s.motion || freeToTurn(*s.motion);
        const bool stopped = *r.baseSpeed >= 0.f && *r.baseSpeed < kRestMinSpeed && (mine || !still);
        const bool held = still && mine;
        // The row of the walk goes away with this update. An animation that slows the turn keeps its say.
        const bool ending = walkEnded && r.animSpeed && *r.animSpeed < 0.f;
        const float speed = policy.speed > 0.f ? policy.speed : stopped ? kRestDefaultSpeed : *r.baseSpeed;
        if ((policy.alwaysSpeed || stopped || held || ending) && speed >= kRestMinSpeed && speed <= kRestMaxSpeed) {
            plan.speed = true;
            plan.degPerSecond = speed;
        }
    }
    return plan;
}

// ---------------------------------------------------------------- turning while boosting
constexpr uint8_t kFollowBoost = 1;  // rows that limit how fast the turn may speed up: no limit
constexpr uint8_t kFollowBrake = 2;  // motions that hold the turn back (the end of a boost or quick boost): turn on
constexpr uint8_t kFollowQuick = 4;  // the peak of a quick boost: face the aim, not the thrust
constexpr uint8_t kFollowAll = kFollowBoost | kFollowBrake | kFollowQuick;
constexpr uint8_t kFollowLocked = 8;  // with the fixed lock on: face the aim, not the target (planLocked)
constexpr uint8_t kFollowFiring = 16;  // ... also while a weapon fires (with kFollowLocked)
constexpr uint8_t kFollowMost = kFollowAll | kFollowLocked | kFollowFiring;
// Used unless AC6VR_FACE_AIM_MOVE says otherwise: the body faces where the camera looks, in every state of moving about.
// Seen in a real run so far: kFollowBoost (AC TEST, the view turning in a boost, by step: 10 to 45 degrees behind on average
// without it, 0.2 at most with it). kFollowFiring as well (AC TEST,
// the same input with and without it, firing at a target: 6.7 degrees off in the middle and 40 at most without it, 0.06 and 3.8
// with it; shots hit a target 10 to 42 degrees beside the aim. docs/locomotion_strafe.md).
constexpr uint8_t kFollowDefault = kFollowMost;
constexpr float kFollowSpeed = 540.f;      // degrees per second: the boost's own row
constexpr float kFollowHeldBack = 30.f;    // an animation speed up to this only holds the turn back (0 and 15 seen)
// For an update that planRest left alone.
[[nodiscard]] constexpr RestPlan planFollow(const Sample& s, const RestSample& r, Verdict verdict, Hold hold, uint8_t what,
                                            RestMemo memo = {}) noexcept {
    RestPlan plan;
    if (!what || verdict.decision != Decision::faceAim || !hold.on(s) || !hold.typeOn(s) || !r.turn || !s.motion ||
        !movingMotion(*s.motion) || !s.moveState || !r.bodyYaw || !r.aimYaw || !r.baseSpeed || !r.requestOn ||
        !r.oneShotOn || *r.oneShotOn != 0) return plan;
    const bool oursWaiting = memo.turn != 0 && memo.turn == r.turn && r.requestYaw && *r.requestYaw == memo.yaw;
    if (*r.requestOn != 0 && !oursWaiting) {
        plan.foreign = true;
        return plan;
    }
    const float base = *r.baseSpeed;
    if (!(base >= 0.f && base <= kRestMaxSpeed)) return plan;
    if (*s.moveState == mem::kMoveStateQuickBoost) {
        if (!(what & kFollowQuick)) return plan;
        plan.request = true;  // also when aligned: without it the game turns to the thrust
        plan.yaw = *r.aimYaw < 1e-6f && *r.aimYaw > -1e-6f ? 1e-6f : *r.aimYaw;
    } else if (*s.moveState == mem::kMoveStateFaceAim) {
        const bool heldBack = r.animSpeed && *r.animSpeed >= 0.f && *r.animSpeed <= kFollowHeldBack;
        // Any other speed an animation asks for is its own business.
        if (heldBack ? !(what & kFollowBrake)
                     : !(what & kFollowBoost) || !softRow(r) || !r.animSpeed || *r.animSpeed >= 0.f) return plan;
        plan.settle = *r.requestOn == 0 && leftoverSpeed(r);
    } else {
        return plan;
    }
    plan.speed = true;  // in every such update, aligned or not: a turn begun without a limit must be able to stop
    plan.degPerSecond = base > kFollowSpeed ? base : kFollowSpeed;
    return plan;
}

// The same for the updates of planRest, `plan`: falling, and what goes on in the air without the stick, is the ordinary
// state (0) in the row of the air, 360 degrees per second squared. Asked for there, but as late as in a boost. And the end
// of a boost or quick boost after the stick was let go: also state 0, held at 15 degrees per second.
[[nodiscard]] constexpr RestPlan planAir(const Sample& s, const RestSample& r, uint8_t what, RestPlan plan) noexcept {
    if (!plan.active || plan.foreign || plan.speed || !s.motion || !movingMotion(*s.motion) || !r.animSpeed ||
        !r.baseSpeed || !(*r.baseSpeed >= 0.f && *r.baseSpeed <= kRestMaxSpeed) || !r.bodyYaw || !r.aimYaw || !r.oneShotOn || *r.oneShotOn != 0) return plan;
    const bool heldBack = *r.animSpeed >= 0.f && *r.animSpeed <= kFollowHeldBack;
    if (heldBack ? !(what & kFollowBrake) : !(what & kFollowBoost) || !softRow(r) || *r.animSpeed >= 0.f) return plan;
    plan.speed = true;  // aligned or not, as above
    plan.degPerSecond = *r.baseSpeed > kFollowSpeed ? *r.baseSpeed : kFollowSpeed;
    return plan;
}

// With a target or the fixed lock, the last word on where the body turns: `plan` is what the two above made of this
// update. How fast it turns stays as it was. Asked for when aligned, too: without a request the lock turns it to the target.
[[nodiscard]] constexpr RestPlan planLocked(const Sample& s, const RestSample& r, Verdict verdict, Hold hold, uint8_t what,
                                            RestPlan plan, RestMemo memo = {}) noexcept {
    if (!(what & kFollowLocked) || verdict.decision != Decision::faceAim || !hold.on(s) || !hold.typeOn(s) || !s.fixedLock ||
        !s.lockTarget || (!*s.fixedLock && *s.lockTarget == mem::kNoHandle) || plan.request || plan.foreign || !r.turn || !r.aimYaw || !r.requestOn) return plan;
    // The updates in which the game faces the aim point: rest, and the state of walking and boosting in the motions of
    // planFollow (an assault boost goes for the target).
    const bool moving = s.moveState && *s.moveState == mem::kMoveStateFaceAim && s.motion && movingMotion(*s.motion);
    const bool standing = s.turnToMove && *s.turnToMove == 0 && s.motion && (standingMotion(*s.motion) || movingMotion(*s.motion));
    if (!moving && !standing) return plan;
    if (!(what & kFollowFiring) && (!s.weapons || *s.weapons != 0)) return plan;  // not known: as if one fired
    const bool oursWaiting = memo.turn != 0 && memo.turn == r.turn && r.requestYaw && *r.requestYaw == memo.yaw;
    if (*r.requestOn != 0 && !oursWaiting) {
        plan = {};
        plan.foreign = true;
        return plan;
    }
    plan.request = true;
    plan.drop = false;
    plan.yaw = *r.aimYaw < 1e-6f && *r.aimYaw > -1e-6f ? 1e-6f : *r.aimYaw;
    return plan;
}

// Tracks, TankRule::own, the last word on the speed: `plan` is what the others made of this update. While it does anything but
// stand, the hull turns to the aim with the speed and the limit the row has for driving. What an animation asks for stays.
[[nodiscard]] constexpr RestPlan planTank(const Sample& s, const RestSample& r, Verdict verdict, Hold hold, RestPlan plan) noexcept {
    if (!s.tank || verdict.decision != Decision::faceAim || !hold.on(s) || !hold.typeOn(s) || !r.turn || plan.foreign ||
        !s.motion || standingMotion(*s.motion) || !freeToTurn(*s.motion)) return plan;
    plan.speed = r.animSpeed && *r.animSpeed < 0.f && r.oneShotOn && *r.oneShotOn == 0 && r.rowSpeed && r.rowAccel &&
                 *r.rowSpeed >= kRestMinSpeed && *r.rowSpeed <= kRestMaxSpeed && *r.rowAccel > 0.f;
    plan.degPerSecond = plan.speed ? *r.rowSpeed : 0.f;
    plan.accel = plan.speed && softRow(r) ? *r.rowAccel : 0.f;
    return plan;
}

// The character's CSChrTurnModule, 0 unless the slot holds exactly that class.
[[nodiscard]] inline uintptr_t turnModule(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto turn = mem::module(m, chr, mem::off::Mod_Turn);
    uintptr_t vtable{};
    return turn && mem::get(m, turn, vtable) && vtable == m.base() + mem::rva::TurnVtable ? turn : 0;
}
// Yaw of a horizontal direction in the game's convention: forward(yaw) = (-sin, 0, -cos).
[[nodiscard]] inline float yawOf(float dx, float dz) noexcept { return std::atan2(-dx, -dz); }
[[nodiscard]] inline RestSample sampleRest(const mem::Memory& m, uintptr_t ctrl, const Sample& s) noexcept {
    RestSample r;
    if (!s.local || !s.player) return r;
    r.turn = turnModule(m, s.player);
    if (!r.turn) return r;
    if (float v{}; mem::get(m, r.turn + mem::off::Turn_BaseSpeed, v)) r.baseSpeed = v;
    if (float v{}; mem::get(m, r.turn + mem::off::Turn_AnimSpeed, v)) r.animSpeed = v;
    if (float v{}; mem::get(m, r.turn + mem::off::Turn_MaxAccel, v)) r.accel = v;
    if (float v{}; mem::get(m, r.turn + mem::off::Turn_Velocity, v)) r.velocity = v;
    if (uintptr_t row{}; mem::get(m, r.turn + mem::off::Turn_Row, row) && mem::plausible(row))
    {
        if (float v{}; mem::get(m, row + mem::off::TurnRow_Accel, v)) r.rowAccel = v;
        if (float v{}; mem::get(m, row + mem::off::TurnRow_Speed, v)) r.rowSpeed = v;
    }
    if (float v{}; mem::get(m, r.turn + mem::off::Turn_Request + 4, v)) r.requestYaw = v;
    if (uint8_t v{}; mem::get(m, r.turn + mem::off::Turn_RequestOn, v)) r.requestOn = v;
    if (uint8_t v{}; mem::get(m, r.turn + mem::off::Turn_OneShotOn, v)) r.oneShotOn = v;
    if (const auto pose = mem::physicsPose(m, s.player)) {
        // where the body's forward (0,0,-1) points after the rotation
        const auto& q = pose->orientation;
        r.bodyYaw = std::atan2(2.f * (q.x * q.z + q.w * q.y), 1.f - 2.f * (q.x * q.x + q.y * q.y));
        float aim[3]{};
        if (const auto ctl = mem::controller(m, ctrl); ctl && mem::get(m, ctl + mem::off::Ctl_AimPoint, aim)) {
            const float dx = aim[0] - pose->position.x, dz = aim[2] - pose->position.z;
            if (dx * dx + dz * dz >= kMinAimDistance * kMinAimDistance) r.aimYaw = yawOf(dx, dz);
        }
    }
    return r;
}

struct Counters {
    std::atomic<uint64_t> updates{}, local{};
    std::atomic<uint64_t> raised{}, restored{}, released{}, forgotten{}, writeFailed{};
    // The lock type override: set by us / cleared by us / dropped without a write.
    std::atomic<uint64_t> typeSet{}, typeCleared{}, typeForgotten{};
    // Updates of the local player while our request was in, by what the game
    // then chose for ChrCtrl+0x255: 0 = strafes facing the aim, 1 = one of its
    // own exceptions.
    std::atomic<uint64_t> heldAim{}, heldTravel{};
    // The same updates, those spent outside ordinary movement: in state 9
    // (a turn an animation event asks for, as at a stock walk start) and in
    // any other state (boost and the like).
    std::atomic<uint64_t> heldAnimTurn{}, heldOtherState{};
    // Turning at rest: facing requests written, one-shot speeds written, our waiting
    // request taken back, updates left alone because a request that is not ours was waiting,
    // leftover turning speeds put to 0 while facing the aim.
    std::atomic<uint64_t> restRequests{}, restSpeeds{}, restDropped{}, restForeign{}, restSettled{};
    // Turning while boosting: updates in which planFollow gave the turn its speed / also asked for the aim.
    std::atomic<uint64_t> followSpeeds{}, followRequests{};
    // A target or the fixed lock: updates in which planLocked asked for the aim.
    std::atomic<uint64_t> lockedRequests{};
    std::atomic<uint8_t> lastReason{};
};
struct State {
    std::atomic<bool> supported{}, enabled{}, nativeWhileTargeted{};
    std::atomic<bool> normalView{};  // the pilot chose the game's own view: as if switched off (update() in the hook)
    // Our two values. Written on the game thread (apply); release() may clear
    // them from the thread that unloads the add-on.
    std::atomic<uintptr_t> heldPlayer{}, heldShoot{}, heldLockType{};
    // Turning at rest: the policy (set once at start-up) and the request we wrote last.
    std::atomic<uint8_t> restMode{}, restAnyState{}, restAlwaysSpeed{}, follow{};
    std::atomic<float> restSpeed{};
    std::atomic<uintptr_t> restTurn{};
    std::atomic<float> restYaw{};
    std::atomic<uintptr_t> gaveSpeed{};  // the turn module whose next turn runs at a speed of ours, 0 = none
    std::atomic<uint8_t> tankRule{static_cast<uint8_t>(kTankRule)};
    std::atomic<uintptr_t> tracks{};     // the player last seen in a row of tracks, 0 = other legs
    Counters counters;
    // Optional observer for other workstreams: called on the game thread for
    // the local player's ChrCtrl, once per update, right after the game's
    // own decision for this update. Read only, keep it short.
    std::atomic<void (*)(uintptr_t player, uintptr_t ctrl)> observer{};
};
inline State& state() noexcept {
    static State value;
    return value;
}

// Turning at rest, after the two holds of this update are settled.
inline void restStep(const mem::Memory& m, uintptr_t ctrl, const Sample& s, Verdict verdict, Hold hold, State& st) noexcept {
    const RestPolicy policy{static_cast<RestMode>(st.restMode.load(std::memory_order_relaxed)),
                            st.restSpeed.load(std::memory_order_relaxed),
                            st.restAnyState.load(std::memory_order_relaxed) != 0,
                            st.restAlwaysSpeed.load(std::memory_order_relaxed) != 0};
    const RestMemo memo{st.restTurn.load(std::memory_order_relaxed), st.restYaw.load(std::memory_order_relaxed)};
    const auto follow = st.follow.load(std::memory_order_relaxed);
    const auto gave = st.gaveSpeed.exchange(0, std::memory_order_relaxed);
    if (policy.mode == RestMode::off && !follow && !memo.turn) return;
    const auto r = sampleRest(m, ctrl, s);
    auto plan = planRest(s, r, verdict, hold, policy, memo);
    auto& c = st.counters;
    if (!plan.active && follow) {
        const bool drop = plan.drop;
        plan = planFollow(s, r, verdict, hold, follow, memo);
        plan.drop = drop && !plan.request;
        if (plan.speed) c.followSpeeds.fetch_add(1, std::memory_order_relaxed);
        if (plan.request) c.followRequests.fetch_add(1, std::memory_order_relaxed);
    } else if (const bool before = plan.speed; follow) {
        plan = planAir(s, r, follow, plan);
        if (plan.speed && !before) c.followSpeeds.fetch_add(1, std::memory_order_relaxed);
    }
    if (const bool before = plan.request; follow & kFollowLocked) {
        plan = planLocked(s, r, verdict, hold, follow, plan, memo);
        if (plan.request && !before) c.lockedRequests.fetch_add(1, std::memory_order_relaxed);
    }
    if (s.tank && follow) plan = planTank(s, r, verdict, hold, plan);
    // Switched off, or shot down, in the middle of a turn at our speed. The rows of boost and air could not stop it: at 540
    // degrees a second and 450 per second squared the body would swing on for most of a circle.
    const bool over = !s.enabled || verdict.reason == Reason::shutDown;
    if (over && gave && gave == r.turn && r.velocity && *r.velocity != 0.f) plan.settle = true;
    // ... and one that has not begun yet does not begin.
    if (over && gave && gave == r.turn && r.oneShotOn && *r.oneShotOn == 1) (void)mem::put<uint8_t>(m, r.turn + mem::off::Turn_OneShotOn, 0);
    // From an update before, and the game has not used it yet: still ours.
    else if (gave && gave == r.turn && r.oneShotOn && *r.oneShotOn == 1) st.gaveSpeed.store(gave, std::memory_order_relaxed);
    if (plan.request) {
        const float angles[3]{0.f, plan.yaw, 0.f};
        if (mem::put(m, r.turn + mem::off::Turn_Request, angles) && mem::put<uint8_t>(m, r.turn + mem::off::Turn_RequestOn, 1)) {
            st.restTurn.store(r.turn, std::memory_order_relaxed);
            st.restYaw.store(plan.yaw, std::memory_order_relaxed);
            c.restRequests.fetch_add(1, std::memory_order_relaxed);
        } else {
            c.writeFailed.fetch_add(1, std::memory_order_relaxed);
        }
    } else {
        if (plan.drop)
            (mem::put<uint8_t>(m, r.turn + mem::off::Turn_RequestOn, 0) ? c.restDropped : c.writeFailed)
                .fetch_add(1, std::memory_order_relaxed);
        // Used by the game, taken back, or gone with its module: no longer ours. A request
        // that is not ours never was.
        if (memo.turn && !plan.foreign) st.restTurn.store(0, std::memory_order_relaxed);
    }
    if (plan.foreign) c.restForeign.fetch_add(1, std::memory_order_relaxed);
    if (plan.settle)
        (mem::put<float>(m, r.turn + mem::off::Turn_Velocity, 0.f) ? c.restSettled : c.writeFailed)
            .fetch_add(1, std::memory_order_relaxed);
    if (plan.speed) {
        const bool wrote = mem::put<float>(m, r.turn + mem::off::Turn_OneShotSpeed, plan.degPerSecond) &&
                           mem::put<float>(m, r.turn + mem::off::Turn_OneShotAccel, plan.accel) &&
                           mem::put<uint8_t>(m, r.turn + mem::off::Turn_OneShotOn, 1);
        (wrote ? c.restSpeeds : c.writeFailed).fetch_add(1, std::memory_order_relaxed);
        if (wrote) st.gaveSpeed.store(r.turn, std::memory_order_relaxed);
    }
}

// The whole per-update step. Call it on the game thread, inside the update of
// `ctrl` (see ac6_strafe_hook.hpp).
inline Verdict apply(const mem::Memory& m, uintptr_t ctrl, State& st = state()) noexcept {
    auto& c = st.counters;
    c.updates.fetch_add(1, std::memory_order_relaxed);
    const bool supported = st.supported.load(std::memory_order_relaxed);
    if (!supported) return {Decision::native, Reason::unsupported};
    const bool enabled = st.enabled.load(std::memory_order_relaxed) && !st.normalView.load(std::memory_order_relaxed);
    const auto observer = st.observer.load(std::memory_order_relaxed);
    Hold hold{st.heldPlayer.load(std::memory_order_relaxed), st.heldShoot.load(std::memory_order_relaxed),
              st.heldLockType.load(std::memory_order_relaxed)};
    // Switched off with nothing of ours left in the game: do not even read.
    if (!enabled && !observer && !hold) return {Decision::native, Reason::disabled};
    auto s = sample(m, ctrl, supported, enabled);
    if (!s.local) return {Decision::native, Reason::notLocal};
    c.local.fetch_add(1, std::memory_order_relaxed);
    if (observer) observer(s.player, ctrl);
    // Which legs: from the row in use, and as it was where a motion has none.
    if (const auto turn = turnModule(m, s.player))
        if (int32_t id{}; mem::get(m, turn + mem::off::Turn_RowId, id) && legsRow(id))
            st.tracks.store(tankRow(id) ? s.player : 0, std::memory_order_relaxed);
    s.tank = s.player && st.tracks.load(std::memory_order_relaxed) == s.player;
    auto verdict = decide(s, Policy{st.nativeWhileTargeted.load(std::memory_order_relaxed),
                                    (st.follow.load(std::memory_order_relaxed) & kFollowLocked) != 0,
                                    static_cast<TankRule>(st.tankRule.load(std::memory_order_relaxed))}, hold);
    const auto store = [&](Hold next) {
        if (!next) next.player = 0;
        st.heldPlayer.store(next.player, std::memory_order_relaxed);
        st.heldShoot.store(next.shoot, std::memory_order_relaxed);
        st.heldLockType.store(next.lockType, std::memory_order_relaxed);
        hold = next;
    };
    // The override first: the request must never be in without it.
    switch (planType(s, verdict, hold)) {
    case TypeStep::none: break;
    case TypeStep::set:
        if (mem::put<int32_t>(m, s.lockType, mem::kLockTypeOverrideFixed)) {
            // A hold left on another character is dropped here: both values live in that character.
            store({s.player, hold.player == s.player ? hold.shoot : 0, s.lockType});
            c.typeSet.fetch_add(1, std::memory_order_relaxed);
        } else {
            c.writeFailed.fetch_add(1, std::memory_order_relaxed);
            verdict = {Decision::native, Reason::lockTypeUnknown};
        }
        break;
    case TypeStep::clear:
        (mem::put<int32_t>(m, s.lockType, 0) ? c.typeCleared : c.writeFailed).fetch_add(1, std::memory_order_relaxed);
        store({hold.player, hold.shoot, 0});
        break;
    case TypeStep::forget:
        c.typeForgotten.fetch_add(1, std::memory_order_relaxed);
        store({hold.player, hold.shoot, 0});
        break;
    }
    const auto todo = plan(s, verdict, hold);
    switch (todo.step) {
    case Step::none: break;
    case Step::raise:
    case Step::restore:
        if (mem::put<int32_t>(m, s.shoot + mem::off::Shoot_ActiveCount, todo.value)) {
            store({s.player, s.shoot, hold.lockType});
            (todo.step == Step::raise ? c.raised : c.restored).fetch_add(1, std::memory_order_relaxed);
        } else {
            c.writeFailed.fetch_add(1, std::memory_order_relaxed);
            verdict = {Decision::native, Reason::countUnknown};
        }
        break;
    case Step::release:
        // Whether or not the write lands, ours is no longer tracked: a second
        // -1 later could push the game's own count below zero.
        (mem::put<int32_t>(m, s.shoot + mem::off::Shoot_ActiveCount, todo.value) ? c.released : c.writeFailed)
            .fetch_add(1, std::memory_order_relaxed);
        store({hold.player, 0, hold.lockType});
        break;
    case Step::forget:
        c.forgotten.fetch_add(1, std::memory_order_relaxed);
        store({hold.player, 0, hold.lockType});
        break;
    }
    restStep(m, ctrl, s, verdict, hold, st);
    if (hold.shoot && s.turnToMove)
        (*s.turnToMove == 0 ? c.heldAim : c.heldTravel).fetch_add(1, std::memory_order_relaxed);
    if (hold.shoot && s.moveState && *s.moveState != 0)
        (*s.moveState == mem::kMoveStateAnimTurn ? c.heldAnimTurn : c.heldOtherState).fetch_add(1, std::memory_order_relaxed);
    c.lastReason.store(static_cast<uint8_t>(verdict.reason), std::memory_order_relaxed);
    return verdict;
}

// Takes our two values out again, from any thread (switching the feature off
// for good, unloading the add-on). Each is touched only if the same player and
// module are still there and the value is still the one we left.
inline bool release(const mem::Memory& m, State& st = state()) noexcept {
    const Hold hold{st.heldPlayer.exchange(0, std::memory_order_relaxed), st.heldShoot.exchange(0, std::memory_order_relaxed),
                    st.heldLockType.exchange(0, std::memory_order_relaxed)};
    const auto restTurn = st.restTurn.exchange(0, std::memory_order_relaxed);
    st.gaveSpeed.store(0, std::memory_order_relaxed);
    if (!hold && !restTurn) return false;
    auto& c = st.counters;
    const auto player = mem::localPlayer(m);
    bool done = false;
    // A facing request of ours that the game has not used yet.
    if (restTurn && player && turnModule(m, player) == restTurn) {
        uint8_t on{};
        float yaw{};
        if (mem::get(m, restTurn + mem::off::Turn_RequestOn, on) && on != 0 &&
            mem::get(m, restTurn + mem::off::Turn_Request + 4, yaw) && yaw == st.restYaw.load(std::memory_order_relaxed)) {
            const bool wrote = mem::put<uint8_t>(m, restTurn + mem::off::Turn_RequestOn, 0);
            (wrote ? c.restDropped : c.writeFailed).fetch_add(1, std::memory_order_relaxed);
            done = wrote;
        }
    }
    if (hold.lockType) {
        const auto aimTurn = player && player == hold.player ? mem::module(m, player, mem::off::Mod_AimTurn) : 0;
        int32_t type{};
        if (aimTurn && aimTurn + mem::off::AimTurn_LockTypeOverride == hold.lockType &&
            mem::get(m, hold.lockType, type) && type == mem::kLockTypeOverrideFixed) {
            const bool wrote = mem::put<int32_t>(m, hold.lockType, 0);
            (wrote ? c.typeCleared : c.writeFailed).fetch_add(1, std::memory_order_relaxed);
            done = wrote;
        } else {
            c.typeForgotten.fetch_add(1, std::memory_order_relaxed);
        }
    }
    if (hold.shoot) {
        int32_t count{};
        if (!player || player != hold.player || shootModule(m, player) != hold.shoot ||
            !mem::get(m, hold.shoot + mem::off::Shoot_ActiveCount, count) || count < 1 || count > kMaxRequests) {
            c.forgotten.fetch_add(1, std::memory_order_relaxed);
        } else {
            const bool wrote = mem::put<int32_t>(m, hold.shoot + mem::off::Shoot_ActiveCount, count - 1);
            (wrote ? c.released : c.writeFailed).fetch_add(1, std::memory_order_relaxed);
            done = wrote || done;
        }
    }
    return done;
}

[[nodiscard]] constexpr const char* name(Reason r) noexcept {
    switch (r) {
    case Reason::none: return "none";
    case Reason::unsupported: return "unsupported";
    case Reason::disabled: return "disabled";
    case Reason::notLocal: return "not-local";
    case Reason::notPadDriven: return "not-pad-driven";
    case Reason::shootUnknown: return "shoot-unknown";
    case Reason::countUnknown: return "count-unknown";
    case Reason::countUnexpected: return "count-unexpected";
    case Reason::rideUnknown: return "ride-unknown";
    case Reason::riding: return "riding";
    case Reason::lockUnknown: return "lock-unknown";
    case Reason::targeted: return "targeted";
    case Reason::holding: return "holding";
    case Reason::fixedLockUnknown: return "fixed-lock-unknown";
    case Reason::fixedLocked: return "fixed-locked";
    case Reason::lockTypeUnknown: return "lock-type-unknown";
    case Reason::lockTypeForeign: return "lock-type-foreign";
    case Reason::shutDown: return "shut-down";
    case Reason::tracks: return "tracks";
    }
    return "?";
}

}  // namespace ac6::strafe
