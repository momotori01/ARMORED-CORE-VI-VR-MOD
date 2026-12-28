// src/lens_effects.hpp: what is written after the game's own copy, run on the game's own code for that copy.
#include "lens_effects.hpp"
#include <array>
#include <cstdio>
#include <limits>
using namespace ac6;
static int failed;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); ++failed; } } while (0)

struct Step {
    std::array<unsigned char, 0x800> b{};
    float f(size_t at) const { float v; std::memcpy(&v, b.data() + at, 4); return v; }
};
struct Settings { float v[20]{}; void word(size_t at, uint32_t n) { std::memcpy(&v[at / 4], &n, 4); } };

int main() {
    using namespace lenseffects;
    auto code = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    CHECK(code != nullptr);
    if (!code) return 1;
    std::memcpy(code, kBytes, sizeof kBytes);
    DWORD was{};
    CHECK(VirtualProtect(code, 4096, PAGE_EXECUTE_READ, &was));
    const auto copy = reinterpret_cast<void (*)(unsigned char*, const Settings*)>(code);

    Settings s;
    for (int i = 0; i < 20; ++i) s.v[i] = float(i + 1);
    s.word(0x34, 1);
    Step game;
    copy(game.b.data(), &s);
    CHECK(game.b[kApart] == 1 && game.f(kNear) == 15 && game.f(kFar) == 16 && game.f(kCorners) == 17);

    // Off, never asked, asked too long ago: byte for byte the game's.
    Step t = game;
    CHECK(!leave(t.b.data(), off, 5000, 4990) && !leave(t.b.data(), all, 5000, 0) && !leave(t.b.data(), all, 5000, 4000) &&
          !leave(nullptr, all, 5000, 4990) && t.b == game.b && !told.load());
    // From the seat: the two switches only, everything else stays.
    CHECK(leave(t.b.data(), all, 5000, 4990));
    CHECK(t.b[kApart] == 0 && t.f(kCorners) == 0);
    unsigned changed = 0;
    for (size_t i = 0; i < t.b.size(); ++i) if (t.b[i] != game.b[i] && i != kApart && (i < kCorners || i >= kCorners + 4)) ++changed;
    CHECK(changed == 0);
    CHECK(told.load() == 2 && seen.nearest == 15 && seen.farthest == 16 && seen.corners == 17);
    // The game's next copy gives everything back by itself.
    copy(t.b.data(), &s);
    CHECK(t.b == game.b);
    CHECK(leave(t.b.data(), colours, 5000, 4990) && t.b[kApart] == 0 && t.f(kCorners) == 17);
    // In turns: three seconds out, three seconds as the game has it.
    copy(t.b.data(), &s);
    CHECK(!leave(t.b.data(), turns, 3000, 2990) && t.b == game.b && leave(t.b.data(), turns, 6000, 5990));

    // The blur alone leaves this step to the game.
    copy(t.b.data(), &s);
    CHECK(!leave(t.b.data(), blur, 5000, 4990) && t.b == game.b);

    // The blur step, on the game's own code for it.
    const auto entry = code + 1024;
    CHECK(VirtualProtect(code, 4096, PAGE_READWRITE, &was));
    std::memcpy(entry, kBlurBytes, sizeof kBlurBytes);
    CHECK(VirtualProtect(code, 4096, PAGE_EXECUTE_READ, &was));
    const auto give = reinterpret_cast<void (*)(unsigned char*, const float*, const float*, const float*)>(entry);
    struct alignas(16) Four { float v[4]; };
    const Four x{{1, 2, .5f, 4}}, y{{5, 6, 7, 8}}, z{{9, 10, 11, 12}};
    const auto bytes = [](Four& f) { return reinterpret_cast<unsigned char*>(f.v); };
    Step drawn, quiet;
    give(drawn.b.data(), x.v, y.v, z.v);
    CHECK(drawn.f(0xe0) == 1 && drawn.f(0xe8) == .5f && drawn.f(0xf0) == 5 && drawn.f(0x10c) == 12);
    Four q = x;
    CHECK(!still(bytes(q), off, 5000, 4990) && !still(bytes(q), colours, 5000, 4990) && !still(bytes(q), all, 5000, 0) &&
          !still(bytes(q), all, 5000, 4000) && !still(bytes(q), turns, 3000, 2990) && !still(nullptr, all, 5000, 4990) &&
          !std::memcmp(&q, &x, sizeof q) && blurred.load() == 0);
    CHECK(still(bytes(q), all, 5000, 4990) && blurred.load() == .5f);
    give(quiet.b.data(), q.v, y.v, z.v);
    CHECK(quiet.f(0xe8) == 0);
    std::memcpy(quiet.b.data() + 0xe8, &x.v[2], 4);
    CHECK(quiet.b == drawn.b);                             // the strength and nothing else
    CHECK(!still(bytes(q), all, 5000, 4990));              // no blur, nothing to do
    q.v[2] = .75f;
    CHECK(still(bytes(q), blur, 5000, 4990) && q.v[2] == 0 && blurred.load() == .5f);
    q.v[2] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!still(bytes(q), all, 5000, 4990));

    CHECK(level(nullptr) == off && level(L"") == off && level(L"0") == off && level(L"1") == all && level(L"1a") == turns &&
          level(L"2") == colours && level(L"3") == blur && level(L"4") == off && level(L"3a") == off);

    // Nothing said: the blur alone. 0 is still nothing at all, and too long a word as well.
    CHECK(given(L"", 0) == blur && given(L"0", 1) == off && given(L"1", 1) == all && given(L"1a", 2) == turns && given(L"3", 1) == blur && given(L"", 7) == off);
    // The headset only: on the monitor the game keeps its blur, at the seat as well.
    q = x;
    seat(5000, false);
    CHECK(!still(bytes(q), kFirst, 5000, asked.load()) && !std::memcmp(&q, &x, sizeof q));
    seat(5000, true);
    CHECK(still(bytes(q), kFirst, 5000, asked.load()) && q.v[2] == 0 && q.v[0] == 1 && q.v[1] == 2 && q.v[3] == 4);
    // Colours and corners stay the game's with it.
    copy(t.b.data(), &s);
    CHECK(!leave(t.b.data(), kFirst, 5000, asked.load()) && t.b == game.b);
    // The key: the game's blur, and none again.
    q = x;
    CHECK(!next() && !still(bytes(q), kFirst, 5000, asked.load()) && !std::memcmp(&q, &x, sizeof q));
    CHECK(next() && still(bytes(q), kFirst, 5000, asked.load()) && q.v[2] == 0);
    // By itself in a test run; without the word the key's last state stays.
    swing(false, 3000); CHECK(!games.load());
    q = x;
    swing(true, 3000); CHECK(!still(bytes(q), kFirst, 5000, asked.load()) && !std::memcmp(&q, &x, sizeof q));
    swing(true, 6000); CHECK(still(bytes(q), kFirst, 5000, asked.load()) && q.v[2] == 0);
    CHECK(!swings());
    if (!failed) std::puts("lens_effects ok");
    return failed;
}
