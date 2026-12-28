#pragma once
// Is the first page of the pause menu open? From game memory (ac6_scene.hpp), read only.
#include "ac6_scene.hpp"

namespace ac6::report {
// The pages below the first one (ASSEMBLY, SYSTEM, photo mode) use the place of the button.
[[nodiscard]] inline bool firstPage(const mem::Memory& m) noexcept {
    const auto menu = mem::ptr(m, m.base() + scene::rva::Menu);
    uintptr_t vtable{};
    return menu && mem::get(m, menu, vtable) && vtable == m.base() + scene::rva::MenuVtable &&
           mem::getOr(m, menu + scene::off::Menu_Pause, uint32_t{0}) == 7;
}
}  // namespace ac6::report
