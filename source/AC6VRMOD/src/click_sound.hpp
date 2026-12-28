#pragma once
// The clicks of the switches by a short way (docs/switch_sound.md). The game's sound engine mixes a tenth of a second ahead: a sound
// asked of it is heard 130 to 150 ms later (measured 2026-12-25), and under a finger that is late. So these few are played by the MOD
// itself, out of a file that AC6VR.exe makes from the player's own game (tools/GameSounds.cs), as loud as the engine would play them, and
// at the time when the picture of the push reaches the eyes. Without the file, or without a device, the engine plays them as before.
// Here is all but the device (click_output.hpp).
#include "own_sounds.hpp"
#include "picture_time.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <span>
#include <vector>

namespace ac6::clicksound {
inline constexpr int64_t kMs = 1'000'000;
inline constexpr int kRate = 48000;
inline constexpr int kTakes = ownsound::ClickLast - ownsound::Click + 1;
inline constexpr wchar_t kFile[] = L"switch-clicks.ac6pcm";
// From the table of own_sounds.hpp to the output of the game with all volumes at their highest: the buses -29.5 dB, the limiter at the
// end of them +6, and what a sound with a place loses.
inline constexpr float kWay = -23.7f;
inline constexpr float kToSide = .567f;      // a sound quite at the left is 9 dB louder there than at the right, as the engine has it
inline constexpr int64_t kLate = 150 * kMs;  // later than this it no longer belongs to the push
// These go past the game's mixer and the limiter at its end, so they have limits of their own. The loudest push with every volume of the
// game and the lever at the highest is 2.1 beside the ear; what is asked for above it cannot be right. All of them together stay below
// what the game itself gives out at most.
inline constexpr float kMostLoud = 2.15f, kCeiling = .84f;
inline constexpr int kInASecond = 40;
[[nodiscard]] inline float gain(int take) {
    return std::pow(10.f, (ownsound::kTakes[size_t(ownsound::Click + take)].decibels + kWay) / 20);
}
struct Sides { float left, right; };
// `right`: -1 quite at the left, 1 quite at the right. The power of both stays the same.
[[nodiscard]] inline Sides sides(float right) {
    const float a = (1 + kToSide * std::clamp(right, -1.f, 1.f)) * .78539816f;
    return {1.41421356f * std::cos(a), 1.41421356f * std::sin(a)};
}

// "AC6CLICK", 1, how many; each: the number of the recording, its rate, its length, 16 bit samples. Empty if anything does not fit.
[[nodiscard]] inline std::array<std::vector<float>, kTakes> read(std::span<const uint8_t> file) {
    std::array<std::vector<float>, kTakes> out;
    size_t at = 8;
    const auto number = [&](uint32_t& v) {
        if (file.size() < at + 4) return false;
        std::memcpy(&v, file.data() + at, 4);
        at += 4;
        return true;
    };
    uint32_t version = 0, count = 0;
    if (file.size() < 16 || std::memcmp(file.data(), "AC6CLICK", 8) != 0 || !number(version) || version != 1 || !number(count) || count > 16) return {};
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t recording = 0, rate = 0, length = 0;
        if (!number(recording) || !number(rate) || !number(length) || rate != uint32_t(kRate) || !length || length > 2 * kRate || file.size() - at < size_t(length) * 2) return {};
        for (int t = 0; t < kTakes; ++t) {
            if (ownsound::kTakes[size_t(ownsound::Click + t)].recording != recording) continue;
            out[size_t(t)].resize(length);
            for (uint32_t k = 0; k < length; ++k) {
                int16_t s;
                std::memcpy(&s, file.data() + at + 2 * size_t(k), 2);
                out[size_t(t)][k] = float(s) / 32768;
            }
        }
        at += size_t(length) * 2;
    }
    return out;
}

