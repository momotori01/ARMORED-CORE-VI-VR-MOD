// CPU only. The weapon hold of ARM TRACE: its decisions, and the exchanged slot in an image of our own.
#include "weapon_hold.hpp"
#include <cstdio>
#include <stdexcept>
#include <string>

using namespace ac6;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

namespace {
// Address space of the size of the game's image; only the two places that count are there.
struct Image final : mem::Memory {
    unsigned char* at = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x4000000, MEM_RESERVE, PAGE_NOACCESS));
    Image() {
        REQUIRE(at);
        REQUIRE(VirtualAlloc(at + weaponhold::rva::Ask.rva, 64, MEM_COMMIT, PAGE_READWRITE));
        REQUIRE(VirtualAlloc(slot(), 8, MEM_COMMIT, PAGE_READWRITE));
        std::memcpy(at + weaponhold::rva::Ask.rva, weaponhold::rva::Ask.bytes.data(), weaponhold::rva::Ask.size);
        set(base() + weaponhold::rva::Pressed);
    }
    ~Image() { VirtualFree(at, 0, MEM_RELEASE); }
    uintptr_t* slot() const { return reinterpret_cast<uintptr_t*>(at + weaponhold::rva::PadVtable + weaponhold::kSlot); }
    void set(uintptr_t v) {
        DWORD old{};
        REQUIRE(VirtualProtect(slot(), 8, PAGE_READWRITE, &old));
        *slot() = v;
        REQUIRE(VirtualProtect(slot(), 8, PAGE_READONLY, &old));
    }
    DWORD protection() const {
        MEMORY_BASIC_INFORMATION info{};
        REQUIRE(VirtualQuery(slot(), &info, sizeof(info)));
        return info.Protect;
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        MEMORY_BASIC_INFORMATION info{};
        if (!VirtualQuery(reinterpret_cast<void*>(a), &info, sizeof(info)) || info.State != MEM_COMMIT) return false;
        std::memcpy(out, reinterpret_cast<void*>(a), n);
        return true;
    }
    bool write(uintptr_t, const void*, size_t) const noexcept override { return false; }
    uintptr_t base() const noexcept override { return reinterpret_cast<uintptr_t>(at); }
};

bool held[100]{};
int kinds[3]{};
bool __fastcall game(void* pad, int32_t action, uint8_t* kind) {
    REQUIRE(pad == held);
    if (kind) ++kinds[*kind];
    return held[action];
}

void decisions() {
    weaponhold::State s;
    uint64_t now = 1000;
    const auto ask = [&](int action, bool pressed, bool level = true) { return weaponhold::answer(s, action, level, pressed, now); };
    // Off: every answer is the game's own.
    for (const int a : weaponhold::kActions) REQUIRE(ask(a, true) && !ask(a, false));
    REQUIRE(s.stopped == 0 && s.questions == 8);
    // On: the four weapons, and nothing else.
    s.wanted = now;
    for (int a = 0; a < 100; ++a) REQUIRE(ask(a, true) == (weaponhold::weapon(a) < 0));
    REQUIRE(s.stopped == 4);
    for (const int a : weaponhold::kActions) REQUIRE(!ask(a, true, false));
    // Off again with one trigger still pulled: that one waits for its release, the others are free at once.
    s.wanted = 0;
    REQUIRE(!ask(14, true) && !ask(14, true));
    REQUIRE(!ask(14, false, false) && !ask(14, true));  // "just pressed: no" is not a release
    REQUIRE(!ask(14, false) && ask(14, true) && ask(14, true, false));
    REQUIRE(!ask(16, false) && ask(16, true));
    REQUIRE(!ask(76, true));  // was held down through the whole hold
    // An add-on that stopped calling want() does not keep the weapons.
    s.wanted = now;
    now += weaponhold::kWantMs - 1;
    REQUIRE(!ask(77, true));
    ++now;
    REQUIRE(!ask(77, false) && ask(77, true));
}
// No power in the cabin: no weapon, and neither half of the core expansion.
void quiet() {
    weaponhold::State s;
    uint64_t now = 1000;
    const auto ask = [&](int action, bool pressed, bool level = true) { return weaponhold::answer(s, action, level, pressed, now); };
    s.quiet = now;
    for (int a = 0; a < 100; ++a) REQUIRE(ask(a, true) == (weaponhold::attack(a) < 0));
    REQUIRE(s.stopped == 6 && s.questions == 4);        // working() still means the weapons
    for (int n = 0; n < 5000; ++n) {                    // hammered for as long as nobody starts it
        s.quiet = now += 11;
        for (const int a : weaponhold::kAttack) REQUIRE(!ask(a, n % 2 != 0) && !ask(a, true, false));
    }
    // It starts, all six held down: each one waits for its release.
    for (const int a : weaponhold::kAttack) REQUIRE(!ask(a, true));
    s.quiet = 0;
    for (const int a : weaponhold::kAttack) REQUIRE(!ask(a, true) && !ask(a, false) && ask(a, true));
    // The trace of an arm goes on beside it, and does not take the assault boost.
    s.wanted = now;
    REQUIRE(!ask(14, true) && ask(80, true) && ask(83, true));
    s.quiet = now;
    REQUIRE(!ask(80, true));
    s.quiet = 0;
    REQUIRE(!ask(80, false) && ask(80, true) && !ask(14, false) && !ask(14, true));
    // The add-on has stopped in the dark: half a second, then the AC is the player's.
    s.wanted = 0;
    s.quiet = now;
    now += weaponhold::kWantMs - 1;
    REQUIRE(!ask(14, true));
    ++now;
    REQUIRE(!ask(14, false) && ask(14, true));
}

