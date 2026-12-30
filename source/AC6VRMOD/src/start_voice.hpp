#pragma once
// "Main system: activating combat mode." The AC says it whenever its cabin is started from the dark: in the moment in which the
// lamps of the panel are all there, the monitor begins to come up and the start sound begins (docs/start_voice.md; the user, 12-30).
// Not after REBOOT and not when the AC has been brought back by a friend.
//
// The game has the line in most sorties of its own, some seconds before the pilot gets his AC, when the cabin is still dark. That
// one is stopped. Nothing of the game is changed for it: the engine gives every sound the next number, so once per frame the new
// numbers are looked at, and the line among them is stopped before it is heard. Ours is the same line, asked for once more on an
// object of our own: the game's voice in the language that is set there, under the game's own volume settings.
#include "boot_sound.hpp"
#include <cstring>
#include <utility>

namespace ac6::startvoice {
inline constexpr uint32_t kLine = boot::number("play_v510002000");
static_assert(kLine == 1604095556u);
inline constexpr uint32_t kMostNew = 512;       // more than that in one frame: a pause of ours, not to be looked through
inline constexpr uint64_t kSameStart = 30000;   // ms: the game's own that comes so soon after ours belongs to the same start
// As loud as the game says it, by the user's word (12-30), though the start sound covers the first word a little (docs/start_voice.md).
inline constexpr float kGain = 1;

// The number that the engine gave last, or null: only where the code that counts it is the one that was read (AC6 1.09.0.0).
struct Count {
    static constexpr uint32_t Code = 0x2CF68BA, Value = 0x4FD62E8;     // lock xadd [Value], ebp   in PostEvent
    static constexpr uint8_t kBytes[]{0xF0, 0x0F, 0xC1, 0x2D, 0x26, 0xFA, 0x2D, 0x02};
    // `size`: of the program in memory.
    [[nodiscard]] static const volatile uint32_t* of(const uint8_t* exe, size_t size) noexcept {
        return exe && size > Value + 4 && !std::memcmp(exe + Code, kBytes, sizeof kBytes)
                   ? reinterpret_cast<const volatile uint32_t*>(exe + Value) : nullptr;
    }
    [[nodiscard]] static const volatile uint32_t* game() noexcept {
        const auto exe = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
        if (!exe) return nullptr;
        const auto pe = reinterpret_cast<const IMAGE_NT_HEADERS*>(exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(exe)->e_lfanew);
        return of(exe, pe->OptionalHeader.SizeOfImage);
    }
};

class Player {
    static constexpr uint64_t kObject = 0xAC6'0000'C0BAull;
    boot::Engine engine;
    const volatile uint32_t* count{};
    soundgate::Gate gate;
    uint32_t seen{}, own{};
    uint64_t since{}, begun{};
    bool known{}, held{}, said{}, rings{};
public:
    struct In {
        bool dark{};      // the cabin waits for its start, or its panel comes up: no monitor yet
        bool begins{};    // for one frame: the monitor of a cabin that was dark begins to come up
        bool away{};      // the mission is being left, or another one loads
    };
    struct Said {
        enum What { Nothing, Held, Left, Started, Refused, Dropped, Twice, Ended } what{};
        uint32_t playing{};
        uint64_t ms{};    // since the game's own was stopped, 0 = there was none; Ended: how long ours was heard
    };
    Player(const boot::Engine& e, const volatile uint32_t* counter) : engine(e), count(counter) {}
    [[nodiscard]] bool usable() const { return engine.usable(); }
    [[nodiscard]] bool stops() const { return usable() && count; }     // else both are heard
    [[nodiscard]] bool waits() const { return held; }
    // Once per frame, after the cabin.
    Said frame(uint64_t now, const In& in) {
        if (!usable() || !engine.initialized()) return {};
        gate.watch(engine, now);
        Said out;
        if (rings && !engine.eventOf(own)) {
            rings = false;
            out = {Said::Ended, own, now - begun};
        }
        if (said && (in.away || now - begun > kSameStart)) said = false;
        if (count) {
            const uint32_t last = *count, fresh = last - seen;
            if (known && fresh <= kMostNew)
                for (uint32_t id = seen + 1; id - seen <= fresh; ++id) {
                    if (id == own || engine.eventOf(id) != kLine) continue;
                    if (in.away || !(in.dark || in.begins || said)) {
                        out = {Said::Left, id};
                        continue;
                    }
                    engine.stop(id, 0, 4);
                    out = {said ? Said::Twice : Said::Held, id};
                    if (said) continue;
                    held = true;
                    since = now;
                }
            seen = last;
            known = true;
        }
        if (in.away) {
            if (!std::exchange(held, false)) return out;
            return {Said::Dropped, 0, now - since};
        }
        // A cabin that is up without a start, or the game's own view: what was stopped is said there.
        if (!in.begins && (!held || in.dark)) return out;
        const uint64_t after = std::exchange(held, false) ? now - since : 0;
        if (engine.registerObject(kObject, "AC6VR start voice") != 1) return {Said::Refused, 0, after};
        const auto t = gate.post(engine, {soundgate::Kind::Voice, false, kLine, kObject, kGain}, now,
                                 !engine.defaultListeners || engine.defaultListeners(kObject) == 1);
        if (!t.playing) return {Said::Refused, 0, after};
        own = t.playing;
        begun = now;
        said = rings = true;
        return {Said::Started, own, after};
    }
};
inline Player& player() {
    static Player one{boot::Engine::of(GetModuleHandleW(nullptr)), Count::game()};
    return one;
}
}  // namespace ac6::startvoice
