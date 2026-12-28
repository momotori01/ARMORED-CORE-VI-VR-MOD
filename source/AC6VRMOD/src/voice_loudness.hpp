#pragma once
// How loud the friends' voices and the tones of COM come out (BACKLOG 154 and 198). They have an output of their own, beside the game's.
//   kCall         what the volumes leave of a voice at VOL as it is at first (65 %) and with its speaker in the middle is given back: so it is
//                 as loud as voice_even.hpp makes it, as in a call. From 42o to 42u the volume settings of the game counted for the voices as
//                 well: with those of the user (0.08) they were a twenty-seventh of what came in, and nobody could follow them
//   gameLevel     those settings, multiplied. They count for the tones of COM and for idle() alone. Who has the speech of the game at nothing still hears
//                 them: that one then does not count
//   VoiceCeiling  the last thing before the device: nothing is louder than kMost, whatever comes in, and only the peaks over it are rounded
//                 off (VoicePeak); a block with a value that no voice has is silence. That a sudden noise is no louder than a loud word is
//                 seen to before the volumes, for each friend by himself (VoiceEven)
//   VoicePlayed   what went to the device, for the log: how long and how loud
#include "boot_sound.hpp"
#include "voice_even.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

namespace ac6 {
namespace voiceloud {
inline constexpr float kMost = .89f;    // of full scale, 1 dB below it
inline constexpr float kCall = 1.41421356f / .65f;
// The game's mixer, 0..1: overall, during play, and speech.
inline constexpr std::array<uint32_t, 3> kSettings{boot::number("MasterVolume"), boot::number("IngameMasterVolume"), boot::number("VoiceVolume")};
// Written by the game's present thread, read by the thread of the voice. 1 until the game was asked.
inline std::atomic<float> gameLevel{1.f};
// The static of the own radio when the AC is shot down (VoiceTx::process): a sound of the machine, so it goes with the game around it, and
// with the game at its loudest it still stays under a voice.
inline constexpr float kIdle = .174f, kMostIdle = .035f;     // of a sound of 0 LUFS
[[nodiscard]] inline float idle() {
    const float v = kIdle * gameLevel.load(std::memory_order_relaxed);
    return std::isfinite(v) ? std::clamp(v, 0.f, kMostIdle) : 0;
}
// What the three leave. One that cannot be read counts as 1, and so does the last at 0. Without the engine: 1.
[[nodiscard]] inline float ask(const boot::Engine& e) {
    float v = 1;
    if (!e.parameter || (e.initialized && !e.initialized())) return v;
    for (const auto id : kSettings) {
        const float s = e.whole(id, 1);
        if (id != kSettings.back() || s > 0) v *= s;
    }
    return v;
}
}  // namespace voiceloud

// One block after the other, in place, on the one audio thread. What fits is left alone to the last bit.
class VoiceCeiling {
    static constexpr float kNoVoice = 8;        // all of them at the loudest, VOL and the lever up, the speaker beside the ear: less than 3
    VoicePeak peak;
public:
    // `out`: left and right by turns. The loudest value that is left.
    float apply(std::span<float> out) {
        for (const float v : out) if (!(std::abs(v) <= kNoVoice)) {
            std::fill(out.begin(), out.end(), 0.f);
            return 0;
        }
        return peak.apply(out, voiceloud::kMost, 2);
    }
};

// Noted by the audio thread, told by the present thread: one stretch of sound, when it has been still for two seconds, or each minute.
class VoicePlayed {
    static constexpr float kHeard = .0005f;     // -66 dB
    std::atomic<uint32_t> blocks{};
    std::atomic<float> loudest{};
    uint32_t told{}, seen{};
    uint64_t begun{}, changed{};
public:
    struct Said { float seconds, most; };
    void note(float most) {
        if (!(most > kHeard)) return;
        float was = loudest.load(std::memory_order_relaxed);
        while (was < most && !loudest.compare_exchange_weak(was, most, std::memory_order_relaxed)) {}
        blocks.fetch_add(1, std::memory_order_release);
    }
    std::optional<Said> tell(uint64_t ms) {
        const uint32_t n = blocks.load(std::memory_order_acquire);
        if (n != seen) { if (seen == told) begun = ms; seen = n; changed = ms; }
        if (seen == told || (ms - changed < 2000 && ms - begun < 60000)) return {};
        const Said s{float(seen - told) * .02f, loudest.exchange(0, std::memory_order_relaxed)};
        told = seen;
        return s;
    }
};
namespace voiceloud { inline VoicePlayed played; }
}  // namespace ac6
