#pragma once
// Test runs only, one PC: after some seconds of play the own AC is shot down as in a co-op sortie, the REBOOT STANDBY
// fills while the second AC (AC6VR_COOP_PARTNER=1) is beside it, and the restart follows one second later, as if the
// starter had been pressed. Without a second AC a friend is taken to be there. Nothing is sent. Off unless asked for:
//   AC6VR_COOP_DOWN=seconds
// Uses the one observer of ac6_strafe.hpp (game thread, inside the own AC's update).
#include "ac6_downed_trial.hpp"
#include "coop_down_native.hpp"

namespace ac6::coopdown {
struct Trial {
    using Say = void (*)(const char* text);
    std::atomic<uintptr_t> ally{};  // the second AC, from the present thread
    Say say{};
    double after{};
    OwnDown own;
    RebootStandby standby;
    downed::Clock clock;
    body::Reader reader;
    uint64_t restarted{};
    double readyAt{};
    unsigned shown{};
    bool shot{};
};
inline Trial& trial() noexcept { static Trial t; return t; }

inline void onUpdate(uintptr_t player, uintptr_t ctrl) {
    auto& t = trial();
    const auto& m = mem::process();
    if (!mem::padDriven(m, ctrl).value_or(false)) return;  // garage, demos
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const double seconds = t.clock.seconds(player, now);
    char line[160];
    const auto say = [&](const char* what, double value) {
        std::snprintf(line, sizeof line, "Co-op down trial: %.2f s %s %.0f", seconds, what, value);
        t.say(line);
    };
    if (!t.shot && seconds >= t.after) {
        // What the game itself writes while the bit is held (exe+0x82C6A0).
        const auto data = mem::module(m, player, mem::off::Mod_Data);
        t.shot = true;
        say("shot down, AP written", data && mem::put<int32_t>(m, data + revive::off::Data_Hp, 1) ? 1 : 0);
    }
    const auto s = t.own.step(m, player, {1, t.restarted, downed::detail::bodyOf(m, t.reader), now});
    for (const auto& b : s.bursts) (void)downed::spawn(m, b);
    if (s.wentDown) say("down, shutdown", double(s.shutdown));
    if (s.gotUp) say("up again, AP", s.ap);
    std::optional<RebootStandby::Ally> friendAc;
    const auto other = t.ally.load(std::memory_order_acquire);
    if (const auto d = other ? between(m, player, other) : std::optional(0.f)) friendAc = {1, *d};
    const auto v = t.standby.step(int64_t(now * 1e9), s.down ? s.shutdown : 0, friendAc);
    if (!s.down) { t.shown = 0; t.readyAt = 0; return; }
    if (v.percent() / 20 != t.shown) {
        t.shown = v.percent() / 20;
        say("standby %, friend at m", friendAc ? friendAc->distance : -1);
        say("standby", v.percent());
    }
    if (v.ready && !t.readyAt) t.readyAt = now;
    if (t.readyAt && now - t.readyAt > 1) t.restarted = s.shutdown;
}
// Once, after ac6::strafe::install() and downed::attachTrial(), which has the observer first.
inline bool attachTrial(Trial::Say say) noexcept {
    wchar_t text[8]{};
    const auto n = GetEnvironmentVariableW(L"AC6VR_COOP_DOWN", text, 8);
    const auto given = n > 0 && n < 8 ? downed::numbers(text) : downed::Numbers{};
    if (!given.count || given.value[0] < 1) return false;
    if (!downed::supported(mem::process()) || strafe::state().observer.load()) {
        say("Co-op down trial: not possible in this run");
        return false;
    }
    auto& t = trial();
    t.say = say;
    t.after = given.value[0];
    strafe::state().observer.store(&onUpdate);
    say("Co-op down trial: on");
    return true;
}
}  // namespace ac6::coopdown
