#pragma once
// The game's slow motion when a named enemy or an AC goes down (BACKLOG 42; docs/body_camera.md, "撃破のスロー"). AC6 1.09.0.0.
//
// Two ways, both slow the whole game's clock. A mission script asks for it: 0.2 of the speed for 0.5 s, then 0.3, 0.5 and
// 0.8, about a second in all (Watch). Or the animation of the one that goes down does, anew in every frame, from 0.08 on
// and for seconds (Motion). Head and hands run on the headset's clock and the eyes are on the torso, whatever the game's
// own camera does meanwhile: alone nothing is to be done in the cockpit. With friends in the mission one game must not run
// slower than the others: there it is ended as soon as it is seen.
#include "ac6_mem.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace ac6::slow {

namespace rva {
    constexpr uint32_t Clock       = 0x4F30F38;  // CSFlipperImp* (static)
    constexpr uint32_t ClockVtable = 0x3B773D0;
}
namespace off {
    constexpr uint32_t Factor = 0x274;  // float, 1 = normal. The game sets it back when the time is over
    constexpr uint32_t Left   = 0x27C;  // float, seconds left, in real time. 0 without a request
    constexpr uint32_t Asked  = 0x288;  // float, for one frame only: back at 1 once the clock has gone on (exe+0x175F110)
}
struct Clock {
    uintptr_t at{};
    float factor{1}, left{};
    [[nodiscard]] bool slow() const noexcept { return factor < 1 && left > 0; }
};
// Empty when it cannot be read or does not look like the clock.
[[nodiscard]] inline std::optional<Clock> clock(const mem::Memory& m) noexcept {
    Clock c;
    uintptr_t vtable{};
    c.at = mem::ptr(m, m.base() + rva::Clock);
    if (!c.at || !mem::get(m, c.at, vtable) || vtable != m.base() + rva::ClockVtable ||
        !mem::get(m, c.at + off::Factor, c.factor) || !mem::get(m, c.at + off::Left, c.left) ||
        !(c.factor > 0 && c.factor <= 4) || !(std::abs(c.left) <= 60)) return {};
    return c;
}

enum class Event : uint8_t { none, began, over, ended };  // ended: by the class that says so

// Once per presented frame.
class Watch {
    bool shared{}, was{};
public:
    using Event = slow::Event;
    struct Step { Event event{Event::none}; Clock clock; };
    [[nodiscard]] bool together() const noexcept { return shared; }
    // `friends`: somebody else is in this mission now. A link that drops for a moment changes nothing: it counts from
    // the first time until the garage.
    Step step(const mem::Memory& m, bool friends, bool garage) noexcept {
        if (friends) shared = true;
        else if (garage) shared = false;
        Step s;
        const auto c = clock(m);
        if (!c) {
            was = false;
            return s;
        }
        s.clock = *c;
        if (c->slow() && shared) {
            constexpr float none = 0, normal = 1;
            // The time first: with it at 0 the game itself puts the factor back, should the second write fail.
            const bool stopped = m.write(c->at + off::Left, &none, sizeof none);
            const bool even = m.write(c->at + off::Factor, &normal, sizeof normal);
            if (stopped || even) s.event = Event::ended;
            was = false;
            return s;
        }
        if (c->slow() != was) s.event = was ? Event::over : Event::began;
        was = c->slow();
        return s;
    }
};

inline std::atomic<bool> shared{};  // Watch::together(), for the camera hook

// What an animation asks for. On the game's thread, at the camera write: the characters have asked by then (exe+0x753AF6),
// and the clock takes it when the next frame begins (exe+0x167CBAC).
class Motion {
    float low{1};
    uint64_t last{};
    bool on{};
public:
    static constexpr uint32_t kQuiet = 200;  // ms without a word: over
    struct Step { Event event{Event::none}; float factor{1}; };  // over: the lowest there was
    Step step(const mem::Memory& m, uint64_t ms, bool friends) noexcept {
        const auto at = mem::ptr(m, m.base() + rva::Clock);
        uintptr_t vtable{};
        float asked{1};
        if (!at || !mem::get(m, at, vtable) || vtable != m.base() + rva::ClockVtable || !mem::get(m, at + off::Asked, asked) ||
            !(asked >= 0 && asked < 1)) {
            if (!on || ms - last < kQuiet) return {};
            on = false;
            return {Event::over, std::exchange(low, 1.f)};
        }
        constexpr float normal = 1;
        const bool ended = friends && m.write(at + off::Asked, &normal, sizeof normal);
        const bool first = !on;
        on = true;
        last = ms;
        low = std::min(low, asked);
        return first ? Step{ended ? Event::ended : Event::began, asked} : Step{};
    }
};

}  // namespace ac6::slow
