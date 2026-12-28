// The clicks of the switches by the short way: the file, how loud and from where, and above all when. No device.
#include "click_sound.hpp"
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>

namespace {
using namespace ac6;
using namespace ac6::clicksound;
#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr, "click_sound:%d %s\n", __LINE__, #x); return false; } } while (0)
constexpr int64_t kSecond = 1'000'000'000;

struct File {
    std::vector<uint8_t> all;
    template <class T> void put(T v) { const auto* p = reinterpret_cast<const uint8_t*>(&v); all.insert(all.end(), p, p + sizeof v); }
    File(uint32_t version, uint32_t count) { for (char c : {'A', 'C', '6', 'C', 'L', 'I', 'C', 'K'}) all.push_back(uint8_t(c)); put(version); put(count); }
    void take(uint32_t recording, uint32_t rate, const std::vector<int16_t>& x) { put(recording); put(rate); put(uint32_t(x.size())); for (auto s : x) put(s); }
};
uint32_t recording(int take) { return ownsound::kTakes[size_t(ownsound::Click + take)].recording; }
// A step up at the first sample, so that its begin is seen to the sample; as long as the real ones.
std::vector<int16_t> step(int n, int16_t v = 16384) { return std::vector<int16_t>(size_t(n), v); }
File good() {
    File f(1, 4);
    f.take(recording(0), 48000, step(2955));
    f.take(12345, 48000, step(10));                 // of a later version: passed over
    f.take(recording(1), 48000, step(7576, 8192));
    f.take(recording(2), 48000, step(14663, -8192));
    return f;
}

bool file() {
    const auto f = good();
    const auto t = read(f.all);
    REQUIRE(t[0].size() == 2955 && t[1].size() == 7576 && t[2].size() == 14663 && t[0][0] == .5f && t[1][7575] == .25f && t[2][5] == -.25f);
    // Cut off anywhere, or anything of it changed: read or refused, and nothing beyond it is touched.
    for (size_t n = 0; n < f.all.size(); n += n < 100 ? 1 : 997) REQUIRE(read(std::vector<uint8_t>(f.all.begin(), f.all.begin() + ptrdiff_t(n)))[2].empty());
    std::mt19937 dice(7);
    for (int i = 0; i < 3000; ++i) {
        auto b = f.all;
        for (int k = 0; k < 3; ++k) b[dice() % (i & 1 ? 40 : b.size())] = uint8_t(dice());
        for (const auto& x : read(b)) REQUIRE(x.size() <= 2 * size_t(kRate));
    }
    {File g(2, 1); g.take(recording(0), 48000, step(9)); REQUIRE(read(g.all)[0].empty());}
    {File g(1, 1); g.take(recording(0), 44100, step(9)); REQUIRE(read(g.all)[0].empty());}
    Desk d;
    REQUIRE(!d.load({}) && !d.has() && !d.play(0, 0, {1, 1}, 0, 0));
    REQUIRE(d.load(f.all) && d.has() && !d.ready(0) && !d.play(0, 0, {1, 1}, 0, 0));      // no device yet
    d.runs(true);
    REQUIRE(d.ready(0) && d.ready(2) && !d.ready(3) && !d.ready(-1));
    return true;
}
// A device that fetches `block` samples at a time, each heard `behind` after it is asked for.
struct Room {
    Desk desk;
    unsigned rate, block, channels;
    int64_t behind, now = 5 * kSecond;
    std::vector<float> left, right;     // all of it
    std::vector<int64_t> at;            // when each block is heard
    Room(unsigned r, unsigned b, int64_t late, unsigned c = 2) : rate(r), block(b), channels(c), behind(late) { desk.load(good().all); desk.runs(true); }
    void fetch() {
        std::vector<float> x(size_t(block) * channels, 9.f);
        desk.render(x.data(), block, channels, rate, now + behind);
        at.push_back(now + behind);
        for (unsigned k = 0; k < block; ++k) {
            left.push_back(x[size_t(k) * channels]);
            right.push_back(channels > 1 ? x[size_t(k) * channels + 1] : 0);
            for (unsigned c = 2; c < channels; ++c) if (x[size_t(k) * channels + c] != 0) left.back() = 99;
        }
        now += int64_t(block) * kSecond / rate;
    }
    void run(int64_t length) { for (const auto end = now + length; now < end;) fetch(); }
    // When the first sample that is not silent is heard; 0: there is none.
    int64_t heard(size_t from = 0) const {
        for (size_t k = from; k < left.size(); ++k) if (left[k] != 0 || right[k] != 0) return at[k / block] + int64_t(k % block) * kSecond / rate;
        return 0;
    }
};

bool times() {
    // With the picture, to a sample, wherever in a step of the device it is asked for; when that is no longer possible, with the next step.
    for (const auto& [rate, block] : {std::pair{48000u, 480u}, {48000u, 240u}, {48000u, 128u}, {44100u, 441u}, {96000u, 960u}, {192000u, 1920u}}) {
        const int64_t period = int64_t(block) * kSecond / rate;
        for (int64_t behind : {5 * kMs, 15 * kMs, 40 * kMs}) for (int64_t ahead : {0 * kMs, 8 * kMs, 14 * kMs, 26 * kMs, 60 * kMs}) for (int part = 0; part < 7; ++part) {
            Room r(rate, block, behind);
            r.run(30 * kMs);
            const int64_t asked = r.now - period * part / 7, due = ahead ? asked + ahead : 0;
            REQUIRE(r.desk.play(0, 1, {1, 1}, asked, due));
            r.run(200 * kMs);
            const auto h = r.heard();
            const int64_t soonest = r.at[size_t(30 * kMs / period)];
            REQUIRE(h != 0);
            if (due > soonest + period) REQUIRE(std::abs(h - due) <= 2 * kSecond / rate);
            else REQUIRE(h <= std::max(due, soonest + period) + 2 * kSecond / rate);
            Desk::Heard told;
            REQUIRE(r.desk.last(told) && told.due == due && std::abs(told.at - h) <= kSecond / rate && !r.desk.last(told));
            // As long as it is, and then nothing.
            size_t loud = 0;
            for (float v : r.left) loud += v != 0;
            REQUIRE(std::abs(double(loud) / rate - 2955. / 48000) < .0002 && r.desk.still());
        }
    }
    // The device has not asked for long: what is old is not played, and what is asked for the far future comes at once.
    {Room r(48000, 480, 10 * kMs); r.desk.play(0, 0, {1, 1}, r.now, r.now + 10 * kMs); r.now += 400 * kMs; r.run(100 * kMs); REQUIRE(!r.heard() && r.desk.still());}
    {Room r(48000, 480, 10 * kMs); r.desk.play(0, 0, {1, 1}, r.now, r.now + 5 * kSecond); r.run(100 * kMs); REQUIRE(r.heard() && r.heard() < 5 * kSecond + 40 * kMs);}
    {Room r(48000, 480, 10 * kMs); r.desk.play(0, 0, {1, 1}, r.now, 0); r.desk.runs(false); r.desk.runs(true); r.run(100 * kMs); REQUIRE(!r.heard());}
    return true;
}
bool levels() {
    // As loud as the engine plays them: a light click, and the others by the table of own_sounds.hpp.
    REQUIRE(std::abs(gain(0) - .776f) < .01f && std::abs(gain(1) / gain(0) - std::pow(10.f, -8.5f / 20)) < .001f && std::abs(gain(2) / gain(0) - std::pow(10.f, -13.f / 20)) < .001f);
    for (float r : {-1.f, -.3f, 0.f, .7f, 1.f, 5.f}) { const auto s = sides(r); REQUIRE(std::abs(s.left * s.left + s.right * s.right - 2) < 1e-4f && (r == 0 ? std::abs(s.left - s.right) < 1e-5f : (s.right > s.left) == (r > 0))); }
    {const auto s = sides(-1); const float apart = 20 * std::log10(s.left / s.right); REQUIRE(apart > 8.5f && apart < 9.5f);}
    // On both ears as asked, on more channels only on the first two, on one alone the left; never over full scale.
    for (unsigned channels : {1u, 2u, 6u, 8u}) {
        Room r(48000, 480, 10 * kMs, channels);
        r.desk.play(0, 0, {.5f, .25f}, r.now, 0); r.run(30 * kMs);
        REQUIRE(r.left[100] == .25f && r.right[100] == (channels > 1 ? .125f : 0.f));
        // What cannot be right is silent; the loudest that can be, under both hands, stays at the ceiling.
        const size_t from = r.left.size();
        const float none = std::nanf(""), whole = std::numeric_limits<float>::infinity();
        for (const Sides s : {Sides{9, 9}, {none, .5f}, {.5f, none}, {whole, 0}, {-1, .5f}, {.5f, -whole}, {.5f, 2.2f}}) REQUIRE(!r.desk.play(0, 1, s, r.now, 0));
        r.run(100 * kMs);
        for (size_t k = from + 5000; k < r.left.size(); ++k) REQUIRE(r.left[k] == 0 && r.right[k] == 0);
        r.desk.play(0, 0, {2, 2}, r.now, 0); r.desk.play(0, 1, {2, 2}, r.now, 0); r.run(30 * kMs);
        REQUIRE(*std::max_element(r.left.begin(), r.left.end()) == kCeiling && kCeiling < 1);
    }
    return true;
}
// Every one that is played has its line, one with every picture is held back, and the loudest push there can be is not refused.
bool limits() {
    static std::vector<soundgate::Told> lines;
    soundgate::listener = [](const soundgate::Told& t) { lines.push_back(t); };
    Room r(48000, 480, 10 * kMs);
    REQUIRE(r.desk.play(0, 0, {.5f, .25f}, r.now, 0, soundgate::Kind::Wheel) && lines.size() == 1 && lines[0].kind == soundgate::Kind::Wheel && lines[0].gain == .5f && lines[0].ms == 61 && lines[0].playing);
    const float loudest = gain(0) * soundgate::rule(soundgate::Kind::Switch).own * 1.15f;
    for (float side : {-1.f, 1.f}) { const auto s = sides(side); REQUIRE(std::max(s.left, s.right) * loudest < kMostLoud && r.desk.play(0, 0, {s.left * loudest, s.right * loudest}, r.now, 0)); }
    r.now += 2 * kSecond;
    lines.clear();
    int played = 0;
    for (int i = 0; i < 900; ++i) { played += r.desk.play(0, i & 1, {1, 1}, r.now, 0) != 0; r.fetch(); }     // nine seconds, one every 10 ms
    size_t started = 0;
    for (const auto& l : lines) started += l.what == soundgate::Told::Started;
    REQUIRE(played <= 10 * kInASecond && played >= 8 * kInASecond && started == size_t(played) && lines.size() - started <= 10);
    // A recording that is no recording any more, as loud as it gets: never above the ceiling, never without a value.
    std::mt19937 dice(11);
    std::vector<int16_t> junk(48000);
    for (auto& v : junk) v = int16_t(dice());
    File f(1, 1);
    f.take(recording(0), 48000, junk);
    Desk d;
    d.load(f.all); d.runs(true);
    std::vector<float> x(960);
    for (int i = 0; i < 200; ++i) { d.play(0, i & 1, {2, 2}, i * 10 * kMs, 0); d.render(x.data(), 480, 2, i & 2 ? 44100 : 48000, i * 10 * kMs); for (float v : x) REQUIRE(std::isfinite(v) && std::abs(v) <= kCeiling); }
    soundgate::listener = nullptr;
    return true;
}
bool hands() {
    // A second one under the same hand: the first is gone 10 ms later, without a jump. Under the other hand both go on.
    Room r(48000, 480, 10 * kMs);
    r.desk.play(2, 0, {1, 1}, r.now, 0); r.run(50 * kMs);
    const size_t from = r.left.size();
    REQUIRE(r.left.back() == -.25f);
    r.desk.play(1, 0, {0, 1}, r.now, 0); r.run(40 * kMs);
    for (size_t k = from; k < r.left.size(); ++k) REQUIRE(std::abs(r.left[k] - r.left[k - 1]) < .002f);
    REQUIRE(r.left[from + 100] < -.1f && r.left[from + 490] == 0 && r.right.back() == .25f);
    r.desk.play(1, 1, {1, 0}, r.now, 0); r.run(20 * kMs);
    REQUIRE(r.left.back() == .25f && r.right.back() == .25f);
    // Asked for again before it has begun: once. And any number of them in any order never brings it down.
    Room q(48000, 480, 10 * kMs);
    q.desk.play(0, 0, {1, 1}, q.now, q.now + 50 * kMs); q.desk.play(0, 0, {.5f, .5f}, q.now, q.now + 50 * kMs); q.run(200 * kMs);
    REQUIRE(*std::max_element(q.left.begin(), q.left.end()) == .25f);
    std::mt19937 dice(3);
    for (int i = 0; i < 4000; ++i) {
        if (dice() % 3 == 0) q.desk.play(int(dice() % 4), int(dice() % 2), {1, 1}, q.now, dice() % 2 ? q.now + int64_t(dice() % 80) * kMs : 0);
        q.fetch();
        Desk::Heard h;
        if (dice() % 5 == 0) while (q.desk.last(h)) REQUIRE(h.serial);
    }
    for (float v : q.left) REQUIRE(std::isfinite(v) && std::abs(v) <= 1);
    q.run(400 * kMs);
    REQUIRE(q.desk.still());
    return true;
}
}  // namespace
int main() {
    if (!file() || !times() || !levels() || !limits() || !hands()) return 1;
    std::puts("click_sound OK");
    return 0;
}
