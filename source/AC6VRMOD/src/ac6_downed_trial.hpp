#pragma once
// Test runs only (background AC TEST): the local AC goes down and gets up again by the clock, so that the pose, smoke
// and sparks of ac6_downed.hpp can be photographed. AP is not touched and nothing is sent. Off unless asked for:
//   AC6VR_TEST_DOWNED=after,hold[,fall,ms,hold,ms,rise,smoke,sparks,burst]   seconds, seconds, then motions with
//                                                                 their lengths and effect numbers
//                                                                 (0 or left out = the default of ac6_downed.hpp)
//   AC6VR_TEST_DOWNED_AIR=1                                       `after` waits for the first jump: down 1 s after it
//   AC6VR_TEST_EFFECTS=after,seconds,number,number,...            instead: one effect after the other at the core
//   AC6VR_TEST_MOTIONS=after,seconds,number,number,...            instead: one motion after the other
// The motions carry "destroyed from here on" (coop_deathmark.hpp): that mark is kept away from the AC while a trial is on.
// Uses the one observer of ac6_strafe.hpp (game thread, inside the local player's update).
#include "ac6_body.hpp"
#include "ac6_downed.hpp"
#include "ac6_strafe.hpp"
#include "coop_deathmark.hpp"
#include <chrono>
#include <cwchar>

