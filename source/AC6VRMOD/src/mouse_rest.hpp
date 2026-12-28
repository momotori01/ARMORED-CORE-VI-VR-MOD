#pragma once
// In the headset, the mouse on the desk does not turn the AC.
//
// The user's session of 12-24: with the SteamVR dashboard open, to write a note on the desktop, the pointer that is moved
// there moved the aim as well, at up to 3288 degrees a second and to the ends of its way, and every click used a weapon.
// 43 times in 36 minutes; each time the pilot came back to a view that was somewhere else.
//
//   The headset shows something else over the game (its session has no focus): the game gets nothing of the mouse, neither
//   ways nor buttons.
//   It has the focus and the pilot flies with the hands or a gamepad: no ways. A mouse that is knocked against does nothing.
//   The pilot flies with keyboard and mouse: everything, as always. What was used last decides.
// In menus, in the game's own view and in the cockpit on the monitor the mouse is left alone. menu_keys.hpp does it, where the
// game reads the mouse; this is the rule, once per Present.
#include <atomic>
#include <cstdint>

namespace ac6::mouserest {
enum class Keep : uint8_t { nothing, ways, all };   // what is kept from the game

class Rule {
public:
    struct In {
        uint64_t now{};      // milliseconds
        bool cabin{};        // the cockpit in the headset, in a mission, and no menu or page is up
        bool focus{};        // the headset shows the game and nothing over it
        bool hands{};        // the hands or a gamepad do something now
        bool held{};         // a lever is in a hand
        bool keys{};         // a key that the game knows is down
        uint32_t counts{};   // the mouse's way since the last call
    };
    // Mouse in earnest: it moves in this many of the last slots, and this far in all of them. A nudge is one push of a moment.
    static constexpr unsigned kSlots = 12, kMoving = 8;
    static constexpr uint64_t kSlot = 50, kQuiet = 1500;     // ms; the hands have done nothing for so long
    static constexpr uint32_t kFar = 400;

    Keep step(const In& in) noexcept {
        if (in.now / kSlot != slot) {
            const auto gone = in.now / kSlot - slot;
            slot = in.now / kSlot;
            for (uint64_t i = 0; i < (gone < kSlots ? gone : kSlots); ++i) way[(slot - i) % kSlots] = 0;
        }
        if (!in.cabin) { forget(); return Keep::nothing; }
        // Whatever is written or clicked in the dashboard says nothing about how the AC is flown.
        if (!in.focus) { forget(); return Keep::all; }
        way[slot % kSlots] += in.counts;
        if (in.held) forget();              // a mouse that is pushed while a lever is in a hand is not in the other
        if (in.hands || (in.held && flown == Flown::unknown)) {
            flown = Flown::hands;
            at = in.now;
            forget();
        } else if (in.keys) {
            flown = Flown::keys;
        } else if (flown == Flown::hands && in.now - at >= kQuiet && earnest()) {
            flown = Flown::keys;
        }
        return flown == Flown::hands ? Keep::ways : Keep::nothing;
    }

private:
    enum class Flown : uint8_t { unknown, hands, keys };
    void forget() noexcept { for (auto& w : way) w = 0; }
    [[nodiscard]] bool earnest() const noexcept {
        unsigned moving = 0;
        uint32_t whole = 0;
        for (const auto w : way) { moving += w != 0; whole += w; }
        return moving >= kMoving && whole >= kFar;
    }
    uint32_t way[kSlots]{};
    uint64_t slot{}, at{};
    Flown flown{Flown::unknown};
};

// Between Present and the thread the game reads its mouse on. Said again at every Present: when that stops, the game has its mouse.
struct Said {
    std::atomic<uint64_t> at{};
    std::atomic<Keep> keep{Keep::nothing};
    std::atomic<uint32_t> counts{};
};
inline Said& said() noexcept { static Said s; return s; }
inline void say(Keep k, uint64_t now) noexcept {
    said().keep.store(k, std::memory_order_relaxed);
    said().at.store(now, std::memory_order_release);
}
// What the game has just read: the ways (x, y) and the wheel, then the buttons, `bytes` in all. Left at rest as far as it has to be.
inline void pass(int32_t* data, unsigned bytes, uint64_t now) noexcept {
    auto& s = said();
    const auto size = [](int32_t v) { return v == INT32_MIN ? uint32_t(INT32_MAX) : uint32_t(v < 0 ? -v : v); };
    const auto x = size(data[0]), y = size(data[1]);
    s.counts.fetch_add((x < 100000 ? x : 100000) + (y < 100000 ? y : 100000), std::memory_order_relaxed);
    const auto at = s.at.load(std::memory_order_acquire);
    const auto keep = at && now < at + 1000 ? s.keep.load(std::memory_order_relaxed) : Keep::nothing;
    if (keep == Keep::ways) data[0] = data[1] = 0;
    if (keep == Keep::all) for (unsigned i = 0; i < bytes; ++i) reinterpret_cast<unsigned char*>(data)[i] = 0;
}
}  // namespace ac6::mouserest
