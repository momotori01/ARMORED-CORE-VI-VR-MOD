#pragma once
// The switch that lets the own AC lock allies (BACKLOG 55), as the parts share it. This header needs no other one.
//
//   cabin    press() when the pilot pushes the striped button. view() once per pair of eyes: `on` is the lamp and the
//            red background, `left` > 0 the alert on the front monitor, a new `warning` number the start of its sound.
//   markers  friendly(handle): that character is a friend's AC, whatever the switch says. view().on: allies may be shown
//            as targets. view().ally: the target that is locked now is an ally.
//   co-op    everything else: it takes the switch back (every sortie, the own shutdown, the view without a cabin), lets
//            the allies into the lock, tells the squad, and calls warn() for what the squad has told.
//
// The switch only opens the lock. That a hit counts does not depend on it. It also works alone, without a squad.
// Any thread. Times are std::chrono::steady_clock in ns.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace ac6::allylock {
inline int64_t clockNow() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
struct View {
    bool on{};               // the own switch: allies can be locked
    bool ally{};             // the target that is locked now is an ally
    uint32_t turn{};         // goes up with every change of `on`, also when it was taken back
    uint32_t warning{};      // number of the last warning, 0 = none yet. Another number: a new one starts, with its sound
    float left{};            // how long the last warning still stands, 5 .. 0 s
    std::wstring name;       // who has switched it on: the name of the pilot on Steam, may be Japanese, may be empty
};
class Board {
public:
    static constexpr int64_t kStands = 5'000'000'000;
    // The cabin: the button was pushed. What it is now.
    bool press() { const std::scoped_lock hold(lock); set(!now.on); return now.on; }
    [[nodiscard]] View view(int64_t ns = clockNow()) const {
        const std::scoped_lock hold(lock);
        View v = now;
        const auto gone = std::max<int64_t>(0, ns - at);           // the clock of a reader may be a moment behind
        v.left = v.warning && gone < kStands ? float(double(kStands - gone) * 1e-9) : 0.f;
        return v;
    }
    // The markers: is this character (ChrIns+0x08, the +0x80 of a lock point) the AC of a friend? Does not ask the switch.
    [[nodiscard]] bool friendly(uint64_t handle) const {
        if (!handle || handle == ~uint64_t{}) return false;                     // nobody
        const std::scoped_lock hold(lock);
        return std::ranges::find(squad, handle) != squad.end();
    }
    // The co-op.
    void friends(const std::array<uint64_t, 3>& handles) { const std::scoped_lock hold(lock); squad = handles; }   // 0: no AC there
    [[nodiscard]] bool on() const { const std::scoped_lock hold(lock); return now.on; }
    void off() { const std::scoped_lock hold(lock); set(false); }
    void locked(bool ally) { const std::scoped_lock hold(lock); now.ally = ally; }
    void warn(std::wstring_view pilot, int64_t ns = clockNow()) {
        const std::scoped_lock hold(lock);
        if (!++now.warning) ++now.warning;
        now.name.assign(pilot.substr(0, 32));
        at = ns;
    }
    void quiet() { const std::scoped_lock hold(lock); at = -kStands; }     // another sortie: an old warning is over
private:
    void set(bool on) { if (now.on == on) return; now.on = on; ++now.turn; if (!on) now.ally = false; }
    mutable std::mutex lock;
    View now;
    std::array<uint64_t, 3> squad{};
    int64_t at = -kStands;
};
inline Board& board() { static Board b; return b; }
}  // namespace ac6::allylock
