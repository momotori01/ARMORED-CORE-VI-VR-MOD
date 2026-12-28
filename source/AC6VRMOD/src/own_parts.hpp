#pragma once
// The names of the parts the own AC wears, one log line whenever they change:
//   Own parts: HD_M_1080 BD_M_8070 AM_M_7010 ...
// tools/HdTextures.cs reads the last such line and makes the larger pictures of these parts first. Reads only.
#include "ac6_parts.hpp"
#include <string>

namespace ac6::ownparts {

[[nodiscard]] inline std::string worn(const mem::Memory& m) {
    std::string out;
    const auto set = parts::modelSet(m, mem::localPlayer(m));
    for (unsigned slot = 0; set && slot <= parts::kBooster; ++slot) {
        const auto p = parts::part(m, set, slot);
        if (!p || !parts::number(p->name)) continue;
        std::string name;
        for (unsigned i = 0; p->name[i] && p->name[i] < 128; ++i) name += static_cast<char>(p->name[i]);
        if (name.size() != 9 || out.find(name) != out.npos) continue;
        if (!out.empty()) out += ' ';
        out += name;
    }
    return out;
}

// Looks every two seconds. A list counts when it is read twice in a row: while the parts are being changed in the
// garage, or loaded, some slots are empty.
class Watch {
    std::string seen, told;
    uint64_t next{};
public:
    // True once for every new list; it is then in list().
    [[nodiscard]] bool look(uint64_t now, const mem::Memory& m) {
        if (now < next) return false;
        next = now + 2000;
        auto list = worn(m);
        const bool settled = !list.empty() && list == seen && list != told;
        seen = std::move(list);
        if (settled) told = seen;
        return settled;
    }
    [[nodiscard]] const std::string& list() const noexcept { return told; }
};

}  // namespace ac6::ownparts