namespace ac6::downed {
struct Numbers {
    std::array<int, 32> value{};
    unsigned count{};
    [[nodiscard]] int at(unsigned i, int fallback) const noexcept { return i < count && value[i] > 0 ? value[i] : fallback; }
};
// "8,6,80100": digits and commas only, anything else gives nothing.
[[nodiscard]] inline Numbers numbers(const wchar_t* text) noexcept {
    Numbers out;
    long long now = 0;
    bool digit = false;
    for (;; ++text) {
        if (*text >= L'0' && *text <= L'9') {
            now = now * 10 + (*text - L'0');
            digit = true;
            if (now > 1000000000) return {};
        } else if (*text == L',' || *text == 0) {
            if (!digit || out.count == out.value.size()) return {};
            out.value[out.count++] = static_cast<int>(now);
            now = 0;
            digit = false;
            if (*text == 0) return out;
        } else {
            return {};
        }
    }
}
// Down from `after` to `after + hold` seconds of play since the first update of a character in a sortie. The pause menu
// stops the updates and does not count: the rig stays in it for about 45 s.
struct Clock {
    double after{8}, hold{6};
    uintptr_t actor{};
    double last{}, played{};
    [[nodiscard]] double seconds(uintptr_t chr, double now) noexcept {
        if (chr != actor) { actor = chr; played = 0; last = now; }
        played += std::clamp(now - last, 0., .1);
        last = now;
        return played;
    }
    [[nodiscard]] bool down(double t) const noexcept { return t >= after && t < after + hold; }
};

// A list "after,seconds,number,number,...": which number is due, 0 = none.
[[nodiscard]] inline unsigned due(const Numbers& list, double t) noexcept {
    if (list.count < 3 || list.value[1] < 1 || t < list.value[0]) return 0;
    const double turn = (t - list.value[0]) / list.value[1];
    return turn < list.count - 2 ? static_cast<unsigned>(turn) + 2 : 0;  // index into the list
}

namespace detail {
struct Trial {
    using Say = void (*)(const char* text);
    Say say{};
    Clock clock;
    Actor actor;
    Numbers effects, tour;
    body::Reader reader;
    coopdown::DeathMark mark;
    int kept{-1};
    unsigned shown{}, toured{};
    bool story{}, wasDown{}, waits{};  // waits: AC6VR_TEST_DOWNED_AIR, no jump yet
    double jumped{-1};
};
inline Trial& trial() noexcept { static Trial t; return t; }
inline Body bodyOf(const mem::Memory& m, body::Reader& reader) noexcept {
    const auto r = reader.read(m);
    if (!r) return {{NAN, NAN, NAN}, {}, {}, {}};
    const auto at = [](const auto& v) { return mem::Vec3{v.x, v.y, v.z}; };
    return {at(r->spine.position), at(r->head), at(r->left), at(r->right)};
}
inline void onUpdate(uintptr_t player, uintptr_t ctrl) {
    auto& t = trial();
    const auto& m = mem::process();
    if (!mem::padDriven(m, ctrl).value_or(false)) return;  // garage, demos
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const double seconds = t.clock.seconds(player, now);
    char line[200];
    if (const int k = t.mark.hold(m, player); k != t.kept) {
        t.kept = k;
        t.say(k ? "Downed trial: the mark of the motions is kept away" : "Downed trial: the mark of the motions cannot be kept away");
    }
    const auto show = [&](const Burst& b) {
        const bool ok = spawn(m, b);
        std::snprintf(line, sizeof line, "Downed trial: %.2f s effect %d at %.2f %.2f %.2f ok=%d", seconds, b.effect,
                      b.at.x, b.at.y, b.at.z, ok);
        t.say(line);
    };
    if (const unsigned turn = due(t.effects, seconds); turn > t.shown) {
        t.shown = turn;
        const auto body = bodyOf(m, t.reader);
        if (body.usable()) show({t.effects.value[turn], body.core});
    }
    if (const unsigned turn = due(t.tour, seconds); turn > t.toured && request(m, player, t.tour.value[turn])) {
        t.toured = turn;
        std::snprintf(line, sizeof line, "Downed trial: %.2f s motion %d asked, was %d", seconds, t.tour.value[turn],
                      motion(m, player).value_or(-2));
        t.say(line);
    }
    if (!t.story) return;
    if (t.waits && seconds >= t.clock.after) {
        const bool up = flying(motion(m, player).value_or(-1));
        if (!up || t.jumped < 0) t.jumped = up ? seconds : -1;
        if (up && seconds - t.jumped >= 1) {
            t.waits = false;
            t.clock.after = seconds;
        }
    }
    const bool isDown = !t.waits && t.clock.down(seconds);
    if (isDown != t.wasDown) {
        t.wasDown = isDown;
        std::snprintf(line, sizeof line, "Downed trial: %.2f s down=%d motion=%d", seconds, isDown, motion(m, player).value_or(-2));
        t.say(line);
    }
    const auto step = t.actor.step(m, player, isDown, isDown ? bodyOf(m, t.reader) : Body{}, now);
    if (step.asked) {
        const auto place = mem::physicsPose(m, player);
        std::snprintf(line, sizeof line, "Downed trial: %.2f s motion asked, was %d, phase %d, height %.2f", seconds,
                      motion(m, player).value_or(-2), static_cast<int>(t.actor.phase()), place ? place->position.y : NAN);
        t.say(line);
    }
    for (const auto& b : step.bursts) show(b);
}
}  // namespace detail

// Once, after ac6::strafe::install(). Returns true when a trial was asked for and is on.
inline bool attachTrial(detail::Trial::Say say) noexcept {
    wchar_t text[256]{};
    const auto option = [&](const wchar_t* name) {
        const auto n = GetEnvironmentVariableW(name, text, 256);
        return n > 0 && n < 256 ? numbers(text) : Numbers{};
    };
    auto& t = detail::trial();
    t.effects = option(L"AC6VR_TEST_EFFECTS");
    t.tour = option(L"AC6VR_TEST_MOTIONS");
    const auto n = option(L"AC6VR_TEST_DOWNED");
    t.story = n.count >= 2;
    if (!t.story && t.effects.count < 3 && t.tour.count < 3) return false;
    if (!downed::supported(mem::process())) {
        say("Downed trial: this game version is not supported");
        return false;
    }
    t.say = say;
    t.clock.after = n.at(0, 8);
    t.clock.hold = n.at(1, 6);
    Motions motions;
    motions.fall = n.at(2, motions.fall);
    motions.fallSeconds = n.at(3, static_cast<int>(motions.fallSeconds * 1000)) * .001;
    motions.hold = n.at(4, motions.hold);
    motions.holdSeconds = n.at(5, static_cast<int>(motions.holdSeconds * 1000)) * .001;
    motions.rise = n.at(6, motions.rise);
    t.waits = GetEnvironmentVariableW(L"AC6VR_TEST_DOWNED_AIR", text, 256) == 1 && text[0] == L'1';
    const Effects effects;
    t.actor = Actor{motions, {n.at(7, effects.smoke), n.at(8, effects.sparks), n.at(9, effects.burst)}};
    strafe::state().observer.store(&detail::onUpdate);
    say("Downed trial: on");
    return true;
}
}  // namespace ac6::downed