// Between the thread that draws, which asks, and the one of the device, which plays.
class Desk {
public:
    struct Heard { unsigned serial{}; int64_t due{}, at{}; };  // when it was to be heard, and when it was
private:
    struct Voice {
        unsigned serial{};       // 0: free
        int take{}, hand{};
        Sides loud{};
        int64_t due{}, asked{};
        double from{-1};         // the place in the recording; below 0: still to begin
        float fade{1}, fadeStep{};
    };
    std::array<std::vector<float>, kTakes> takes;  // not touched once `loaded`
    std::atomic<bool> loaded{}, plays{};
    std::mutex guard;
    std::array<Voice, 8> voices{};
    std::array<Heard, 8> heard{};
    unsigned wrote{}, told{}, serial{};
    int64_t second{}, said{};
    int asked{}, untold{};
    // Between the samples: a curve through four of them, for a device with another rate.
    static float sample(const std::vector<float>& x, double at) {
        const auto k = static_cast<long long>(at);
        const float t = float(at - double(k));
        const auto s = [&](long long i) { return i < 0 || i >= static_cast<long long>(x.size()) ? 0.f : x[size_t(i)]; };
        if (t == 0) return s(k);
        const float a = s(k - 1), b = s(k), c = s(k + 1), d = s(k + 2);
        return b + .5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
    }
public:
    // Once, before anything is played. Whether there is something to be played.
    bool load(std::span<const uint8_t> file) {
        if (loaded) return true;
        auto t = read(file);
        if (std::all_of(t.begin(), t.end(), [](const auto& x) { return x.empty(); })) return false;
        takes = std::move(t);
        loaded = true;
        return true;
    }
    [[nodiscard]] bool has() const { return loaded; }
    // The device: runs, or not any more.
    void runs(bool on) {
        plays = on;
        if (on) return;
        const std::lock_guard lock(guard);
        for (auto& v : voices) v.serial = 0;
    }
    [[nodiscard]] bool ready(int take) const { return plays && loaded && take >= 0 && take < kTakes && !takes[size_t(take)].empty(); }
    // To be heard at `due`, or as soon as it goes. The one before under the same hand gives way within 10 ms. 0: it is not played.
    // What cannot be right is not played (sound_gate.hpp), and every one has its line in the log.
    unsigned play(int take, int hand, Sides loud, int64_t now, int64_t due, soundgate::Kind kind = soundgate::Kind::Switch) {
        if (!ready(take)) return 0;
        const std::lock_guard lock(guard);
        const float most = std::max(loud.left, loud.right);
        soundgate::Told line{soundgate::Told::Started, kind, ownsound::id('e', ownsound::Click + take)};
        if (now < second || now - second >= 1000 * kMs) second = now, asked = 0;
        if (!std::isfinite(loud.left) || !std::isfinite(loud.right) || loud.left < 0 || loud.right < 0 || most > kMostLoud) line.what = soundgate::Told::Broken;
        else if (++asked > kInASecond) line.what = soundgate::Told::TooOften;
        if (line.held()) {
            ++soundgate::held;
            if (said && now >= said && now - said < 1000 * kMs) { ++untold; return 0; }
            line.more = unsigned(untold);
            said = now;
            untold = 0;
            soundgate::tell(line);
            return 0;
        }
        Voice* to = nullptr;
        for (auto& v : voices) {
            if (v.serial && v.hand == hand) {
                if (v.from < 0) v.serial = 0;
                else v.fadeStep = 1.f / (.010f * kRate);
            }
            if (!v.serial && !to) to = &v;
        }
        if (!to) to = &*std::min_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) { return int(a.serial - b.serial) < 0; });
        if (!++serial) ++serial;
        *to = {serial, take, hand, loud, due, now};
        line.playing = serial;
        line.gain = most;
        line.decibels = most > 0 ? 20 * std::log10(most) : -99;
        line.ms = int(takes[size_t(take)].size() * 1000 / kRate);
        ++soundgate::started;
        soundgate::tell(line);
        return serial;
    }
    // The thread of the device: `frames` more, to be heard from `when` on. Only the first two channels sound.
    void render(float* out, unsigned frames, unsigned channels, unsigned rate, int64_t when) {
        std::fill_n(out, size_t(frames) * channels, 0.f);
        if (!frames || !channels || !rate) return;
        const std::lock_guard lock(guard);
        const double step = double(kRate) / rate;
        for (auto& v : voices) {
            if (!v.serial) continue;
            const auto& x = takes[size_t(v.take)];
            unsigned first = 0;
            if (v.from < 0) {
                if (when - v.asked > kLate) { v.serial = 0; continue; }
                const int64_t wait = v.due > when ? (v.due - when) * int64_t(rate) / 1'000'000'000 : 0;
                if (wait >= int64_t(frames) && v.due - v.asked <= kLate) continue;     // in one of the next
                first = unsigned(std::min<int64_t>(wait, frames - 1));
                v.from = 0;
                heard[wrote++ % heard.size()] = {v.serial, v.due, when + int64_t(first) * 1'000'000'000 / int64_t(rate)};
            }
            for (unsigned k = first; k < frames; ++k, v.from += step) {
                if (v.from >= double(x.size()) || v.fade <= 0) { v.serial = 0; break; }
                const float s = sample(x, v.from) * v.fade;
                out[size_t(k) * channels] += s * v.loud.left;
                if (channels > 1) out[size_t(k) * channels + 1] += s * v.loud.right;
                v.fade -= v.fadeStep * float(step);
            }
        }
        // A clamp lets a number through that is none.
        for (size_t k = 0; k < size_t(frames) * channels; ++k) out[k] = std::isfinite(out[k]) ? std::clamp(out[k], -kCeiling, kCeiling) : 0.f;
    }
    [[nodiscard]] bool still() {
        const std::lock_guard lock(guard);
        return std::none_of(voices.begin(), voices.end(), [](const Voice& v) { return v.serial != 0; });
    }
    // For the log: one that has begun to sound.
    bool last(Heard& h) {
        const std::lock_guard lock(guard);
        if (wrote - told > heard.size()) told = wrote - unsigned(heard.size());
        if (told == wrote) return false;
        h = heard[told++ % heard.size()];
        return true;
    }
};
inline Desk desk;
}  // namespace ac6::clicksound
