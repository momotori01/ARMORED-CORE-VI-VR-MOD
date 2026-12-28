#pragma once
// What an ally hears when he is locked on by one of his own (docs/ally_lock.md): an alarm of the game. As in boot_sound.hpp the
// game plays its own sounds itself, by number: nothing of them is copied or shipped, and volume and output device are the game's.
#include "own_sounds.hpp"
#include <span>

namespace ac6::allysound {
struct Cue { int atMs; uint32_t event; float gain; };  // from the start of the warning, in this order

class Player {
    static constexpr uint64_t kObject = 0xAC6'0000'1FF0ull;  // of this MOD alone; one more for each cue, so that none cuts the last
    static constexpr int kLateMs = 400;  // the game stood still meanwhile: an alarm that comes too late is left out
    static constexpr size_t kMost = 5;
    boot::Engine engine;
    soundgate::Gate gate;
    std::array<uint32_t, kMost> playing{}, events{};
    std::array<uint64_t, kMost> begun{};
    uint32_t seen{};
    uint64_t since{};
    size_t next{};
    bool running{};
    void hush() {
        for (auto& p : playing) {
            if (p && engine.eventOf(p)) engine.stop(p, 80, 4);
            gate.gone(p);
            p = 0;
        }
        running = false;
    }
    // Something of the last warning is still to come, or still sounds.
    bool busy(size_t cues) const {
        if (next < cues && next < kMost) return true;
        for (const auto p : playing) if (p && engine.eventOf(p)) return true;
        return false;
    }
public:
    struct Said {
        enum What { Nothing, NoEngine, Refused, Late, Started, Hushed, Ended } what{};
        size_t cue{};
        uint32_t event{}, playing{};
        uint64_t ms{};  // how long it sounded: a sound that the game has dropped ends at once
    };
    explicit Player(const boot::Engine& e) : engine(e) {}
    // Once per frame. `warning`: the number of the last warning, 0 = none yet. `stands`: it is on the monitor now.
    Said frame(uint64_t now, uint32_t warning, bool stands, std::span<const Cue> plan) {
        Said out;
        const bool fresh = warning && warning != seen;
        seen = warning;
        gate.watch(engine, now);
        if (running && !stands) {
            hush();
            out.what = Said::Hushed;
        }
        // Warnings on top of each other: what has begun is heard to its end, as the plate stays up too.
        if (fresh && stands && !plan.empty() && !(running && busy(plan.size()))) {
            if (!engine.usable() || !engine.initialized()) return {Said::NoEngine};
            running = true;
            since = now;
            next = 0;
        }
        if (running && out.what == Said::Nothing)
            for (size_t i = 0; i < kMost; ++i)
                if (playing[i] && !engine.eventOf(playing[i]) && (next >= plan.size() || int64_t(now - since) < plan[next].atMs)) {
                    out = {Said::Ended, i, events[i], playing[i], now - begun[i]};
                    playing[i] = 0;
                    return out;
                }
        if (!running || next >= plan.size() || next >= kMost) return out;
        const auto& c = plan[next];
        const int64_t late = int64_t(now - since) - c.atMs;
        if (late < 0) return out;
        const size_t i = next++;
        out = {Said::Late, i, c.event};
        if (late > kLateMs) return out;
        out.what = Said::Refused;
        const uint64_t object = kObject + i;
        if (engine.registerObject(object, "AC6VR warning") != 1) return out;  // known already: nothing happens
        const bool own = c.event == ownsound::id('e', ownsound::Alarm);
        const auto& take = ownsound::kTakes[ownsound::Alarm];
        const auto t = gate.post(engine, {soundgate::Kind::Friend, own, c.event, object, c.gain, own ? take.ms : 0, 0, own ? take.decibels : 0}, now,
                                 !engine.defaultListeners || engine.defaultListeners(object) == 1);
        out.playing = playing[i] = t.playing;
        events[i] = c.event;
        begun[i] = now;
        if (out.playing) out.what = Said::Started;
        else if (t.held()) out.what = Said::Late;
        return out;
    }
};
inline Player& player() {
    static Player one{boot::Engine::of(GetModuleHandleW(nullptr))};
    return one;
}
// An alarm each time the words come on (once a second, ally_notice.hpp), as long as the plate stands, each as loud as the first.
// Picked by the user by ear (12-23), and no voice with it (12-24). `own`: the alarm comes from the table of our own, as it was
// recorded; by the game's number it is lower by half an octave and falls silent with the game's own alarms. So without the table it
// is another one, f000000007, that has no such limit.
inline std::span<const Cue> plan(bool own) {
    static constexpr auto with = [](uint32_t alarm, float gain) {
        return std::array<Cue, 5>{{{0, alarm, gain}, {1000, alarm, gain}, {2000, alarm, gain}, {3000, alarm, gain}, {4000, alarm, gain}}};
    };
    static constexpr auto mine = with(ownsound::id('e', ownsound::Alarm), 1.f), game = with(boot::number("play_f000000007"), 5.f);
    return own ? mine : game;
}
}  // namespace ac6::allysound
