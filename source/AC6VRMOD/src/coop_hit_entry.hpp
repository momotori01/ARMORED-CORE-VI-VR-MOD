#pragma once
// The entry through which every hit of the game goes, 7 of the table 0x143816528, may be ours (coop_foes_hit.hpp). For whoever
// wants to be sure that it is the game's own before it copies that table (coop_friendly_fire.hpp): this one is fine, too.
#include <atomic>
#include <cstdint>

namespace ac6 {
inline std::atomic<uint64_t> ourHitEntry{};                    // 0: not changed
// Asked first for every hit on an AC, once that entry is ours. True: it has been dealt with, and the game does nothing with it.
inline std::atomic<bool (*)(uintptr_t part, uintptr_t by, uintptr_t hit)> hitSpared{};
}
