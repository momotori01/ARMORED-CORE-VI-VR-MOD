#pragma once
// The one way out for every sound that this MOD asks the game's engine for (docs/own_sound_limits.md). Whoever plays one says what
// it is and how loud; here it is held to the most that its kind may have, and written to the log, each one. What cannot be right
// is not played: a loudness that is no number, nought, below it or above what the engine takes, one that the engine has not taken
// (it would play as loud as the last time), more of a kind at once than there can be, or one with every picture. What sounds
// longer than its kind can is stopped.
//
// Two do not come this way, because they go past the engine: the clicks of click_sound.hpp, which have the same rules there and the same
// line, and the voices of the friends, with a limit of their own (voice_radio.hpp).
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace ac6::soundgate {
enum class Kind : int { Start, Spark, Fall, Switch, Wheel, Up, Friend, Parts, Kick, Voice, Count };
struct Rule {
    const char* name;
    float own, game;           // the most that a recording of our own table, or one of the game's numbers, is multiplied by
    int atOnce, inASecond;     // of one player
    int longest;               // ms
};
// The loudest that each of them is asked for today, and nothing above it: tests/sound_gate.cpp counts it out again.
inline constexpr std::array<Rule, size_t(Kind::Count)> kRules{{
    {"start", 0, 8, 1, 6, 6000},            // 5.0 s
    {"spark", 1.24f, 16, 4, 8, 4000},       // one at a time with the chosen sound; the others one for each gap
    {"switches fall", 1, 4, 1, 2, 4000},
    {"switch", 1.77f, 0, 2, 16, 600},       // one for each hand
    {"wheel", .5f, 0, 2, 30, 600},
    {"button up", .4f, 0, 2, 16, 600},
    {"friend", 1, 5, 3, 3, 5000},           // .3 s and one each second; the game's own one may ring longer
    {"own parts", 1, 1, 2, 8, 900},         // .5 s
    {"co-op kick", 1, 4, 1, 2, 1500},       // one heavy impact, .65 s
    {"start voice", 0, 1, 1, 1, 6000},   // the machine's own line, 3.3 s
}};
inline constexpr float kTakes = 16;            // the engine takes no more
[[nodiscard]] constexpr const Rule& rule(Kind k) noexcept { return kRules[size_t(k)]; }

struct Ask {
    Kind kind{};
    bool own{};                // from our own table
    uint32_t event{};
    uint64_t object{};
    float gain{};
    int ms{};                  // how long it is, 0 = as long as its kind may be
    int ends{};                // it goes on until it is stopped: from the start on it fades, and is gone after so many ms
    float table{};             // decibels that the table adds
};
struct Told {
    enum What { Started, Refused, Broken, Unset, TooMany, TooOften, Cut } what{};
    Kind kind{};
    uint32_t event{}, playing{};
    float gain{}, decibels{};  // as it is played; and with what the table adds
    int ms{};
    unsigned more{};           // others that did not sound since the last line
    [[nodiscard]] bool held() const noexcept { return what >= Broken && what <= TooOften; }
};
[[nodiscard]] constexpr const char* name(Told::What w) noexcept {
    constexpr const char* names[]{"started", "refused by the engine", "held, no such loudness", "held, the engine did not take the loudness",
                                  "held, too many at once", "held, too often", "cut, longer than it can be"};
    return names[int(w)];
}
// Where the lines go. A test, or a program without a log, has none.
inline std::atomic<void (*)(const Told&)> listener{};
inline void tell(const Told& t) { if (const auto f = listener.load(std::memory_order_relaxed)) f(t); }
inline std::atomic<unsigned> started{}, held{};     // for the line of sound_level.hpp

// One for each player, under its lock. E: boot::Engine.
class Gate {
    struct Live { uint32_t playing{}; Kind kind{}; uint64_t since{}; int longest{}; };
    std::array<Live, 8> live{};
    struct Second { uint64_t since{}; int n{}; uint64_t told{}; unsigned quiet{}; bool any{}; };
    std::array<Second, size_t(Kind::Count)> seconds{};
    // It does not sound.
    Told hold(Told t, Told::What why, uint64_t now) {
        t.what = why;
        if (t.held()) ++held;
        auto& s = seconds[size_t(t.kind)];
        // Once a second at most: it may come with every picture.
        if (s.any && now >= s.told && now - s.told < 1000) { ++s.quiet; return t; }
        t.more = s.quiet;
        s.any = true;
        s.quiet = 0;
        s.told = now;
        tell(t);
        return t;
    }
public:
    // now: ms. `settable`: the object is ready to take a loudness (its listeners are its own).
    template <class E> Told post(const E& engine, const Ask& a, uint64_t now, bool settable = true) {
        const Rule& r = rule(a.kind);
        const float most = a.own ? r.own : r.game;
        Told t{Told::Started, a.kind, a.event};
        t.ms = a.ends ? a.ends : a.ms ? a.ms : r.longest;
        if (!std::isfinite(a.gain) || !(a.gain > 0) || a.gain > kTakes || !(most > 0)) return hold(t, Told::Broken, now);
        const float g = std::min(a.gain, most);
        watch(engine, now);
        int of = 0;
        for (const auto& l : live) of += l.playing && l.kind == a.kind;
        const auto free = std::find_if(live.begin(), live.end(), [](const Live& l) { return !l.playing; });
        if (of >= r.atOnce || free == live.end()) return hold(t, Told::TooMany, now);
        auto& s = seconds[size_t(a.kind)];
        if (now < s.since || now - s.since >= 1000) s.since = now, s.n = 0;
        if (s.n >= r.inASecond) return hold(t, Told::TooOften, now);
        // Without the function it plays as the game has it, which is 1.
        if (engine.gain) {
            if (!settable || engine.gain(a.object, ~0ull, g) != 1) return hold(t, Told::Unset, now);
            t.gain = g;
        }
        t.decibels = a.table + 20 * std::log10(engine.gain ? g : 1.f);
        t.playing = engine.post(a.event, a.object, 0, nullptr, nullptr, 0, nullptr, 0);
        if (!t.playing) return hold(t, Told::Refused, now);
        ++s.n;
        ++started;
        if (a.ends) engine.stop(t.playing, a.ends, 4);   // the engine sees to it, whether pictures come or not
        *free = {t.playing, a.kind, now, r.longest};
        tell(t);
        return t;
    }
    // The player has stopped it: the next one has its place.
    void gone(uint32_t playing) { for (auto& l : live) if (l.playing == playing) l = {}; }
    // Every frame.
    template <class E> void watch(const E& engine, uint64_t now) {
        for (auto& l : live) {
            if (!l.playing) continue;
            if (now < l.since || !engine.eventOf(l.playing)) { l = {}; continue; }
            if (now - l.since <= uint64_t(l.longest)) continue;
            engine.stop(l.playing, 60, 4);
            Told t{Told::Cut, l.kind, 0, l.playing};
            t.ms = int(now - l.since);
            tell(t);
            l = {};
        }
    }
};
}  // namespace ac6::soundgate
