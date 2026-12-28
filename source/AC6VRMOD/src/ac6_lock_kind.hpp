#pragma once
// "Is a target held?" while the strafe's lock type override is in (BACKLOG 217, docs/locomotion_strafe.md).
//
// The action tables of the AC and of its weapons ask the lock by kind (condition id 40, row 35 of the conditions, exe+0x7D92D0):
// 0 a target is held, 1 the fixed lock is on, 2 both, 3 one more. An override N answers all of them by itself: kind N - 1 yes, the
// others no. So with ours (2) the body moves as under the fixed lock, and nobody hears any more that there is a target.
// Ten tables of melee weapons ask just that. From the lunge they go on to the swing when "22, and 17 or no target held": without a target
// after the shortest lunge there is, with one not before it is reached. With the strafe on, every lunge ended in its first update,
// target or not: 13 to 22 m. (The eleventh table is a shoulder weapon that opens fire by itself once a target is held.)
//
// So kind 0 is answered here as the game answers it with no override at all: the character's own vtable +0x698. With kind 1 still yes
// that is what the tables hear under a real fixed lock. Everything else goes to the game's function as it came. The body's table (384
// states) asks for kinds 1 and 3 only: walking, boosting and turning are as they were.
// For every character: a friend's AC has the same override on this PC (coop_partner_posture.hpp), and its lunge must not be short either.
// One pointer in the table of the conditions, no code patch. The game looks it up again for every question (exe+0x7DD870). Neither the
// override nor the request changes for it.
#include "ac6_mem.hpp"
#include <atomic>

namespace ac6::lockkind {
using Condition = bool (*)(void* self, uintptr_t chr, const int32_t* kind, uintptr_t fourth);
using TargetHeld = bool (*)(uintptr_t chr);
constexpr int32_t kTargetHeld = 0;
constexpr uint32_t kVtTargetHeld = 0x698;        // PlayerIns vtable: the handle of the target is not -1
constexpr uint32_t kTargetHeldRva = 0x0B68A00;
constexpr uint32_t kRow = mem::rva::BehaviourConditions + mem::kLockTypeConditionRow * 0x18;
// TargetHeld: sub rsp,0x28 ; mov rax,[rcx] ; lea rdx,[rsp+0x30] ; call [rax+0x6B8]
constexpr mem::Signature kSignature{kTargetHeldRva, 16, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x01, 0x48, 0x8D, 0x54, 0x24, 0x30, 0xFF, 0x90, 0xB8, 0x06}};

inline constinit std::atomic<Condition> original{};
// While our override was in: how often a table asked for a target, and how often there was one.
inline constinit std::atomic<uint64_t> asked{}, held{};

// The game's own function for everything but one question. Called on the game's threads, for any character; the reads are the ones the
// game's function makes itself (exe+0x7D92D6 to 0x7D92E4).
inline bool answer(void* self, uintptr_t chr, const int32_t* kind, uintptr_t fourth) {
    if (*kind == kTargetHeld) {
        const auto modules = *reinterpret_cast<const uintptr_t*>(chr + mem::off::Chr_Modules);
        const auto weapons = *reinterpret_cast<const uintptr_t*>(modules + mem::off::Mod_AimTurn);
        if (*reinterpret_cast<const int32_t*>(weapons + mem::off::AimTurn_LockTypeOverride) == mem::kLockTypeOverrideFixed) {
            const auto vtable = *reinterpret_cast<const uintptr_t*>(chr);
            const bool yes = (*reinterpret_cast<const TargetHeld*>(vtable + kVtTargetHeld))(chr);
            asked.fetch_add(1, std::memory_order_relaxed);
            if (yes) held.fetch_add(1, std::memory_order_relaxed);
            return yes;
        }
    }
    return original.load(std::memory_order_acquire)(self, chr, kind, fourth);
}

// The row still holds the game's function, and the player's own answer is the one read above.
[[nodiscard]] inline bool hookable(const mem::Memory& m) noexcept {
    uintptr_t row{}, own{};
    return mem::matches(m, kSignature) && mem::get(m, m.base() + kRow, row) && row == m.base() + mem::rva::LockTypeCondition &&
           mem::get(m, m.base() + mem::rva::PlayerInsVtable + kVtTargetHeld, own) && own == m.base() + kTargetHeldRva;
}
}  // namespace ac6::lockkind
