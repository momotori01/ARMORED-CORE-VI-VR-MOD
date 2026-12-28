#pragma once
// AC6 1.09.0.0 game memory: process base, WorldChrMan, the local PlayerIns and
// guarded reads/writes. Offline only (no EAC). Shared by every workstream that
// reads game state; the ledger with evidence is docs/ac6_memory_map.md.
//
// Rules for users of this header
//  - Every address below is for armoredcore6.exe 1.09.0.0 (111,413,272 bytes).
//    Call supported() once and do nothing when it is false.
//  - Pointers read from the game are only valid inside the game's own update
//    (a hook on a game thread). From Present or any other thread treat every
//    value as a racy snapshot and never write.
//  - Unknown state means "leave the game alone": every accessor returns 0 /
//    false / nullopt instead of guessing.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <type_traits>

#ifndef AC6_MEM_NO_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ac6::mem {

// ---------------------------------------------------------------- addresses
// The exe has ASLR disabled, so these are both the preferred and the real VAs.
// Everything is still expressed as an RVA and rebased on the loaded module.
constexpr uintptr_t kPreferredBase = 0x140000000ull;
namespace rva {
    constexpr uint32_t WorldChrMan        = 0x4E0F598;  // WorldChrMan* (FD4Singleton static)
    constexpr uint32_t IsLocalPlayer      = 0x0741000;  // bool(ChrIns*): [WorldChrMan+0xA5A0]==chr
    constexpr uint32_t ChrInsUpdate       = 0x0755FD0;  // per-chr update, calls ChrCtrl::Update
    constexpr uint32_t ChrCtrlUpdate      = 0x0706130;  // void(ChrCtrl*, FD4Time*)
    constexpr uint32_t AimTurnDecide      = 0x07EBD20;  // module[+0x28] update, writes ChrCtrl+0x255
    constexpr uint32_t AimTurnDecideCall  = 0x0706213;  // call AimTurnDecide inside ChrCtrlUpdate
    constexpr uint32_t SetTurnToMove      = 0x0704E00;  // mov [rcx+0x255],dl ; ret
    constexpr uint32_t ChrCtrlVtable      = 0x37E0CA0;
    constexpr uint32_t ChrCtrlPostModules = 0x070C6F0;  // ChrCtrl vtable +0x68, void(ChrCtrl*, float dt)
    constexpr uint32_t PlayerInsVtable    = 0x38A9858;
    constexpr uint32_t PlayerAimDirection = 0x0B67690;  // PlayerIns vtable +0x678
    // Character controllers ([ChrCtrl+0x6B8], else [ChrCtrl+0x58]; getter ChrController)
    constexpr uint32_t ChrController      = 0x073C080;  // controller*(ChrIns*)
    constexpr uint32_t PadCtlVtable       = 0x37E0688;  // pad-driven controller: the player in a mission
    constexpr uint32_t BaseCtlVtable      = 0x37D7C88;  // base controller: what the garage AC has
    constexpr uint32_t PadCtlUpdate       = 0x0721480;  // PadCtl vtable +0x50, the only reader of ChrCtrl+0x255
    constexpr uint32_t PadCtlAimPoint     = 0x0724660;  // writes PadCtl+0x370 from the camera at [WorldChrMan+0xA790]
    // "Turn the body to the aim" requests of a character (CSChrShootModule+0x20)
    constexpr uint32_t ShootVtable        = 0x3826040;  // CSChrShootModule
    constexpr uint32_t ShootAddRequest    = 0x08EFD50;  // inc dword [rcx+0x20] ; ret   (animation event begins)
    constexpr uint32_t ShootDropRequest   = 0x08EFC80;  // dec dword [rcx+0x20] ; ret   (animation event ends)
    constexpr uint32_t AimRequested       = 0x073FA10;  // bool(ChrIns*): [Shoot+0x20] > 0, or a guard state
    constexpr uint32_t ShootFaceAimByte   = 0x073F870;  // bool(ChrIns*): byte [Shoot+0x2C]
    constexpr uint32_t TurnUpdateAimTest  = 0x08FB68A;  // CSChrTurnModule update: either of the two selects "turn to the aim point"
    // Movement state of a character (object at Mod_AimTurn + off::AimTurn_MoveState)
    constexpr uint32_t MoveStateGet       = 0x0798FC0;  // int(obj): [obj+0x40] if not 0, else [obj+0x20]
    constexpr uint32_t MoveStateSet       = 0x079B1B0;  // (obj, state, float[4]): +0x20 and the amount at +0x30
    constexpr uint32_t AimTurnDecideState = 0x07EC174;  // AimTurnDecide: add rcx,0x3BD00 ; call MoveStateGet (state 0 required for flag 0)
    constexpr uint32_t AnimTurnEvent      = 0x07C7480;  // animation event: sets state 9 with the yaw to add (exe+0x7C7635: mov edx,9)
    constexpr uint32_t TurnAmount         = 0x08FBF10;  // CSChrTurnModule: yaw to apply this update, a switch over the state
    constexpr uint32_t TurnAmountState    = 0x08FC0CF;  //   add r14,0x3BD00 ; mov rcx,r14 ; call MoveStateGet
    constexpr uint32_t TurnAmountCase9    = 0x08FC777;  //   state 9: movups xmm1,[r14+0x30] = the amount as it is
    constexpr uint32_t TurnAmountRequest  = 0x08FBFD4;  //   cmp byte [rcx+0xB0],0 : a facing request (off::Turn_Request) is used once, before the switch
    constexpr uint32_t TurnVtable         = 0x3827F20;  // CSChrTurnModule
    constexpr uint32_t TurnUpdate         = 0x08FB560;  // CSChrTurnModule update: decides the turn speed limit of this update (off::Turn_MaxSpeed).
                                                        // Runs right before TurnAmount, both from exe+0x706CD0
    constexpr uint32_t TurnUpdateAnimSpeed= 0x08FB61E;  //   mov eax,[rcx+0x18C] ; mov rcx,rsi ; mov [rsi+0x30],eax (the animation's turn speed)
    constexpr uint32_t TurnUpdateOneShot  = 0x08FBC0F;  //   cmp byte [rsi+0xB8],0 : a one-shot speed (off::Turn_OneShot*) replaces the limit
    constexpr uint32_t TurnUpdateOneShotEnd=0x08FBC80;  //   mov byte [rsi+0xB8],0 : every update
    constexpr uint32_t TurnVelocityReset  = 0x08FAA30;  // (limiter): mov dword [rcx+8],0 ; ret. The game's own way to stop the turn (off::Turn_Velocity)
    constexpr uint32_t TurnVelocityUse    = 0x08FCCDD;  //   TurnAmount: lea rcx,[rsi+0x58] ; call TurnVelocityReset. The limiter object is Turn+0x58
    constexpr uint32_t TurnOneShotSet     = 0x08FB3E0;  // (Turn, speed, accel): the game's own setter of the one-shot (animation events)
    // Lock type as the behaviour (animation selection) sees it
    constexpr uint32_t LockTgtMan         = 0x4E14790;  // lock manager* (static). Its +0x31A0 is the aim camera of WCM_AimCamera
    constexpr uint32_t FixedLockTest      = 0x0C335F0;  // bool(mgr): [mgr+0x31A0] != 0 && byte [[mgr+0x31A0]+0x1140] != 0 (the fixed lock, R3)
    constexpr uint32_t AimPartVtable      = 0x37D0320;  // the part of the aim camera that keeps its direction (off::AimCam_Part)
    constexpr uint32_t BehaviourConditions= 0x37FBE40;  // table, 71 rows of 3 function pointers (0x18 bytes a row)
    constexpr uint32_t LockTypeCondition  = 0x07D92D0;  // row kLockTypeConditionRow: bool(?, ChrIns*, int* type). type 1 = "the fixed lock is on".
                                                        // Answers from off::AimTurn_LockTypeOverride while that is not 0
}
namespace off {
    // WorldChrMan
    constexpr uint32_t WCM_LocalPlayer   = 0xA5A0;   // PlayerIns*
    constexpr uint32_t WCM_AimCamera     = 0xA790;   // camera the pad controller aims with (rows +0x10/+0x20/+0x30, position +0x40)
    // ChrIns / PlayerIns
    constexpr uint32_t Chr_ChrCtrl       = 0x80;     // ChrCtrl*
    constexpr uint32_t Chr_Modules       = 0x320;    // -> module pointer table
    constexpr uint32_t Chr_LockTarget    = 0x2F0;    // 8-byte FieldInsHandle, all ones = none
    constexpr uint32_t Chr_TurnLimitFlag = 0x1B0;    // byte, read by CSChrTurnModule
    // ChrCtrl
    constexpr uint32_t Ctrl_Owner        = 0x10;     // ChrIns*
    constexpr uint32_t Ctrl_MoveCtrl     = 0x58;     // the character's controller (owner at +0x170). See controller()
    constexpr uint32_t Ctrl_TurnToMove   = 0x255;    // byte: 1 = turn toward travel, 0 = face the aim and strafe
    constexpr uint32_t Ctrl_CtlOverride  = 0x6B8;    // controller that replaces +0x58 while set (0x14098CE10 puts a pad
                                                     // controller on a character other than the local player). Null otherwise
    constexpr uint32_t Ctrl_AimCtrl      = Ctrl_CtlOverride;  // old name. NOT a "player is in a mission" test: use padDriven()
    constexpr uint32_t Ctrl_VtPostModules = 0x68;    // vtable slot offset
    // controller ([ChrCtrl+0x6B8] or [ChrCtrl+0x58])
    constexpr uint32_t Ctl_VtUpdate      = 0x50;     // vtable slot offset of the update
    constexpr uint32_t Ctl_Owner         = 0x170;    // ChrIns*
    constexpr uint32_t Ctl_AimPoint      = 0x370;    // pad controller only: aim point, world xyz1 (its vtable +0xF0 returns it)
    // module pointer table at [Chr+0x320]
    constexpr uint32_t Mod_Data          = 0x000;    // CSChrDataModule (HP +0x278)
    constexpr uint32_t Mod_ActionFlag    = 0x008;    // CSChrActionFlagModule (bits at +0x148)
    constexpr uint32_t Mod_AimTurn       = 0x028;    // unnamed, owns AimTurnDecide (weapon/FCS control)
    constexpr uint32_t Mod_ActSync       = 0x030;
    constexpr uint32_t Mod_Physics       = 0x068;    // CSChrPhysicsModule
    constexpr uint32_t Mod_PrivateData   = 0x0C8;    // CSCharaPrivateData
    constexpr uint32_t Mod_Ride          = 0x0F8;    // CSChrRideModule
    constexpr uint32_t Mod_Movement      = 0x118;    // CSChrMovementModule
    constexpr uint32_t Mod_Boost         = 0x120;    // CSChrBoostModule
    constexpr uint32_t Mod_Shoot         = 0x130;    // CSChrShootModule
    constexpr uint32_t Mod_Weapon        = 0x138;    // CSChrWeaponModule
    constexpr uint32_t Mod_Guard         = 0x140;    // CSChrGuardModule
    constexpr uint32_t Mod_Turn          = 0x168;    // CSChrTurnModule
    constexpr uint32_t Mod_PartsLookAt   = 0x170;    // CSChrPartsLookAtModule
    // CSChrPhysicsModule
    constexpr uint32_t Phys_Orientation  = 0x50;     // quaternion xyzw
    constexpr uint32_t Phys_Position     = 0x70;     // xyz1
    // CSChrShootModule
    constexpr uint32_t Shoot_ActiveCount = 0x20;     // int: running requests "turn the body to the aim". Only ever
                                                     // changed by +1 / -1 (rva::ShootAddRequest / ShootDropRequest)
    constexpr uint32_t Shoot_FaceAim     = 0x2C;     // byte, 1 selects aim-facing
    // CSChrTurnModule (rva::TurnUpdate / TurnAmount). Speeds are degrees per second, angles radians
    constexpr uint32_t Turn_RowId        = 0x10;     // int: id of the row of numbers in use = base id (11000000 for the player's AC) + an offset
    constexpr uint32_t Turn_Row          = 0x18;     // that row itself, 0 = none
    constexpr uint32_t TurnRow_Speed     = 0x04;     // float in the row: degrees per second while the aim is not asked for
    constexpr uint32_t TurnRow_Accel     = 0x4C;     // float in the row: becomes Turn_MaxAccel. 1e7 walking, 450 boosting, 360 in the air
    constexpr uint32_t Turn_RowKept      = 0x24;     // int: that offset, set by the movement state (0 walking and garage, 90 standing in a mission)
    constexpr uint32_t Turn_RowOnce      = 0x28;     // int: an offset for one update only, -1 = none. The update puts -1 back
    constexpr uint32_t Turn_BaseSpeed    = 0x2C;     // float: the turning speed this update starts from, from the row: 360 walking and in the
                                                     // garage, 0 standing in a mission (the body cannot turn there)
    constexpr uint32_t Turn_AnimSpeed    = 0x30;     // float: what the animation asks for (copy of CSChrActionFlagModule+0x18C). < 0 = nothing
    constexpr uint32_t Turn_MaxSpeed     = 0x44;     // float: limit of this update. 0 = the body cannot turn
    constexpr uint32_t Turn_MaxAccel     = 0x48;     // float: limit of the speed's change, degrees per second squared. 9999999 walking, 0 standing
    constexpr uint32_t Turn_Velocity     = 0x60;     // float, radians per second: the speed kept for the next update. An update turns
                                                     // by the mean of the old and the new one (0x1408FAA70)
    constexpr uint32_t Turn_Request      = 0xA0;     // float[3]: angles to face, yaw is [1]. (0,0,0) = none
    constexpr uint32_t Turn_RequestOn    = 0xB0;     // byte: the request is there. The game clears it when it has used it
    constexpr uint32_t Turn_OneShotOn    = 0xB8;     // byte: use the two values below in the next update. Cleared by every update
    constexpr uint32_t Turn_OneShotSpeed = 0xBC;     // float: becomes Turn_MaxSpeed. < 0 = leave it
    constexpr uint32_t Turn_OneShotAccel = 0xC0;     // float: becomes the acceleration limit. < 0 = leave it, 0 = none (999999)
    // Movement state object (rva::MoveStateGet / MoveStateSet)
    constexpr uint32_t AimTurn_MoveState = 0x3BD00;  // inside the module at Mod_AimTurn
    constexpr uint32_t MoveState_State   = 0x20;     // int: 0 = ordinary movement, 9 = turn by MoveState_Amount (kMoveStateAnimTurn)
    constexpr uint32_t MoveState_Amount  = 0x30;     // float[4]. In state 9 the y (+0x34) is the yaw to add this update, rad
    constexpr uint32_t MoveState_Override= 0x40;     // int: used instead of MoveState_State while not 0
    constexpr uint32_t AimTurn_Motion    = 0x3BCA0;  // int inside the module at Mod_AimTurn: the id of the motion playing now
    // Lock type override of the behaviour conditions (rva::LockTypeCondition)
    constexpr uint32_t AimTurn_LockTypeOverride = 0x3C460;  // int inside the module at Mod_AimTurn. 0 = none (ask the lock itself).
                                                            // n = 1..3: the condition answers "type == n - 1". 4: always false
    // Lock manager / aim camera
    constexpr uint32_t LockMgr_AimCamera = 0x31A0;   // the camera of WCM_AimCamera, 0 when there is none
    constexpr uint32_t AimCam_FixedLock  = 0x1140;   // byte: the fixed lock (target assist) is on
    // ... and the part behind it, made anew in every frame by exe+0x6CDFF0 (docs/ac6_memory_map.md)
    constexpr uint32_t AimCam_Part       = 0x130;    // object*
    constexpr uint32_t AimPart_Pivot     = 0x170;    // float[3]: the point the camera turns about
    constexpr uint32_t AimPart_Eye       = 0x180;    // float[3]: the point it looks from. The next angles are taken from these two
    constexpr uint32_t AimPart_Pitch     = 0x1E0;    // float, rad: up and down (yaw behind it)
    constexpr uint32_t AimPart_Rest      = 0x210;    // float, rad: what the pitch is drawn to while no stick is moved
    constexpr uint32_t AimPart_Locked    = 0x5A8;    // byte: the angles come from the target of the fixed lock
    constexpr uint32_t AimPart_Returning = 0x5AC;    // byte: the game leads the angles back itself
    // CSChrRideModule
    constexpr uint32_t Ride_State        = 0x10;
}
constexpr uint64_t kNoHandle = ~0ull;
// Movement state 1: the sideways walk of a lock. Its turn target is the aim point (0x1408FC118). It stays behind in
// MoveState_Override for a second or two after the stick is let go, in a row whose turn speed is 0.
constexpr int32_t kMoveStateFaceAim = 1;
// Movement state 4: the peak of a quick boost, about half a second. Its turn target is the thrust's direction, or 90 or
// 180 degrees from it (0x1408FC537).
constexpr int32_t kMoveStateQuickBoost = 4;
// Movement state 9: the turn module adds the yaw an animation event gives (walk start: toward the stick).
constexpr int32_t kMoveStateAnimTurn = 9;
// off::AimTurn_LockTypeOverride value that makes the behaviour move as under the fixed lock
// (sideways and backward walking that keeps the body where it is, at the game's own speed).
constexpr int32_t kLockTypeOverrideFixed = 2;
constexpr uint32_t kLockTypeConditionRow = 35;

