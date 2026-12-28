#pragma once
// The user's numbers (12-26, 12-27) for a squad of 2, 3 and 4 pilots: the one place to change them. In a sortie of one everything is as the
// game has it. DIFFICULTY SCALING chooses between the first two groups; off: neither of them, the stagger is the same.
// How many enemies there are and their AP go by how many went out; the attack, the guard and the friends' part by how many can
// fight right now (coop_fighters.hpp). All PCs of a squad need the same numbers: whoever changes the first five rows or the AP of the
// second group for a version that others have already raises steamsquad::kVersion, too.
#include <algorithm>
#include <array>

namespace ac6::coopnumbers {
template<class T> using Row = std::array<T, 3>;                // for 2, 3 and 4 pilots
struct Table {
    // Enemies are added and made stronger.
    Row<unsigned> copies{2, 2, 3};                             // how many there are of an enemy or a boss, itself among them: 1 to 4
    Row<float> addedAp{1.f, 1.3f, 1.3f};                      // how many times the AP each of them has: 1 to 10
    Row<float> addedAttack{1.f, 1.2f, 1.1f};                   // and how many times the AP a hit of theirs takes off a pilot: 1 to 3. By the kind
                                                               // (isAdded): also the first of them, and one that there was no room for
    Row<float> loneAp{2.5f, 4.f, 5.f};                         // the same of the bosses there can be only one of (coop_foes_boss.hpp)
    Row<float> loneAttack{1.2f, 1.3f, 1.3f};
    // They are only made stronger.
    Row<float> bossAp{2.5f, 4.f, 5.f};
    Row<float> otherAp{2.f, 3.f, 4.f};
    Row<float> attack{1.2f, 1.3f, 1.3f};                       // of every enemy
    // The stagger, with every choice.
    Row<float> guardSeconds{2.f, 2.f, 3.f};                    // up again, an enemy takes next to no strain for so long: 0 to 10
    Row<float> friendPercent{20.f, 15.f, 10.f};                // so much of a friend's hit goes into the own gauge: 0 to 100
    bool operator==(const Table&) const = default;
};
template<class T> [[nodiscard]] constexpr T of(const Row<T>& row, unsigned pilots, T alone) noexcept {
    return pilots < 2 ? alone : row[std::min(pilots, 4u) - 2];
}
// What the code has been made and tested for.
[[nodiscard]] constexpr bool fits(const Table& t) noexcept {
    const auto in = [](const auto& row, auto least, auto most) { return std::all_of(row.begin(), row.end(), [&](auto v) { return v >= least && v <= most; }); };
    return in(t.copies, 1u, 4u) && in(t.addedAp, 1.f, 10.f) && in(t.loneAp, 1.f, 10.f) && in(t.bossAp, 1.f, 10.f) && in(t.otherAp, 1.f, 10.f) &&
           in(t.addedAttack, 1.f, 3.f) && in(t.loneAttack, 1.f, 3.f) && in(t.attack, 1.f, 3.f) && in(t.guardSeconds, 0.f, 10.f) && in(t.friendPercent, 0.f, 100.f);
}
static_assert(fits(Table{}));
inline Table table{};                                          // only tests write to it
}  // namespace ac6::coopnumbers
