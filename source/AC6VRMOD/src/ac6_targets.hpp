#pragma once
// AC6 1.09.0.0: what the player's FCS is locked onto, read from game memory.
// Offline only. This is the anchor for every target-attached HUD element:
// the game's own HUD takes the lock reticle position from the same object
// (FE update 0x140CFFAF4 copies [[LockTgtMan+0x3030]+0xA0] into its data).
// Evidence and the remaining unknowns are in docs/marker_world.md.
//
// Rules are those of ac6_mem.hpp: unknown state means "no target". Nothing
// here writes to the game. From another thread a read is a racy snapshot, so
// every chain is read twice and dropped when it changed in between.
#include "ac6_mem.hpp"
#include <cmath>

namespace ac6::targets {
namespace rva {
    constexpr uint32_t EnemyVtable     = 0x3833BB8;  // EnemyIns: every character that is not an AC (coop_foes_native.hpp)
    constexpr uint32_t LockTgtMan     = 0x4E14790;  // LockTgtMan* (FD4Singleton static)
    constexpr uint32_t CSCamera       = 0x4E09E80;  // CSCamera* (FD4Singleton static)
    constexpr uint32_t FeLockCopy     = 0x0CFFAF4;  // FE update: mov rcx,[rax+0x3030] ; ... movups xmm0,[[rcx+0xA0]]
    constexpr uint32_t FeLockHandle   = 0x0CFF924;  // FE update: mov rax,[rcx+0x3038]
    constexpr uint32_t LockPointOwner = 0x0C2A9B0;  // ChrIns*(LockPoint*): handle at +0x80, kind nibble 1
    constexpr uint32_t CameraObject   = 0x06EF560;  // mov rax,[rcx+8] ; ret
    constexpr uint32_t ChrFromHandle  = 0x097F220;  // ChrIns*(WorldChrMan*, const FieldInsHandle*)
}
namespace off {
    // LockTgtMan
    constexpr uint32_t Man_Target     = 0x3030;  // lock entry*. Can stay set after the target is gone: the owner then reads "none"
    constexpr uint32_t Man_HudTarget  = 0x3038;  // lock entry* the HUD reports (handle, change detection)
    // lock entry (embedded at LockTgtMan+0x30, its position at +0 mirrors the point)
    constexpr uint32_t Entry_Range    = 0x60;    // float, metres from the player's AC to the lock point (HUD "165M")
    constexpr uint32_t Entry_Point    = 0xA0;    // lock point object*
    // lock point object
    constexpr uint32_t Point_Position = 0x00;    // float4, world
    constexpr uint32_t Point_Owner    = 0x80;    // FieldInsHandle of the character it belongs to
    // ChrIns
    constexpr uint32_t Chr_Handle     = 0x08;    // FieldInsHandle
    constexpr uint32_t Chr_NpcId      = 0x88;    // int32
    constexpr uint32_t Enemy_Npc      = 0x4718;  // -> {int32 id, int32, NpcParam row*}, one per character. EnemyIns only
    constexpr uint32_t Npc_Radius     = 0x18;    // float, metres
    // CSChrDataModule
    constexpr uint32_t Data_Hp        = 0x278;   // int, AP
    constexpr uint32_t Data_MaxHp     = 0x280;   // int
    // CSCamera -> camera object
    constexpr uint32_t Cam_Object     = 0x08;
    constexpr uint32_t Cam_Right      = 0x10;    // float4 rows: right, up, forward, position
    constexpr uint32_t Cam_Up         = 0x20;
    constexpr uint32_t Cam_Forward    = 0x30;
    constexpr uint32_t Cam_Position   = 0x40;
    constexpr uint32_t Cam_Fov        = 0x58;    // float, vertical, radians (0.7854 in AC TEST, same at +0x54/+0x5C)
}

// Sites this header depends on. All must match, as in ac6::mem::supported().
constexpr std::array<mem::Signature, 4> kSignatures{{
    {rva::FeLockCopy, 16, {0x48, 0x8B, 0x88, 0x30, 0x30, 0x00, 0x00, 0x48, 0x85, 0xC9, 0x74, 0x2F, 0x48, 0x8B, 0x81, 0xA0}},
    {rva::FeLockHandle, 7, {0x48, 0x8B, 0x81, 0x38, 0x30, 0x00, 0x00}},
    {rva::LockPointOwner, 13, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8D, 0x99, 0x80, 0x00, 0x00, 0x00}},
    {rva::CameraObject, 5, {0x48, 0x8B, 0x41, 0x08, 0xC3}},
}};
[[nodiscard]] inline bool supported(const mem::Memory& m) noexcept {
    if (!mem::supported(m)) return false;
    for (const auto& s : kSignatures)
        if (!mem::matches(m, s)) return false;
    return true;
}

