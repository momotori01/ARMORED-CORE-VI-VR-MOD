// Nothing leaves the radio louder than voiceloud::kMost, and the tones of COM go by the game's own volume settings (voice_loudness.hpp, BACKLOG 154 and 198).
#include "voice_loudness.hpp"
#include <cstdio>
#include <limits>
#include <random>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what, float a = 0) { if (!ok) { std::printf("FAIL %s (%.4f)\n", what, a); ++failures; } }
constexpr size_t kBlock = 1920;         // 20 ms, left and right
float setting[3]{1, 1, 1};
int refused = -1;
int parameter(uint32_t id, uint64_t object, uint32_t, float& v, int& scope) {
    for (int i = 0; i < 3; ++i) if (id == ac6::voiceloud::kSettings[size_t(i)] && object == ~0ull && scope == 1) { if (i == refused) return 2; v = setting[i]; return 1; }
    return 2;
}
}
int main() {
    using namespace ac6;
    std::mt19937 dice(154);
    std::uniform_real_distribution<float> any(-1, 1);
    // Whatever comes in, at whatever factor: never over the top, never a value that is none.
    VoiceCeiling c;
    VoiceGain whole;
    float most = 0;
    for (int n = 0; n < 4000; ++n) {
        std::vector<float> b(kBlock);
        const int kind = int(dice() % 6);
        const bool broken = kind == 1;
        const float loud = std::pow(10.f, any(dice) * 2);
        for (float& v : b) v = kind == 0 ? 0 : any(dice) * loud;
        if (kind == 1) for (int k = 0; k < 9; ++k) b[dice() % kBlock] = k % 3 == 0 ? std::numeric_limits<float>::quiet_NaN() : k % 3 == 1 ? std::numeric_limits<float>::infinity() : -std::numeric_limits<float>::max();
        if (kind == 2) for (size_t i = 0; i < kBlock; ++i) b[i] = i / 40 % 2 ? 1.f : -1.f;
        if (kind > 3) whole.apply(b, kind == 4 ? 2.f : 1.15f);
        bool far_ = false;
        for (const float v : b) far_ |= !(std::abs(v) <= 8);
        const float told = c.apply(b);
        float here = 0;
        for (const float v : b) { check(std::isfinite(v), "a number"); here = std::max(here, std::abs(v)); }
        check(here == told, "tells how loud it is", told);
        if (broken || far_) check(here == 0, "a broken block is silence", here);
        most = std::max(most, here);
    }
    check(most <= voiceloud::kMost && most > voiceloud::kMost - .01f, "never over the top", most);
    // A broken block does not take the louder half of the knob away for good.
    VoiceGain after;
    std::vector<float> one(kBlock, std::numeric_limits<float>::infinity());
    after.apply(one, 2);
    for (int n = 0; n < 60; ++n) { one.assign(kBlock, .1f); after.apply(one, 2); }
    check(std::abs(one.back() - .2f) < 1e-4f, "twice as loud again after a broken block", one.back());
    // What fits goes through as it is, also 0.6 s after the loudest that can come (sixteen times the ceiling).
    std::vector<float> speech(kBlock);
    for (size_t i = 0; i < kBlock; ++i) speech[i] = .45f * std::sin(float(i / 2) * .05f);
    for (int n = 0; n < 30; ++n) { auto b = speech; c.apply(b); if (n == 29) check(b == speech, "speech is left alone"); }
    // The voice gets quieter at once and comes back without a jump: a steady tone of full scale, then one of a third.
    VoiceCeiling d;
    float before = 0, jump = 0, end = 0;
    for (int n = 0; n < 30; ++n) {
        std::vector<float> b(kBlock / 2);
        for (size_t i = 0; i < b.size(); ++i) b[i] = (n < 10 ? 1.f : .33f) * std::sin(float(n * b.size() + i) * .02f);
        d.apply(b);
        for (size_t i = 0; i < b.size(); ++i) { if (n > 1 && !(n == 10 && i < 2)) jump = std::max(jump, std::abs(b[i] - before)); before = b[i]; if (n == 29) end = std::max(end, std::abs(b[i])); }
    }
    check(jump < .025f && end > .329f, "no jump", jump);
    // The log: one line for a stretch of sound, none for silence.
    VoicePlayed p;
    int lines = 0;
    VoicePlayed::Said said{};
    for (uint64_t ms = 1000; ms < 12000; ms += 20) {
        p.note(ms >= 3000 && ms < 5000 ? ms == 4000 ? .4f : .1f : .0001f);
        if (const auto s = p.tell(ms)) { ++lines; said = *s; check(ms >= 6980 && ms < 7040, "told after two still seconds", float(ms)); }
    }
    check(lines == 1 && std::abs(said.seconds - 2) < .001f && said.most == .4f, "one line", said.seconds);
    lines = 0;
    for (uint64_t ms = 20000; ms < 20000 + 150000; ms += 20) { p.note(.2f); lines += p.tell(ms).has_value(); }
    check(lines == 2, "each minute", float(lines));
    // The volumes as they are at first, and the speaker in the middle: a voice is as loud as it comes.
    check(std::abs(.65f * std::sqrt(.5f) * voiceloud::kCall - 1) < 1e-5f, "as loud as it comes");
    // The game's settings: the product of the three; one that cannot be read counts as 1; without the engine all is as loud as ever.
    boot::Engine e;
    check(voiceloud::ask(e) == 1, "no engine");
    e.parameter = parameter;
    setting[0] = .4f; setting[1] = .5f; setting[2] = .2f;
    check(std::abs(voiceloud::ask(e) - .04f) < 1e-6f, "the three settings", voiceloud::ask(e));
    setting[2] = 0;
    check(std::abs(voiceloud::ask(e) - .2f) < 1e-6f, "the friends are heard without the speech of the game", voiceloud::ask(e));
    setting[0] = 0;
    check(voiceloud::ask(e) == 0, "but not with everything off", voiceloud::ask(e));
    setting[0] = .4f; setting[2] = .2f;
    refused = 2;
    check(std::abs(voiceloud::ask(e) - .2f) < 1e-6f, "one cannot be read", voiceloud::ask(e));
    e.initialized = [] { return false; };
    check(voiceloud::ask(e) == 1, "an engine that does not run yet");
    std::printf(failures ? "%d failures\n" : "voice_loudness PASS\n", failures);
    return failures != 0;
}
