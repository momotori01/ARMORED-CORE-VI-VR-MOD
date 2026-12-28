// A light hit on the player's AC (src/flinch.hpp), read from a made-up AC. No game.
#include "flinch.hpp"
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

using namespace ac6;
#define CHECK(...) do{if(!(__VA_ARGS__)){std::printf("flinch line %d: %s\n",__LINE__,#__VA_ARGS__);return 1;}}while(false)

namespace {
struct Fake final : mem::Memory {
    mutable std::map<uintptr_t, std::vector<uint8_t>> blocks;
    mutable unsigned writes{};
    uint8_t* at(uintptr_t a, size_t n) const {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return nullptr;
        --it;
        return a + n <= it->first + it->second.size() ? it->second.data() + (a - it->first) : nullptr;
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        const auto p = at(a, n);
        if (p) std::memcpy(out, p, n);
        return p;
    }
    bool write(uintptr_t, const void*, size_t) const noexcept override { ++writes; return false; }
    uintptr_t base() const noexcept override { return mem::kPreferredBase; }
    template<class T> void set(uintptr_t a, T v) { if (const auto p = at(a, sizeof v)) std::memcpy(p, &v, sizeof v); }
};
constexpr uintptr_t Chr = 0x7FF400000000, Ctrl = Chr + 0x20000, Anim = Chr + 0x30000;
constexpr uintptr_t Asked = Anim + 15*0xB0;      // the numbers as they are in the game, not as the header has them
constexpr XrTime frame = 11111111;
}

int main() {
    static_assert(flinch::isOne(5400) && flinch::isOne(5421) && flinch::isOne(105402) && !flinch::isOne(5399) && !flinch::isOne(5500) && !flinch::isOne(105300) &&
                  !flinch::isOne(-1) && !flinch::isOne(0) && !flinch::isOne(205400));
    Fake f;
    CHECK(!flinch::read(f, 0) && !flinch::read(f, Chr));
    f.blocks[Chr] = std::vector<uint8_t>(0x1000);
    f.set(Chr + mem::off::Chr_ChrCtrl, Ctrl);
    f.blocks[Ctrl] = std::vector<uint8_t>(0x800);
    f.set(Ctrl + action::off::Ctrl_Anim, Anim);
    CHECK(!flinch::read(f, Chr));
    f.blocks[Anim] = std::vector<uint8_t>(0x1700);
    const auto ask = [&](int motion, int count) { f.set(Asked, int32_t(motion)); f.set(Asked + 0xA4, int32_t(count)); };
    ask(5401, 7);
    CHECK(flinch::read(f, Chr) == flinch::Asked{5401, 7});

    flinch::Watch w;
    XrTime t = 1000;
    const auto go = [&](int frames, uint64_t source = 3) { int on = 0; for (int i = 0; i < frames; ++i) on += w.apply(t += frame, flinch::read(f, Chr), source); return on; };
    CHECK(go(200) == 0);                                          // it stood there when we came: long over
    ask(5401, 8);
    CHECK(go(30) == 30 && go(200) >= 41 && go(100) == 0);         // the same motion once more; .8 s of it
    ask(5402, 8);
    CHECK(go(20) == 20);
    ask(5402, 9);
    CHECK(go(71) == 71 && go(10) <= 1 && go(50) == 0);            // hit in it: from there on
    ask(105400, 10);
    CHECK(go(5) == 5);
    ask(0, 11);
    CHECK(go(100) >= 60 && go(50) == 0);                          // something else asked for on that layer: this one still runs out
    ask(20100, 12);
    CHECK(go(90) == 0);
    // Another AC, a pause, an AC that cannot be read for a moment.
    ask(5400, 13);
    CHECK(go(5) == 5 && go(90, 4) == 0);
    ask(5400, 14);
    CHECK(go(5, 4) == 5);
    t += 700000000;
    CHECK(go(5, 4) == 0);
    ask(5400, 15);
    t += 700000000;
    CHECK(go(5, 4) == 0);                                         // it may have come at any time in the pause
    f.set(Ctrl + action::off::Ctrl_Anim, uintptr_t{});
    CHECK(go(3, 4) == 0);
    f.set(Ctrl + action::off::Ctrl_Anim, Anim);
    ask(5410, 16);
    CHECK(go(3, 4) == 3);
    w.reset();
    CHECK(go(3, 4) == 0 && f.writes == 0);
    std::printf("flinch ok\n");
}