// A FieldInsHandle names a character when the top nibble of its low dword is 1
// (the test at LockPointOwner). All ones means "none".
[[nodiscard]] constexpr bool characterHandle(uint64_t handle) noexcept {
    return handle != mem::kNoHandle && (handle & 0xF0000000ull) == 0x10000000ull;
}
// What the fire control can lock (0x140C2F770, 0x140C2FB10): a character, a projectile that can be shot down (3), an object of
// the map (6). Without the last two the game's sight would be gone and none of ours there while one is locked.
[[nodiscard]] constexpr bool lockable(uint64_t handle) noexcept {
    const auto kind = handle >> 28 & 0xF;
    return handle != mem::kNoHandle && (kind == 1 || kind == 3 || kind == 6);
}
[[nodiscard]] inline bool plausiblePoint(const float p[3]) noexcept {
    // Maps are a few kilometres across. Reject garbage and the origin filler.
    constexpr float limit = 1.0e6f;
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(p[i]) || std::abs(p[i]) > limit) return false;
    return true;
}

struct Lock {
    uint64_t owner{mem::kNoHandle};  // what the lock point belongs to: lockable()
    mem::Vec3 point{};               // where the game puts the lock reticle, world
    float range{};                   // the game's own distance to it, metres. 0 when unreadable
    uintptr_t entry{}, object{};     // identity only, never dereference later
    bool operator==(const Lock&) const = default;
};
inline bool operator==(const mem::Vec3& a, const mem::Vec3& b) noexcept {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

namespace detail {
struct Chain {
    uintptr_t entry{}, object{};
    uint64_t owner{};
    bool operator==(const Chain&) const = default;
};
[[nodiscard]] inline bool chain(const mem::Memory& m, Chain& out) noexcept {
    const auto man = mem::ptr(m, m.base() + rva::LockTgtMan);
    if (!man) return false;
    out.entry = mem::ptr(m, man + off::Man_Target);
    if (!out.entry) return false;
    out.object = mem::ptr(m, out.entry + off::Entry_Point);
    return out.object && mem::get(m, out.object + off::Point_Owner, out.owner);
}
}

// The current lock, or nullopt when nothing is locked or anything is in doubt.
[[nodiscard]] inline std::optional<Lock> lock(const mem::Memory& m) noexcept {
    detail::Chain first, second;
    float p[4]{};
    if (!detail::chain(m, first) || !mem::get(m, first.object + off::Point_Position, p) ||
        !detail::chain(m, second) || first != second) return {};
    if (!lockable(first.owner) || !plausiblePoint(p)) return {};
    float range{};
    if (!mem::get(m, first.entry + off::Entry_Range, range) || !(range > 0 && range < 100000.f)) range = 0;
    return Lock{first.owner, {p[0], p[1], p[2]}, range, first.entry, first.object};
}

// The camera the game renders with, as it is in memory right now.
struct View {
    mem::Vec3 right{}, up{}, forward{}, position{};
    float fovY{};  // radians
};
[[nodiscard]] inline std::optional<View> view(const mem::Memory& m) noexcept {
    const auto holder = mem::ptr(m, m.base() + rva::CSCamera);
    const auto cam = holder ? mem::ptr(m, holder + off::Cam_Object) : 0;
    float rows[4][4]{};
    float fov{};
    if (!cam || !mem::get(m, cam + off::Cam_Right, rows) || !mem::get(m, cam + off::Cam_Fov, fov)) return {};
    for (auto& row : rows)
        if (!plausiblePoint(row)) return {};
    auto unit = [](const float v[3]) {
        return std::abs(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] - 1) < 0.01f;
    };
    if (!unit(rows[0]) || !unit(rows[1]) || !unit(rows[2]) || !(fov > 0.01f && fov < 3.0f)) return {};
    auto v = [](const float r[4]) { return mem::Vec3{r[0], r[1], r[2]}; };
    return View{v(rows[0]), v(rows[1]), v(rows[2]), v(rows[3]), fov};
}

