#pragma once
// The player's gamepad of an unattended run of the desktop cockpit behind the other windows. The launcher sets
// AC6VR_TEST_HEADSET only for --test-headset and removes it everywhere else, so nobody who plays ever has this.
//
// A program outside (build/tmp/ws-bodycam/tools/drive.py) writes the same record as for the test headset
// (tests/paced_runtime.cpp), under the same name; here its two hands are the two halves of a gamepad.
#include <windows.h>
#include <Xinput.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>

namespace ac6::testdrive {
struct Hand {
    uint32_t tracked{};
    float at[3]{}, turn[4]{}, stick[2]{}, trigger{}, force{};
    uint32_t buttons{};      // 1 A, 2 B, 4 stick, 8 trackpad; the left one also 16 D-pad down
};
struct Drive {
    uint32_t magic{}, size{};
    uint32_t serial{};       // the program: odd while it writes
    uint32_t flags{};        // 2 = close the game
    float head[7]{};
    Hand hand[2]{};
    uint32_t shot{}, frames{}, kind{}, shots{};
};
static_assert(sizeof(Drive) == 164);
inline constexpr uint32_t kMagic = 0x36434144;

[[nodiscard]] inline XINPUT_GAMEPAD pad(const Drive& d) noexcept {
    XINPUT_GAMEPAD p{};
    const auto axis = [](float v) { return v == v ? SHORT(std::clamp(v, -1.f, 1.f) * 32767.f) : SHORT(0); };
    const auto pull = [](float v) { return v == v ? BYTE(std::clamp(v, 0.f, 1.f) * 255.f) : BYTE(0); };
    const auto& l = d.hand[0];
    const auto& r = d.hand[1];
    p.sThumbLX = axis(l.stick[0]);
    p.sThumbLY = axis(l.stick[1]);
    p.sThumbRX = axis(r.stick[0]);
    p.sThumbRY = axis(r.stick[1]);
    p.bLeftTrigger = pull(l.trigger);
    p.bRightTrigger = pull(r.trigger);
    const auto set = [&](bool down, WORD bit) { if (down) p.wButtons |= bit; };
    set(r.buttons & 1, XINPUT_GAMEPAD_A);
    set(r.buttons & 2, XINPUT_GAMEPAD_B);
    set(l.buttons & 1, XINPUT_GAMEPAD_X);
    set(l.buttons & 2, XINPUT_GAMEPAD_Y);
    set(l.buttons & 4, XINPUT_GAMEPAD_LEFT_THUMB);
    set(r.buttons & 4, XINPUT_GAMEPAD_RIGHT_THUMB);
    set(l.buttons & 8, XINPUT_GAMEPAD_BACK);
    set(r.buttons & 8, XINPUT_GAMEPAD_START);
    set(l.buttons & 16, XINPUT_GAMEPAD_DPAD_DOWN);
    set(l.force > .5f, XINPUT_GAMEPAD_LEFT_SHOULDER);
    set(r.force > .5f, XINPUT_GAMEPAD_RIGHT_SHOULDER);
    return p;
}

// The same player with a keyboard and a mouse and no gamepad at all: AC6VR_TEST_KEYS=1 in such a run. The keys go into what the
// game reads from DirectInput (menu_keys.hpp), so the menus, the AC and the pages of this MOD get them the way a real one's go.
struct Keys {
    uint32_t magic{}, size{};
    uint32_t serial{};       // the program: odd while it writes
    uint32_t buttons{};      // of the mouse: 1 left, 2 right, 4 middle
    float turn[2]{};         // its way, counts a second: right, towards the player
    uint32_t reads[2]{};     // how often the game has read the keyboard and the mouse
    uint8_t down[256]{};     // by DirectInput code: not 0 = held
};
static_assert(sizeof(Keys) == 288);
class Typist {
public:
    explicit Typist(Keys* k) noexcept : shared(k) {}
    // What the game is about to get: 256 bytes of the keyboard, or 12 bytes of the mouse's ways and its buttons. On the game's threads.
    void give(DWORD bytes, void* data, uint64_t us) {
        std::lock_guard lock(guard);
        for (int i = 0; i < 8; ++i) {
            const auto before = *const_cast<volatile uint32_t*>(&shared->serial);
            std::atomic_thread_fence(std::memory_order_acquire);
            const Keys copy = *shared;
            std::atomic_thread_fence(std::memory_order_acquire);
            if ((before & 1) || before != *const_cast<volatile uint32_t*>(&shared->serial)) continue;
            last = copy;
            break;
        }
        auto* b = static_cast<BYTE*>(data);
        if (bytes == 256) {
            ++shared->reads[0];
            for (size_t i = 1; i < 256; ++i) if (last.down[i]) b[i] |= 0x80;
        } else if (bytes == 16 || bytes == 20) {
            ++shared->reads[1];
            const double s = read && us > read ? std::min(.1, double(us - read) * 1e-6) : 0;
            read = us;
            LONG way[2];
            std::memcpy(way, data, sizeof(way));
            for (int i = 0; i < 2; ++i) {
                rest[i] = last.turn[i] == last.turn[i] && last.turn[i] ? rest[i] + std::clamp(double(last.turn[i]), -20000., 20000.) * s : 0;
                const double whole = std::trunc(rest[i]);
                rest[i] -= whole;
                way[i] += LONG(whole);
            }
            std::memcpy(data, way, sizeof(way));
            for (int i = 0; i < 3; ++i) if (last.buttons >> i & 1) b[12 + i] |= 0x80;
        }
    }
    void give(DWORD bytes, void* data) {
        LARGE_INTEGER t{}, hz{};
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&hz);
        give(bytes, data, uint64_t(double(t.QuadPart) * 1e6 / double(hz.QuadPart)));
    }
private:
    Keys* shared;
    Keys last;
    std::mutex guard;
    double rest[2]{};
    uint64_t read{};
};
[[nodiscard]] inline Typist* typist() {
    static Typist* const only = []() -> Typist* {
        if (!GetEnvironmentVariableW(L"AC6VR_TEST_HEADSET", nullptr, 0) || !GetEnvironmentVariableW(L"AC6VR_TEST_KEYS", nullptr, 0)) return nullptr;
        const auto name = L"Local\\AC6VR.TestKeys." + std::to_wstring(GetCurrentProcessId());
        const HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Keys), name.c_str());
        auto* k = map ? static_cast<Keys*>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Keys))) : nullptr;
        if (!k) return nullptr;
        k->size = sizeof(Keys);
        k->magic = kMagic;
        static Typist it(k);
        return &it;
    }();
    return only;
}

