#pragma once
// The AC of another pilot while that pilot cannot act. docs/coop_game_link.md chapters 4 and 6.
//
// A pilot's PC sends what the pad asks for, also while its own game does not listen: shot down (coop_down_native.hpp
// empties the requests after they were noted for the friends), or thrown by a full strain gauge. The AC here is in
// neither state by itself: no hit counts for it in this world (coopfire::Shell), so it never staggers, and its wreck is
// only a pose. Unless the requests are held back here, the wreck shoots and gets up for every button its pilot pushes.
//
// And a wreck stays one while nothing is heard of its pilot (a menu, a film, a line that hangs): without anybody asking
// for the pose again the game lets the AC stand up after three seconds.
//
// Pure: no game memory.
#include "ac6_downed.hpp"
#include "coop_partner_stream.hpp"

namespace ac6::cooppartner {
// Shot down on its owner's PC.
[[nodiscard]] inline bool wrecked(const Place& p) noexcept { return downed::down(p.ap, true); }
// The first half of a stagger there (Strain::full, the mark the game sets for as long as the reaction plays; seen for
// 1.7 s on the own AC). That the own game takes no request during it is not seen in a recording yet: false = as before.
inline constexpr bool kStunStops = true;
[[nodiscard]] inline bool stunned(const Place& p) noexcept { return kStunStops && p.strain.full == 1; }
// What the AC is asked for in this update, of what its pilot asked for at the moment `shown`.
[[nodiscard]] inline Intent allowed(const Intent& asked, const std::optional<Place>& shown) noexcept {
    return shown && (wrecked(*shown) || stunned(*shown)) ? Intent{} : asked;
}
// Nothing is shown in this update, and the last that was shown in this mission was a wreck.
[[nodiscard]] inline bool lies(const std::optional<Place>& now, const std::optional<Place>& last, int32_t mission) noexcept {
    return !now && last && last->mission == mission && wrecked(*last);
}

// One PC (Echo): the pretended pilot is shot down for a while, so that its wreck can be looked at while the own AC goes
// on asking. From `ms[0]` to `ms[1]` after its AC came; {0, 0} = never. AC6VR_COOP_WRECK=<s>,<s>.
struct WreckWindow {
    std::array<uint64_t, 2> ms{};
    [[nodiscard]] bool at(bool there, uint64_t now) noexcept {
        if (!ms[1] || !there) { came.reset(); return false; }
        if (!came) came = now;
        return now - *came >= ms[0] && now - *came < ms[1];
    }
    std::optional<uint64_t> came;                               // when the AC came; kept by at()
};
}  // namespace ac6::cooppartner
