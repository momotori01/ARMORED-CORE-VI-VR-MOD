#pragma once
// From the shutdown to the menu of MISSION FAILED (docs/mission_progress.md). The game takes 15 to 17 s for it, and all that
// time its ordinary UI stands in the picture: the ring, the gauges, AP 00000, the subtitles. controllers::Menus only supposes
// a menu there, one second after the AC is lost, so that the pad works it. Over a dark cabin nothing is to be seen before the
// game's script says that the page opens (progress::FinalPage).
#include <cstdint>
namespace ac6 {
class PageWait {
    uint64_t since{};
public:
    static constexpr uint64_t longest = 30000;   // ms. A page that is never told has to be seen at last: nobody could leave otherwise
    // `menu`: Menus::step. `seen`: a page that is known to stand: the pause menu, a cut, a film, the end of the mission.
    // `tells`: this mission says when its page opens. The arena does not, and there it is as it was.
    [[nodiscard]] bool step(bool menu, bool seen, bool tells, uint64_t ms) noexcept {
        if (!menu || seen || !tells) { since = 0; return false; }
        if (!since) since = ms ? ms : 1;
        return ms - since < longest;
    }
};
} // namespace ac6
