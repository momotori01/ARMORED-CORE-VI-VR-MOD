#pragma once
// The head, the arms, the legs or the weapons of the own AC leave the picture or come back (docs/body_camera.md, BACKLOG 79): one
// short digital sound of the game, while the noise runs over the part. It goes by the noise (part_fade.hpp, Fade::cue), not by the
// setting: what was changed in the pause is seen, and heard, when the game goes on. Several at once: one sound.
// As in ally_sound.hpp the game plays it itself. It goes out as the game's menu does: a pause in the middle does not take it away.
//
// AC6VR_HIDE_SOUND: 0 = silent. The sound is the choice of the user (12-24).
#include "own_sounds.hpp"

namespace ac6::hidesound {
// The game's own number, for when the table of our own is not there; and how much louder than the game has it.
struct Sound { uint32_t event; const char* name; float gain; };
inline constexpr std::array<Sound, 1> kSounds{{
    {boot::number("play_f000002100"), "f000002100", 1.f},   // tones that step up over a low hum
}};
inline constexpr int kFirst = 1;
inline constexpr uint64_t kApartMs = 120;    // nearer than that it is the same noise
[[nodiscard]] constexpr int pick(const wchar_t* text, unsigned long size) noexcept {
    return size == 1 && text[0] >= L'0' && text[0] <= L'0' + int(kSounds.size()) ? int(text[0] - L'0') : kFirst;
}
[[nodiscard]] inline int chosen() {
    static const int value = [] {
        wchar_t v[4]{};
        return pick(v, GetEnvironmentVariableW(L"AC6VR_HIDE_SOUND", v, 4));
    }();
    return value;
}

class Player {
    static constexpr uint64_t kObject = 0xAC6'0000'41D0ull;  // two in turn: the second does not touch what is left of the first
    boot::Engine engine;
    soundgate::Gate gate;
    unsigned was{};
    uint64_t last{};
    struct Ringing { uint32_t event{}, playing{}; uint64_t begun{}; };
    std::array<Ringing, 2> ringing{};
    size_t turn{};
    bool known{}, heard{};
public:
    struct Said {
        enum What { Nothing, NoEngine, Refused, Started, Ended } what{};
        uint32_t event{}, playing{};
        uint64_t ms{};
    };
    explicit Player(const boot::Engine& e) : engine(e) {}
    // Once per frame. `serial`: another number with the first picture of a noise. How it stands at the start is none.
    // `own`: the table of our own is loaded.
    Said frame(uint64_t now, unsigned serial, int choice, bool own) {
        if (engine.usable()) gate.watch(engine, now);
        for (auto& r : ringing)
            if (r.playing && engine.usable() && !engine.eventOf(r.playing)) {
                const Said out{Said::Ended, r.event, r.playing, now - r.begun};
                r = {};
                if (serial == was) return out;
            }
        const bool changed = known && serial != was;
        known = true;
        was = serial;
        if (!changed || choice < 1 || choice > int(kSounds.size()) || (heard && now - last < kApartMs)) return {};
        last = now;
        heard = true;
        if (!engine.usable() || !engine.initialized()) return {Said::NoEngine};
        const auto& s = kSounds[size_t(choice - 1)];
        const size_t i = turn++ % ringing.size();
        const uint64_t object = kObject + i;
        const uint32_t event = own ? ownsound::id('e', ownsound::Hide + choice - 1) : s.event;
        if (engine.registerObject(object, "AC6VR own parts") != 1) return {Said::Refused, event};  // known already: nothing happens
        const auto& take = ownsound::kTakes[size_t(ownsound::Hide + choice - 1)];
        const auto t = gate.post(engine, {soundgate::Kind::Parts, own, event, object, own ? 1.f : s.gain, take.ms, 0, own ? take.decibels : 0}, now,
                                 !engine.defaultListeners || engine.defaultListeners(object) == 1);
        if (t.held()) return {};
        const uint32_t playing = t.playing;
        if (!playing) return {Said::Refused, event};
        ringing[i] = {event, playing, now};
        return {Said::Started, event, playing};
    }
};
inline Player& player() {
    static Player one{boot::Engine::of(GetModuleHandleW(nullptr))};
    return one;
}
}  // namespace ac6::hidesound
