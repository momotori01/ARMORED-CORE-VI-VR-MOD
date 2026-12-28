// How loud a friend is heard (voice_even.hpp, BACKLOG 198): every microphone as loud as a call, 200 % twice as loud, a sudden noise no louder
// than a loud word, and headphones that take their sound in large portions lose none of it. Made-up voices, no device.
#include "voice_link.hpp"
#include "voice_device.hpp"
#include "voice_loudness.hpp"
#include <cstdio>
#include <random>
#include <vector>

namespace {
using namespace ac6;
int failures = 0;
void check(bool ok, const char* what, double a = 0, double b = 0) { if (!ok) { std::printf("FAIL %s (%.4f, %.4f)\n", what, a, b); ++failures; } }
constexpr size_t kBlock = 960;
using Sound = std::vector<float>;
double rms(std::span<const float> x) { double s = 0; for (const float v : x) s += double(v) * v; return x.empty() ? 0 : std::sqrt(s / double(x.size())); }
double peak(std::span<const float> x) { double m = 0; for (const float v : x) m = std::max(m, double(std::abs(v))); return m; }
// The part in which somebody speaks: the blocks that are not 20 dB under the loudest tenth of them.
double spoken(std::span<const float> x) {
    std::vector<double> all;
    for (size_t i = 0; i + kBlock <= x.size(); i += kBlock) all.push_back(rms(x.subspan(i, kBlock)));
    auto order = all;
    std::sort(order.begin(), order.end());
    const double floor = order[order.size() * 9 / 10] / 10;
    double s = 0, n = 0;
    for (const double v : all) if (v > floor) s += v * v, ++n;
    return std::sqrt(s / n);
}
// Vowels and hisses, four or five in a second, with a breath after a few of them. `loud`: the highest value, as in the log (raw=).
Sound voice(double seconds, float loud, float noise, unsigned seed, double pitch = 120) {
    std::mt19937 dice(seed);
    std::normal_distribution<float> hiss(0, 1);
    std::uniform_real_distribution<double> any(0, 1);
    Sound x(size_t(seconds * 48000) / kBlock * kBlock);
    double phase = 0;
    for (size_t at = 0; at < x.size();) {
        const int words = 4 + int(any(dice) * 5);
        for (int w = 0; w < words && at < x.size(); ++w) {
            const size_t length = size_t((.13 + .12 * any(dice)) * 48000);
            const double first = 350 + 450 * any(dice), second = 900 + 1400 * any(dice), stress = .45 + .55 * any(dice);
            const bool sharp = any(dice) < .25;
            for (size_t i = 0; i < length && at < x.size(); ++i, ++at) {
                const double shape = std::sin(3.14159265 * double(i) / double(length));
                phase += pitch * (1 + .08 * std::sin(double(at) * .0004)) / 48000;
                double v = 0;
                for (int k = 1; k < 24; ++k) {
                    const double f = pitch * k, a = (1 / (1 + std::pow((f - first) / 130, 2)) + .4 / (1 + std::pow((f - second) / 180, 2)) + .05) / std::sqrt(k);
                    v += a * std::sin(6.2831853 * k * phase);
                }
                x[at] = float(shape * stress * v);
                if (sharp && i < length / 4) x[at] = .15f * hiss(dice);
            }
        }
        at += size_t((.25 + .7 * any(dice)) * 48000);
    }
    const float most = float(peak(x));
    float low = 0;
    for (float& v : x) { low += .08f * (hiss(dice) - low); v = v / most * loud + low * 5 * noise; }
    return x;
}
Sound evened(Sound x, VoiceEven& e) { for (size_t i = 0; i + kBlock <= x.size(); i += kBlock) e.apply(std::span(x).subspan(i, kBlock)); return x; }
std::span<const float> after(const Sound& x, double seconds) { return std::span(x).subspan(size_t(seconds * 48000)); }

void microphones() {
    // The three of 12-26: raw=0.37 at the host, 0.27 and 1.0 from the first friend, 0.11 and 0.03 from the second.
    double least = 9, most = 0;
    for (const float loud : {1.f, .53f, .37f, .27f, .11f, .075f, .03f}) for (const double pitch : {110., 210.}) {
        VoiceEven e;
        const auto in = voice(14, loud, std::min(.0008f, loud * .01f), 7, pitch), out = evened(in, e);
        const double before = spoken(after(in, 3)), now = spoken(after(out, 3));
        std::printf("a microphone of %.3f, %3.0f Hz: %5.1f dB, evened %5.1f dB (x%.2f), highest %.2f\n", loud, pitch, 20 * std::log10(before), 20 * std::log10(now), e.gain(), peak(after(out, 1)));
        if (loud > .05f) least = std::min(least, now), most = std::max(most, now);
        else check(20 * std::log10(now) > -27, "nearly as loud: it is lifted twelve times and no more", 20 * std::log10(now));
        check(peak(out) <= VoiceEven::kTop, "no peak over the top", peak(out));
        // Heard from the first word on: half a second after the beginning it is there.
        check(spoken(std::span(out).subspan(24000, 48000)) > now * .5, "the first words", spoken(std::span(out).subspan(24000, 48000)), now);
    }
    check(20 * std::log10(least) > -23 && 20 * std::log10(most) < -17, "as loud as a call, 20 dB under full scale", 20 * std::log10(least), 20 * std::log10(most));
}
void rooms() {
    // Nobody speaks: a fan, some hiss. It never gets louder than it is, and quieter after a moment.
    for (const float noise : {.0005f, .003f, .01f, .03f}) {
        VoiceEven e;
        std::mt19937 dice(3);
        std::normal_distribution<float> any(0, 1);
        Sound x(48000 * 12);
        float low = 0;
        for (float& v : x) { low += .08f * (any(dice) - low); v = low * 5 * noise; }
        const auto out = evened(x, e);
        check(rms(out) <= rms(x) * 1.6 + 1e-6 && rms(after(out, 6)) <= std::max(rms(after(x, 6)) * 1.6, .001), "a room is not lifted", rms(x), rms(after(out, 6)));
        if (noise < .02f) check(rms(after(out, 8)) < rms(x) * .3, "and goes down", rms(x), rms(after(out, 8)));
    }
    // With a quiet voice in it that is lifted twelve times: between the phrases the noise stays 30 dB under the voice.
    VoiceEven e;
    auto x = voice(12, .05f, .0009f, 11);
    Sound quiet = voice(4, 1e-6f, .0009f, 12);
    x.insert(x.end(), quiet.begin(), quiet.end());
    const auto out = evened(x, e);
    check(rms(after(out, 13.5)) < spoken(std::span(out).subspan(48000 * 3, 48000 * 8)) * .032, "a pause is quiet", rms(after(out, 13.5)));
    // The word after a long pause is whole from its first block on.
    Sound word(kBlock);
    for (size_t i = 0; i < kBlock; ++i) word[i] = .03f * std::sin(float(i) * .03f);
    const double was = rms(std::span<const float>(word).subspan(240));
    e.apply(word);
    check(rms(std::span<const float>(word).subspan(240)) > was * e.gain() * .95, "the first block of a word", rms(word), was * e.gain());
    // A tone that is held for half a minute is no room.
    VoiceEven held;
    Sound tone(48000 * 30);
    for (size_t i = 0; i < tone.size(); ++i) tone[i] = .15f * std::sin(float(i % 48000) * 6.2831853f * 440 / 48000);
    const auto on = evened(tone, held);
    check(std::abs(rms(after(on, 1)) / VoiceEven::kSpeech - 1) < .02 && std::abs(rms(after(on, 29)) / VoiceEven::kSpeech - 1) < .02, "a held tone", rms(after(on, 29)));
}
void bursts() {
    // Static at full scale for a tenth, a half and three seconds in the middle of a quiet voice that is lifted: no louder than twice a loud
    // word, and a fifth of a second later the voice is what it would have been.
    for (const double seconds : {.02, .1, .5, 3.}) {
        VoiceEven e, f;
        auto x = voice(16, .1f, .0005f, 21);
        const auto clean = evened(x, f);
        std::mt19937 dice(5);
        std::uniform_real_distribution<float> any(-1, 1);
        const size_t from = 48000 * 8, to = from + size_t(seconds * 48000);
        for (size_t i = from; i < to; ++i) x[i] = any(dice);
        const auto out = evened(x, e);
        double most = 0;
        for (size_t i = from; i < to; i += kBlock) most = std::max(most, rms(std::span(out).subspan(i, kBlock)));
        check(most <= VoiceEven::kSudden * 1.01 && peak(out) <= VoiceEven::kTop, "a sudden noise", most, peak(out));
        const size_t back = (to / kBlock + 11) * kBlock;
        const double now = spoken(std::span(out).subspan(back, 48000 * 3)), want = spoken(std::span(clean).subspan(back, 48000 * 3));
        check(std::abs(now / want - 1) < .15, "the voice after it", now, want);
        std::printf("static of %.2f s: %.3f rms, the voice after it %.3f of %.3f\n", seconds, most, now, want);
    }
    // One that never ends, from the first block on.
    VoiceEven e;
    std::mt19937 dice(6);
    std::uniform_real_distribution<float> any(-1, 1);
    Sound x(48000 * 5);
    for (float& v : x) v = any(dice);
    check(rms(evened(x, e)) <= VoiceEven::kSudden * 1.01, "static alone", rms(x));
}
// Through both ends, as in a lobby. `old`: the friend's version does not even its voice and says nothing of it.
Sound heard(const Sound& says, float own, float list, float vol, bool old, float pan = 0) {
    const VoiceRoom a{1, 77, 3, {2}, 1}, b{2, 77, 3, {1}, 1};
    VoiceLink here{a, 0}, there{b, 0};
    VoiceStatus s{pan, vol, true}, t{0, 1, true};
    s.lobby = t.lobby = true;
    t.own = own;
    s.gains = {list, 1, 1};
    VoiceCeiling ceiling;
    VoiceGain whole;
    Sound out;
    VoiceLink::Mono none{};
    VoiceLink::Packet p{}, mine{};
    for (size_t i = 0; i + kBlock <= says.size(); i += kBlock) {
        VoiceLink::Mono m;
        std::copy_n(&says[i], kBlock, m.begin());
        check(there.transmit(m, t, p), "sent");
        if (old) for (size_t n = 0; n < 320; ++n) {
            const auto v = int16_t(std::lround(std::clamp(says[i + n * 3], -1.f, 1.f) * 32767));
            p[24 + n * 2] = uint8_t(v); p[25 + n * 2] = uint8_t(uint16_t(v) >> 8);
        }
        none.fill(0);
        (void)here.transmit(none, s, mine);
        check(here.ingest(2, p), "came");
        VoiceLink::Stereo o{};
        here.mix(o, s);
        whole.apply(o, voiceloud::kCall);
        (void)ceiling.apply(o);
        for (size_t n = 0; n < o.size(); n += 2) out.push_back(o[n]);
    }
    return out;
}
void ends() {
    const auto says = voice(12, .35f, .0005f, 31);
    const double call = spoken(after(heard(says, 1, 1, .65f, false), 3));
    std::printf("both ends, VOL as it is at first: %.1f dB at each ear\n", 20 * std::log10(call));
    check(20 * std::log10(call) > -23 && 20 * std::log10(call) < -17, "a call", 20 * std::log10(call));
    const double was = spoken(after(heard(says, 1, 1, .65f, true), 3));
    check(std::abs(was / call - 1) < .12, "a friend with an older version is as loud", was, call);
    // Every volume does what it says: also for a voice that was loud already.
    for (const float loud : {.05f, .35f, 1.f}) {
        const auto x = voice(12, loud, .0005f, 32);
        const double one = spoken(after(heard(x, 1, 1, .65f, false), 3)), two = spoken(after(heard(x, 1, 2, .65f, false), 3)), third = spoken(after(heard(x, 1, .3f, .65f, false), 3)),
                     theirs = spoken(after(heard(x, 2, 1, .65f, false), 3)), low = spoken(after(heard(x, .3f, 1, .65f, false), 3)), half = spoken(after(heard(x, 1, 1, .325f, false), 3)),
                     before = spoken(after(heard(x, 1, 2, .65f, true), 3)), full = spoken(after(heard(x, 1, 2, 1, false), 3));
        std::printf("a microphone of %.2f: 200 %% of the list x%.2f, of the friend x%.2f, of an older version x%.2f; 30 %% x%.2f and x%.2f; 200 %% and VOL up x%.2f\n", loud, two / one, theirs / one, before / one, third / one, low / one, full / one);
        check(std::abs(two / one - 2) < .06 && std::abs(theirs / one - 2) < .1 && std::abs(before / one - 2) < .25, "200 % is twice as loud", two / one, theirs / one);
        check(std::abs(third / one - .3) < .01 && std::abs(low / one - .3) < .01 && std::abs(half / one - .5) < .01, "30 % and half", third / one, low / one);
        check(full / one > 2.4, "200 % and VOL up", full / one);       // three times as loud, but for the peaks that are over the top
        check(peak(heard(x, 2, 2, 1, false, -1)) <= voiceloud::kMost + 1e-4, "never over the top");
    }
    // Nobody hears the mark: it changes a value by one of 32768 at most, and it is there.
    std::vector<int16_t> pcm(320), then;
    for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = int16_t(int(i * 37 % 65536) - 32768);
    then = pcm;
    check(!VoiceMark::on(pcm), "no mark");
    VoiceMark::put(pcm);
    int most = 0;
    for (size_t i = 0; i < pcm.size(); ++i) most = std::max(most, std::abs(pcm[i] - then[i]));
    check(VoiceMark::on(pcm) && most == 1, "the mark", most);
}
void peaks() {
    // A tone of one and a half times the top: held under it, without a step, and what is added to it is little.
    VoicePeak p;
    Sound x(48000);
    for (size_t i = 0; i < x.size(); ++i) x[i] = 1.335f * std::sin(float(i % 48000) * 6.2831853f * 300 / 48000);
    for (size_t i = 0; i < x.size(); i += 1920) (void)p.apply(std::span(x).subspan(i, 1920), .89f, 2);
    double s = 0, c = 0, all = 0;
    const auto y = after(x, .5);
    for (size_t i = 0; i < y.size(); ++i) { const double w = double(i) * 6.2831853 * 300 / 48000; s += y[i] * std::sin(w); c += y[i] * std::cos(w); all += double(y[i]) * y[i]; }
    const double tone = 2 * (s * s + c * c) / double(y.size()), rest = std::sqrt(std::max(0., all - tone) / all);
    std::printf("held under the top: highest %.3f, %.1f %% beside the tone\n", peak(x), rest * 100);
    check(peak(x) <= .89 && rms(y) > .5 && rest < .05, "a loud tone", rest);
    // What fits is not touched at all.
    VoicePeak q;
    Sound fits(1920, .5f);
    const auto same = fits;
    check(q.apply(fits, .89f, 2) == .5f && fits == same, "what fits");
}
// Headphones that take `portion` ms at once, and what is lost. The clock of both is the same.
struct Taken { unsigned lost{}, late{}; double longest{}; };
Taken phones(int portion, int blocks, int from) {
    VoiceQueue q;
    int waiting = 0, inside = 0;                 // blocks in the queue, and ms the device has taken and not yet played
    Taken t;
    for (int ms = 0; ms < blocks * 20; ++ms) {
        if (ms % portion == 0) while (waiting && inside < portion) { --waiting; inside += 20; }
        inside = std::max(0, inside - 1);
        if (ms % 20 == 7) {
            const bool in = q.takes(unsigned(waiting));
            check(waiting < int(VoiceQueue::kMost) || !in, "never more than there are", waiting);
            waiting += in;
            if (ms / 20 >= from) { t.lost += !in; t.longest = std::max(t.longest, double(waiting) * 20 + inside); }
        }
    }
    t.late = q.ahead();
    return t;
}
void devices() {
    for (const int portion : {10, 20, 40, 60, 80, 100, 120}) {
        const auto t = phones(portion, 3000, 100);
        std::printf("headphones that take %3d ms at once: %u of 2900 blocks lost, room for %u, at most %.0f ms wait\n", portion, t.lost, t.late, t.longest);
        check(t.lost <= 2, "nothing is lost", t.lost, portion);
        if (portion <= 40) check(t.late == VoiceQueue::kFirst, "no later than before", t.late, portion);
    }
    // A stop of the PC, and ten blocks at once after it: some more room, and it goes again.
    VoiceQueue q;
    int waiting = 0;
    unsigned most = 0;
    for (int n = 0; n < 6000; ++n) {
        if (n == 200) for (int k = 0; k < 10; ++k) waiting += q.takes(unsigned(waiting));
        waiting += q.takes(unsigned(waiting));
        waiting = std::max(0, waiting - 1);
        most = std::max(most, q.ahead());
    }
    check(most > VoiceQueue::kFirst && q.ahead() == VoiceQueue::kFirst, "it goes again", most, q.ahead());
}
}
int main() {
    microphones();
    rooms();
    bursts();
    ends();
    peaks();
    devices();
    std::printf(failures ? "%d failures\n" : "voice_even PASS\n", failures);
    return failures != 0;
}
