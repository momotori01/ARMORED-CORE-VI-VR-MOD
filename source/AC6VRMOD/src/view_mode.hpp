#pragma once
// Which picture the pilot has chosen, in one place (BACKLOG 49 to 51; docs/view_mode.md). Two choices of two:
//   VIEW     cockpit: the cabin and everything this MOD adds to it.  normal: the game's own view, controls and UI.
//   DISPLAY  vr: in the headset.  desktop: on the monitor, no headset is looked for.
// VIEW can change at any time, also in a mission. DISPLAY stays as it was at the start of the game.
//
//   viewmode::cockpit()      whether what belongs to the cabin is to be there. Any thread, one load. It changes only
//                            between two presented frames.
//   viewmode::turns()        goes up with every change of the view: a part that remembers something of the frame before
//                            (a filter, a held turn, a pose) forgets it when this is another number than last time.
//   viewmode::want(View)     the settings in the game. wanted() is what they show.
//   viewmode::present(...)   addon.cpp alone, once per presented frame.
// AC6VR.cockpit.ini has the lines VIEW=0/1 and DISPLAY=0/1; they arrive here as AC6VR_VIEW and AC6VR_DISPLAY, read
// once, at the first question. Missing, or anything but 1, is 0: the cockpit in the headset, as before the choice.
#include <atomic>
#include <cstdint>
#include <cstdlib>

namespace ac6::viewmode {
enum class View : uint8_t { cockpit, normal };
enum class Display : uint8_t { vr, desktop };
inline constexpr const char* kView = "VIEW";          // the names of the lines, and with AC6VR_ before them of the variables
inline constexpr const char* kDisplay = "DISPLAY";

// The change itself. Pure: no clock, no game. The first pictures after it are black: they still carry the smear of the
// other camera (the game blends every frame with the ones before).
class Switch {
public:
    struct Config { unsigned pairs = 6; uint32_t most = 600; };    // black for so many finished pairs, at the most so many ms
    struct Step { View now{}; bool dark{}, turned{}; };            // turned: in this step
    constexpr explicit Switch(View first = {}) noexcept : now(first) {}
    // Once per presented frame. `paired`: the frame before reached both eyes.
    [[nodiscard]] constexpr Step step(View wanted, bool paired, uint64_t ms, Config c = {}) noexcept {
        if (wanted != now) {
            now = wanted;
            left = c.pairs;
            since = ms;
            return {now, left > 0, true};
        }
        if (left && paired) --left;
        if (left && !(ms - since < c.most)) left = 0;              // no pairs come (the flat panel): nothing stays black
        return {now, left > 0, false};
    }
private:
    View now;
    unsigned left{};
    uint64_t since{};
};

namespace detail {
[[nodiscard]] inline bool one(const char* variable) noexcept {
    char text[4]{};
    size_t size{};
    return getenv_s(&size, text, variable) == 0 && size == 2 && text[0] == '1';
}
struct State {
    std::atomic<uint32_t> at;                                      // turns << 1 | view
    std::atomic<View> wish;
    std::atomic<bool> dark{};
    const Display display;
    State() noexcept : at(uint32_t(one("AC6VR_VIEW"))), wish(View(at.load() & 1)), display(Display(one("AC6VR_DISPLAY"))) {}
};
[[nodiscard]] inline State& state() noexcept { static State s; return s; }
}

[[nodiscard]] inline View now() noexcept { return View(detail::state().at.load(std::memory_order_acquire) & 1); }
[[nodiscard]] inline bool cockpit() noexcept { return now() == View::cockpit; }
[[nodiscard]] inline uint32_t turns() noexcept { return detail::state().at.load(std::memory_order_acquire) >> 1; }
[[nodiscard]] inline Display display() noexcept { return detail::state().display; }
[[nodiscard]] inline bool desktop() noexcept { return display() == Display::desktop; }
[[nodiscard]] inline View wanted() noexcept { return detail::state().wish.load(std::memory_order_relaxed); }
inline void want(View v) noexcept { detail::state().wish.store(v, std::memory_order_relaxed); }
// Both eyes are black in this frame.
[[nodiscard]] inline bool dark() noexcept { return detail::state().dark.load(std::memory_order_relaxed); }

// Before anything of this frame asks for the view. True: this frame is the first after a change.
inline bool present(bool paired, uint64_t ms) noexcept {
    static Switch change(now());                                   // the Present thread only
    auto& s = detail::state();
    const auto step = change.step(wanted(), paired, ms);
    s.dark.store(step.dark, std::memory_order_relaxed);
    if (step.turned) s.at.store((turns() + 1) << 1 | uint32_t(step.now), std::memory_order_release);
    return step.turned;
}
}  // namespace ac6::viewmode
