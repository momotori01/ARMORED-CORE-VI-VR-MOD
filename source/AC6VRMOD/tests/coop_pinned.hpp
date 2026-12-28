#pragma once
// The tests that take this in were written with these numbers, and check with them that the parts do what they should. The user's own
// numbers are in src/coop_numbers.hpp and may be others: coop_numbers.cpp looks at those, and at every other number that fits.
#include "coop_numbers.hpp"
inline constexpr ac6::coopnumbers::Table kPinned{.copies{2, 2, 3}, .addedAp{1.f, 1.3f, 1.f}, .addedAttack{1.f, 1.f, 1.f}, .loneAp{2.5f, 4.f, 6.f}, .loneAttack{1.2f, 1.4f, 1.6f},
    .bossAp{2.5f, 4.f, 6.f}, .otherAp{2.f, 3.f, 4.f}, .attack{1.2f, 1.4f, 1.6f}, .guardSeconds{1.f, 2.f, 3.f}, .friendPercent{25.f, 25.f, 25.f}};
inline const bool pinned = (ac6::coopnumbers::table = kPinned, true);