// Once per presented frame. Nothing outside such a run.
[[nodiscard]] inline std::optional<XINPUT_GAMEPAD> read(HWND game, bool counts = true) {
    static Drive* const shared = [&]() -> Drive* {
        if (!GetEnvironmentVariableW(L"AC6VR_TEST_HEADSET", nullptr, 0)) return nullptr;
        const auto name = L"Local\\AC6VR.TestHeadset." + std::to_wstring(GetCurrentProcessId());
        const HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Drive), name.c_str());
        auto* d = map ? static_cast<Drive*>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Drive))) : nullptr;
        if (d) {
            d->size = sizeof(Drive);
            d->magic = kMagic;
        }
        return d;
    }();
    if (!shared) return {};
    static Drive last;
    for (int i = 0; i < 8; ++i) {
        const auto before = *const_cast<volatile uint32_t*>(&shared->serial);
        std::atomic_thread_fence(std::memory_order_acquire);
        const Drive copy = *shared;
        std::atomic_thread_fence(std::memory_order_acquire);
        if ((before & 1) || before != *const_cast<volatile uint32_t*>(&shared->serial)) continue;
        last = copy;
        break;
    }
    if (counts) ++shared->frames;
    static bool closed = false;
    if ((last.flags & 2) && !closed && game) closed = PostMessageW(game, WM_CLOSE, 0, 0);
    if (typist()) return {};  // nobody has a gamepad then
    return pad(last);
}

// In the test headset instead: a player there who has a gamepad and never switches a VR controller on. AC6VR_TEST_OWN_PAD=1 in
// such a run; the test runtime then has no controllers (tests/paced_runtime.cpp), counts its own frames and closes the game itself.
[[nodiscard]] inline std::optional<XINPUT_GAMEPAD> own() {
    static const bool wanted = GetEnvironmentVariableW(L"AC6VR_TEST_OWN_PAD", nullptr, 0) != 0;
    return wanted ? read(nullptr, false) : std::nullopt;
}
}  // namespace ac6::testdrive
