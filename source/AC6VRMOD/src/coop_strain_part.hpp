#pragma once
// Where the game keeps the strain of an AC or an enemy, and what tells that part from others (docs/coop_game_link.md chapter 5).
#include "coop_foes_native.hpp"

namespace ac6::coopfoes {
namespace rva { constexpr uint32_t StrainVtable = 0x3816528, StrainVtableFoe = 0x3815E00, StrainVtableMore = 0x38147F0; }  // of an AC; of every other enemy, bosses too; the third there is
namespace off {
constexpr uint32_t Mod_Strain = 0xA0;
constexpr uint32_t Strain_Down = 0x1D8;                        // byte: staggers
}
[[nodiscard]] inline bool isStrain(const mem::Memory& m, uintptr_t part) noexcept {
    uint64_t vtable{};
    return part && mem::get(m, part, vtable) && (vtable == m.base() + rva::StrainVtable || vtable == m.base() + rva::StrainVtableFoe || vtable == m.base() + rva::StrainVtableMore);
}
// The same part of an AC whose table is a copy of the game's with another entry (coopfire::Shell, the AC of another
// pilot): the word before a table names its type, and the copy has the game's.
[[nodiscard]] inline bool isShelledStrain(const mem::Memory& m, uintptr_t part) noexcept {
    uint64_t vtable{}, type{}, stock{};
    return part && mem::get(m, part, vtable) && vtable > 8 && vtable != m.base() + rva::StrainVtable && mem::get(m, vtable - 8, type) &&
           mem::get(m, m.base() + rva::StrainVtable - 8, stock) && stock && type == stock;
}
}  // namespace ac6::coopfoes