// ---------------------------------------------------------------- access
// Abstract so the resolver and the strafe policy can be tested on a fake
// address space. ProcessMemory is the only implementation used in the game.
struct Memory {
    virtual bool read(uintptr_t address, void* out, size_t size) const noexcept = 0;
    virtual bool write(uintptr_t address, const void* in, size_t size) const noexcept = 0;
    virtual uintptr_t base() const noexcept = 0;
protected:
    ~Memory() = default;
};

inline bool plausible(uintptr_t p) noexcept {
    return p >= 0x10000 && p < 0x00007FFFFFFF0000ull && (p & 7) == 0;
}

template<class T> [[nodiscard]] inline bool get(const Memory& m, uintptr_t address, T& out) noexcept {
    static_assert(std::is_trivially_copyable_v<T>);
    return address >= 0x10000 && m.read(address, &out, sizeof(T));
}
template<class T> [[nodiscard]] inline T getOr(const Memory& m, uintptr_t address, T fallback) noexcept {
    T v{};
    return get(m, address, v) ? v : fallback;
}
template<class T> [[nodiscard]] inline bool put(const Memory& m, uintptr_t address, const T& value) noexcept {
    static_assert(std::is_trivially_copyable_v<T>);
    return address >= 0x10000 && m.write(address, &value, sizeof(T));
}
// Follows [address] and rejects anything that cannot be a heap/object pointer.
[[nodiscard]] inline uintptr_t ptr(const Memory& m, uintptr_t address) noexcept {
    uintptr_t p{};
    return get(m, address, p) && plausible(p) ? p : 0;
}

