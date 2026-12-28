#pragma once
// The cabin is started by its pilot and by nothing else (BACKLOG 161). Who has no hand of his own in there does it with one press: A on
// the gamepad, or Z. From then on the pilot's hands work the switches and the starter by themselves, to the end (desktop_start.hpp).
//
// Here: which press that is. One that begins while the AC could be flown and something waits for the starter. A button that was down
// before, because it skipped a scene, closed a menu or answered a question, has to be let go of first, and what is pressed on in the
// first half second after such a thing does not count either. However long nobody presses, nothing happens.
// The A of a VR controller is none: `pad` is the player's gamepad before anything of the hands is put into it (padOwn(), pad.hpp).
#include <algorithm>
#include <cstdint>

namespace ac6::desktop {
class StartPress {
public:
    enum class Wait : uint8_t { none, start, restart };     // a dark cabin at the start of a sortie; the full meter after a shutdown
    static constexpr float calm = .5f;      // seconds with the AC in hand before a press starts a dark cabin
    static constexpr float limit = 6;       // seconds the hands have after the press. Then it goes without them
    // Once per frame. `free`: the buttons are the AC's, no menu and no scene has them. `pad`, `key`: 1 down, 0 up, below 0 not there.
    void step(Wait what, bool free, int pad, int key, float dt) noexcept {
        if (what != waits) { *this = {}; waits = what; }    // started, or something else to start: that wants a press of its own
        if (waits == Wait::none) return;
        dt = dt > 0 ? std::min(dt, .1f) : 0;
        if (pressed) { if (free) spent += dt; return; }
        since = free ? since + dt : 0;
        const bool counts = free && since >= (waits == Wait::start ? calm : 0);
        const int is[2]{pad, key};
        for (int i = 0; i < 2; ++i) {
            const bool on = counts && is[i] >= 0;
            pressed |= on && up[i] && is[i] > 0;
            up[i] = on && is[i] == 0;
        }
    }
    [[nodiscard]] bool asked() const noexcept { return pressed; }
    // The hands have not got there: covered by something, or not to be seen.
    [[nodiscard]] bool overdue(Wait what) const noexcept { return pressed && waits == what && spent >= limit; }

private:
    Wait waits{};
    float since{}, spent{};
    bool up[2]{}, pressed{};
};
}  // namespace ac6::desktop