// AP of a character. nullopt when the module chain or the numbers are off.
struct Armor {
    int now{}, full{};
    [[nodiscard]] float ratio() const noexcept {
        return full > 0 ? (now <= 0 ? 0.f : now >= full ? 1.f : float(now) / float(full)) : 0.f;
    }
};
[[nodiscard]] inline std::optional<Armor> armor(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto data = mem::module(m, chr, mem::off::Mod_Data);
    Armor a;
    if (!data || !mem::get(m, data + off::Data_Hp, a.now) || !mem::get(m, data + off::Data_MaxHp, a.full) ||
        a.full <= 0 || a.full > 100000000 || a.now > a.full || a.now < -a.full) return {};
    return a;
}

// How far the body of an enemy reaches from its middle, metres: the radius the game itself gives it (NpcParam +0x18, 3 for
// most, 25 to 110 for the large ones). 0 for an AC, which is small, and when anything about it is off.
[[nodiscard]] inline float girth(const mem::Memory& m, uintptr_t chr) noexcept {
    uint64_t type{};
    int32_t kind{}, row{};
    float radius{};
    if (!chr || !mem::get(m, chr, type) || type != m.base() + rva::EnemyVtable) return 0;
    const auto record = mem::ptr(m, chr + off::Enemy_Npc), data = record ? mem::ptr(m, record + 8) : 0;
    return data && mem::get(m, chr + off::Chr_NpcId, kind) && mem::get(m, record, row) && kind == row &&
           mem::get(m, data + off::Npc_Radius, radius) && radius > 0 && radius <= 300 ? radius : 0;
}

// Handle -> ChrIns*. The game resolves a handle through per-area holders and
// virtual calls (WorldChrMan::GetChrInsFromHandle 0x14097F220 -> 0x14097F110),
// so the lookup is the game's own function rather than a copy of it. Game
// thread only. A result is accepted only when the character carries the handle.
using Resolver = uintptr_t (*)(const mem::Memory&, uint64_t handle) noexcept;
[[nodiscard]] inline uintptr_t confirmed(const mem::Memory& m, uintptr_t chr, uint64_t handle) noexcept {
    uint64_t own{};
    return mem::plausible(chr) && mem::get(m, chr + off::Chr_Handle, own) && own == handle ? chr : 0;
}
#ifndef AC6_MEM_NO_WINDOWS
namespace detail {
inline uintptr_t guardedLookup(uintptr_t function, uintptr_t manager, const uint64_t* handle) noexcept {
    __try {
        return reinterpret_cast<uintptr_t (*)(uintptr_t, const uint64_t*)>(function)(manager, handle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
}
[[nodiscard]] inline uintptr_t character(const mem::Memory& m, uint64_t handle) noexcept {
    static constexpr mem::Signature entry{rva::ChrFromHandle, 12,
        {0x48, 0x83, 0xEC, 0x28, 0xE8, 0xE7, 0xFE, 0xFF, 0xFF, 0x48, 0x85, 0xC0}};
    // Only the real process can be called into.
    if (&m != &mem::process() || !characterHandle(handle) || !mem::matches(m, entry)) return 0;
    const auto manager = mem::worldChrMan(m);
    if (!manager) return 0;
    return confirmed(m, detail::guardedLookup(m.base() + rva::ChrFromHandle, manager, &handle), handle);
}
#endif

// Everything one marker frame needs. Take it where the camera for the same
// rendered frame is decided, so the point and the picture belong together.
struct Snapshot {
    std::optional<Lock> lock;
    std::optional<mem::Vec3> player;  // physics position of the controlled AC
    // The game's own range when it has one, else from the AC's position.
    [[nodiscard]] std::optional<float> distance() const noexcept {
        if (lock && lock->range > 0) return lock->range;
        if (!lock || !player) return {};
        const float x = lock->point.x - player->x, y = lock->point.y - player->y, z = lock->point.z - player->z;
        const float d = std::sqrt(x * x + y * y + z * z);
        if (!std::isfinite(d)) return {};
        return d;
    }
};
[[nodiscard]] inline Snapshot snapshot(const mem::Memory& m) noexcept {
    Snapshot s;
    s.lock = lock(m);
    if (const auto player = mem::localPlayer(m))
        if (const auto pose = mem::physicsPose(m, player)) s.player = pose->position;
    return s;
}

}  // namespace ac6::targets
