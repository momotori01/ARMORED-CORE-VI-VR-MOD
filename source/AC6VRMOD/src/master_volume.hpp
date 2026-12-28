#pragma once
// The volume of everything, set by the lever right of COM (master_lever.hpp, BACKLOG 95, docs/cabin_functions.md): up a little
// louder, down a little quieter, upright as the game has it. It counts during a sortie in the cockpit alone; in the garage, on the
// page of the result and at the title everything is as loud as ever.
//
// The game's own settings and its save are not touched. Its sound engine (Wwise 2021.1) has a volume for each output, behind the
// mixer and its limiter: that one is moved, in memory only. A game that has crashed starts with the usual volume. The sounds of the
// cabin are played by the same engine and go with it. The voices of the friends have an output of their own: whoever plays them
// multiplies them by gain().
#include <windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include "pause_settings.hpp"

namespace ac6::mastervolume {
// The one place of these numbers: the display, the engine and the tests take them from here.
inline constexpr int kPercent = 15;
inline constexpr std::array<float, 3> kFactor{1 - kPercent / 100.f, 1.f, 1 + kPercent / 100.f};  // down, upright, up
inline constexpr float kLoudest = .84f;     // what the game's limiter lets out at most (docs/boot_sound.md)
static_assert(kFactor[2] * kLoudest < 1, "the loudest sounds would be cut off");
static_assert(kFactor[0] > 0 && kFactor[0] < 1 && kFactor[1] == 1 && kFactor[2] > 1 && kPercent > 0 && kPercent < 100);
[[nodiscard]] constexpr float factor(int place) noexcept { return kFactor[size_t(place < 0 ? 0 : place > 0 ? 2 : 1)]; }

// For three seconds on the centre display (option_words.hpp).
namespace detail {
[[nodiscard]] constexpr std::array<wchar_t, 6> say(wchar_t sign) noexcept {
    return {sign, kPercent < 10 ? L' ' : wchar_t(L'0' + kPercent / 10), wchar_t(L'0' + kPercent % 10), L' ', L'%', 0};
}
inline constexpr auto kLess = say(L'-'), kMore = say(L'+');
}  // namespace detail
[[nodiscard]] constexpr options::Told told(int place, bool ja) noexcept {
    const std::wstring_view value = place < 0 ? std::wstring_view(detail::kLess.data(), 5) : place > 0 ? std::wstring_view(detail::kMore.data(), 5) : ja ? L"標準" : L"Normal";
    return {L"MASTER", ja ? L"全体の音量" : L"Master volume", value, 3, place < 0 ? 0 : place > 0 ? 2 : 1};
}

// Whether a sortie is on: from the first moment the pilot has the AC to the page of its result, or until the garage or the title is
// there. What comes in between (cutscenes, loading, a shutdown, the pause) belongs to it.
class Sortie {
    bool on{};
    uint64_t read{};
public:
    static constexpr uint64_t kBlind = 1000;    // ms. The game cannot be read for longer: the usual volume until it can
    struct In {
        bool known{}, begins{}, loading{}, result{};  // begins: scene::Step::sortie
        int mission{};                                // 0 none, scene::garage
    };
    bool step(const In& in, uint64_t now) noexcept {
        if (in.begins) on = true;
        if (in.known) {
            read = now;
            if (in.result || (!in.loading && (in.mission <= 0 || in.mission == 9001))) on = false;
        }
        return on && now - read < kBlind;
    }
};

// What the engine has been told. Called by the render thread, and by whoever takes the MOD down.
class Output {
public:
    using Set = int (*)(uint64_t output, float volume);     // AK::SoundEngine::SetOutputVolume, output 0 = the main one
    using Ready = bool (*)();
    static constexpr float kPerSecond = 1.f;                // how fast it moves: 15 % in 0.15 s, no step to be heard
    Output(Set s, Ready r) noexcept : set(s), ready(r) {}
    [[nodiscard]] bool usable() const noexcept { return set && ready && !refused; }
    // The same factor at the same time for a sound that does not go through the engine. Any thread.
    [[nodiscard]] float gain() const noexcept { return given.load(std::memory_order_relaxed); }
    // Every picture. True when it has arrived at another value.
    bool frame(float want, uint64_t now) noexcept {
        const float past = last && now > last ? float(now - last < 100 ? now - last : 100) / 1000 : 0;
        last = now;
        const float is = gain();
        if (!(want >= kFactor[0] && want <= kFactor[2])) want = 1;   // no such place of the lever
        if (is == want || !usable() || !ready()) return false;
        const float most = kPerSecond * past;
        const float next = want > is ? (want - is > most ? is + most : want) : (is - want > most ? is - most : want);
        if (next == is) return false;
        if (set(0, next) != 1) {
            // Not only the voices and never only half of it: then the lever does nothing.
            refused = true;
            set(0, 1.f);
            given = 1.f;
            return false;
        }
        given = next;
        return next == want;
    }
    // At once: the display of this MOD goes, the game goes on.
    void back() noexcept {
        if (gain() != 1 && set && ready && ready()) set(0, 1.f);
        given = 1.f;
    }
private:
    Set set{};
    Ready ready{};
    std::atomic<float> given{1.f};
    uint64_t last{};
    bool refused{};
};
[[nodiscard]] inline Output& output() {
    static Output one{reinterpret_cast<Output::Set>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(nullptr), "?SetOutputVolume@SoundEngine@AK@@YA?AW4AKRESULT@@_KM@Z"))),
                      boot::Engine::of(GetModuleHandleW(nullptr)).initialized};
    return one;
}
// For the voices of the friends (voice_*): the factor of this moment, 1 outside a sortie.
[[nodiscard]] inline float gain() { return output().gain(); }
}  // namespace ac6::mastervolume