#ifndef AC6_MEM_NO_WINDOWS
namespace detail {
// Kept free of C++ objects so MSVC accepts __try here.
inline bool guardedCopy(void* to, const void* from, size_t size) noexcept {
    __try {
        std::memcpy(to, from, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
}
// In-process access. Reads and writes are structured-exception guarded: a
// stale pointer costs one failed copy instead of a crash. Writes only succeed
// on pages that are already writable (heap objects). It never changes page
// protection and never writes into the image.
struct ProcessMemory final : Memory {
    bool read(uintptr_t address, void* out, size_t size) const noexcept override {
        return detail::guardedCopy(out, reinterpret_cast<const void*>(address), size);
    }
    bool write(uintptr_t address, const void* in, size_t size) const noexcept override {
        const auto b = base();
        if (b && address >= b && address < b + imageSize()) return false;
        return detail::guardedCopy(reinterpret_cast<void*>(address), in, size);
    }
    uintptr_t base() const noexcept override {
        static const auto value = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        return value;
    }
    static size_t imageSize() noexcept {
        static const size_t value = [] {
            const auto b = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
            if (!b) return size_t{};
            const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(b);
            const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(b + dos->e_lfanew);
            return size_t{nt->OptionalHeader.SizeOfImage};
        }();
        return value;
    }
};
inline const ProcessMemory& process() noexcept {
    static const ProcessMemory memory;
    return memory;
}
#endif

// ---------------------------------------------------------------- version
// Byte checks at the sites this header depends on. All must match: there is
// no pattern fallback, a different build simply reports "unsupported".
struct Signature {
    uint32_t rva;
    uint8_t size;
    std::array<uint8_t, 16> bytes;
};
constexpr std::array<Signature, 5> kSignatures{{
    // SetTurnToMove: mov [rcx+0x255],dl ; ret
    {rva::SetTurnToMove, 7, {0x88, 0x91, 0x55, 0x02, 0x00, 0x00, 0xC3}},
    // IsLocalPlayer: sub rsp,18 ; mov rdx,[rip+WorldChrMan] ; xor eax,eax
    {rva::IsLocalPlayer, 13, {0x48, 0x83, 0xEC, 0x18, 0x48, 0x8B, 0x15, 0x8D, 0xE5, 0x6C, 0x04, 0x33, 0xC0}},
    // ... cmp [rdx+0xA5A0],rcx
    {rva::IsLocalPlayer + 0x1D, 7, {0x48, 0x39, 0x8A, 0xA0, 0xA5, 0x00, 0x00}},
    // ChrCtrlUpdate: mov rcx,[rcx+0x28] ; call AimTurnDecide
    {rva::AimTurnDecideCall - 4, 9, {0x48, 0x8B, 0x49, 0x28, 0xE8, 0x08, 0x5B, 0x0E, 0x00}},
    // ChrCtrlPostModules prologue: mov rax,rsp ; push rdi ; sub rsp,0x80
    {rva::ChrCtrlPostModules, 11, {0x48, 0x8B, 0xC4, 0x57, 0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00}},
}};

[[nodiscard]] inline bool matches(const Memory& m, const Signature& s) noexcept {
    std::array<uint8_t, 16> now{};
    return s.size <= now.size() && m.read(m.base() + s.rva, now.data(), s.size) &&
           std::memcmp(now.data(), s.bytes.data(), s.size) == 0;
}
// True only for an unpacked 1.09.0.0 image. Code bytes only, on purpose: the
// ChrCtrl vtable slot is replaced by ac6_strafe_hook.hpp at run time, and this
// function is called lazily by other features after that. Vtable contents are
// checked by the feature that depends on them (ac6::strafe::hookable).
[[nodiscard]] inline bool supported(const Memory& m) noexcept {
    if (!m.base()) return false;
    for (const auto& s : kSignatures)
        if (!matches(m, s)) return false;
    return true;
}

// ---------------------------------------------------------------- resolver
[[nodiscard]] inline uintptr_t worldChrMan(const Memory& m) noexcept {
    return ptr(m, m.base() + rva::WorldChrMan);
}
// The controlled AC. Exists in the garage as well as in missions.
[[nodiscard]] inline uintptr_t localPlayer(const Memory& m) noexcept {
    const auto wcm = worldChrMan(m);
    const auto player = wcm ? ptr(m, wcm + off::WCM_LocalPlayer) : 0;
    if (!player) return 0;
    uintptr_t vtable{};
    return get(m, player, vtable) && vtable == m.base() + rva::PlayerInsVtable ? player : 0;
}
[[nodiscard]] inline uintptr_t chrCtrl(const Memory& m, uintptr_t chr) noexcept {
    const auto ctrl = chr ? ptr(m, chr + off::Chr_ChrCtrl) : 0;
    if (!ctrl) return 0;
    uintptr_t vtable{}, owner{};
    return get(m, ctrl, vtable) && vtable == m.base() + rva::ChrCtrlVtable &&
           get(m, ctrl + off::Ctrl_Owner, owner) && owner == chr ? ctrl : 0;
}
// The controller the game itself uses for this ChrCtrl (same rule as the
// game's getter at rva::ChrController): the override if set, else the default.
[[nodiscard]] inline uintptr_t controller(const Memory& m, uintptr_t ctrl) noexcept {
    uintptr_t override{};
    if (!ctrl || !get(m, ctrl + off::Ctrl_CtlOverride, override)) return 0;
    if (override) return plausible(override) ? override : 0;
    return ptr(m, ctrl + off::Ctrl_MoveCtrl);
}
// True when `ctrl` is driven by the pad: its controller is the pad-driven
// class and belongs to the same character. For the local player this is
// "in a mission, under the player's control"; the garage AC has the base class.
// nullopt when it cannot be read.
[[nodiscard]] inline std::optional<bool> padDriven(const Memory& m, uintptr_t ctrl) noexcept {
    uintptr_t override{}, fallback{}, chr{};
    if (!ctrl || !get(m, ctrl + off::Ctrl_CtlOverride, override) || !get(m, ctrl + off::Ctrl_MoveCtrl, fallback) ||
        !get(m, ctrl + off::Ctrl_Owner, chr)) return {};
    const auto ctl = override ? override : fallback;
    if (!ctl) return false;
    uintptr_t vtable{}, owner{};
    if (!plausible(ctl) || !get(m, ctl, vtable) || !get(m, ctl + off::Ctl_Owner, owner)) return {};
    return vtable == m.base() + rva::PadCtlVtable && owner == chr;
}
[[nodiscard]] inline uintptr_t module(const Memory& m, uintptr_t chr, uint32_t slot) noexcept {
    const auto table = chr ? ptr(m, chr + off::Chr_Modules) : 0;
    return table ? ptr(m, table + slot) : 0;
}

struct Vec3 { float x{}, y{}, z{}; };
struct Quat { float x{}, y{}, z{}, w{1}; };
struct Pose { Quat orientation; Vec3 position; };
// Physics pose of a character (not the animated model matrix).
[[nodiscard]] inline std::optional<Pose> physicsPose(const Memory& m, uintptr_t chr) noexcept {
    const auto physics = module(m, chr, off::Mod_Physics);
    Pose pose;
    float p[4]{};
    if (!physics || !get(m, physics + off::Phys_Orientation, pose.orientation) ||
        !get(m, physics + off::Phys_Position, p)) return {};
    pose.position = {p[0], p[1], p[2]};
    return pose;
}
// The game's own fixed-lock test (rva::FixedLockTest): true while the fixed lock (R3) is on.
// nullopt when it cannot be read.
[[nodiscard]] inline std::optional<bool> fixedLock(const Memory& m) noexcept {
    uintptr_t manager{}, camera{};
    if (!get(m, m.base() + rva::LockTgtMan, manager) || !plausible(manager) ||
        !get(m, manager + off::LockMgr_AimCamera, camera)) return {};
    if (!camera) return false;
    uint8_t on{};
    if (!plausible(camera) || !get(m, camera + off::AimCam_FixedLock, on)) return {};
    return on != 0;
}
// All ones when nothing is locked. nullopt when the field cannot be read.
[[nodiscard]] inline std::optional<uint64_t> lockTarget(const Memory& m, uintptr_t chr) noexcept {
    uint64_t handle{};
    if (!chr || !get(m, chr + off::Chr_LockTarget, handle)) return {};
    return handle;
}

}  // namespace ac6::mem