void slot() {
    using weaponhold::Install;
    Image image;
    auto& s = weaponhold::state();
    // Another build, or somebody else in the slot: hands off.
    image.at[weaponhold::rva::Ask.rva] ^= 1;
    REQUIRE(weaponhold::install(image) == Install::unsupported);
    image.at[weaponhold::rva::Ask.rva] ^= 1;
    image.set(image.base() + 0x1234);
    REQUIRE(weaponhold::install(image) == Install::unsupported && *image.slot() == image.base() + 0x1234);
    image.set(image.base() + weaponhold::rva::Pressed);
    REQUIRE(!weaponhold::working());

    REQUIRE(weaponhold::install(image) == Install::ok);
    REQUIRE(weaponhold::install(image) == Install::already);
    REQUIRE(image.protection() == PAGE_READONLY);
    REQUIRE(s.original.load() == reinterpret_cast<weaponhold::Ask>(image.base() + weaponhold::rva::Pressed));
    s.original = &game;  // there is no code in the image
    const auto ask = [&](int action, uint8_t kind = 0) { return reinterpret_cast<weaponhold::Ask>(*image.slot())(held, action, &kind); };
    held[14] = held[15] = held[77] = true;
    REQUIRE(ask(14) && ask(15) && ask(77) && !ask(16) && weaponhold::working());
    weaponhold::want(true);
    REQUIRE(!ask(14) && ask(15) && !ask(77) && !ask(14, 1) && !ask(14, 2));
    REQUIRE(kinds[0] == 7 && kinds[1] == 1 && kinds[2] == 1);  // the game is asked every time
    weaponhold::want(false);
    REQUIRE(!ask(14));
    held[14] = false;
    REQUIRE(!ask(14));
    held[14] = true;
    REQUIRE(ask(14));
    // Somebody has put the game's own function back: ours goes in again, once. Another one's stays.
    REQUIRE(!weaponhold::tend(image));
    weaponhold::quiet(true);
    REQUIRE(!ask(14));
    const auto ours = *image.slot();
    image.set(image.base() + weaponhold::rva::Pressed);
    REQUIRE(weaponhold::tend(image) && *image.slot() == ours && image.protection() == PAGE_READONLY && !ask(14));
    REQUIRE(!weaponhold::tend(image));
    image.set(image.base() + 0x4321);
    REQUIRE(!weaponhold::tend(image) && *image.slot() == image.base() + 0x4321);
    image.set(ours);
    weaponhold::quiet(false);
    REQUIRE(!ask(14));
    held[14] = false;
    REQUIRE(!ask(14));
    held[14] = true;
    REQUIRE(ask(14));

    s.original = reinterpret_cast<weaponhold::Ask>(image.base() + weaponhold::rva::Pressed);
    weaponhold::uninstall();
    REQUIRE(*image.slot() == image.base() + weaponhold::rva::Pressed && image.protection() == PAGE_READONLY);
    REQUIRE(!weaponhold::tend(image) && *image.slot() == image.base() + weaponhold::rva::Pressed);     // taken out for good
}
}  // namespace

int main() {
    try {
        decisions();
        quiet();
        slot();
        std::puts("weapon hold ok");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAILED %s\n", e.what());
        return 1;
    }
}
