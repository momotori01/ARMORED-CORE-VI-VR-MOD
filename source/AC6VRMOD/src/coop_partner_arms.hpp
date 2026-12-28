#pragma once
// The arms of another pilot's AC, as that pilot moves them with the hands. docs/coop_game_link.md chapter 4.
//
//   Arms         what a packet carries: which arms are traced and their angles, as the pilot's own PC shows them. The
//                delay, the limits and the smoothing are done there (arm_trace.hpp) and are not done again here.
//   PartnerArms  writes them into the pose of that pilot's AC, with the code that moves the own arms (arms::Driver):
//                the same bones, the same soft hand-over from and to the game's animation.
//
// show() runs in the update of that AC, pose() where the game finishes its pose. Each AC has its own driver.
#include "ac6_arms.hpp"
#include <cmath>

namespace ac6::cooppartner {
struct Arms {
    static constexpr float kStep = 1e-4f;                       // radians
    std::array<int16_t, 8> angle{};                             // left, right
    uint32_t driven{};                                          // bit 0 left, bit 1 right
    bool operator==(const Arms&) const = default;
    [[nodiscard]] static Arms of(const arms::Order& o) noexcept {
        Arms a;
        for (unsigned i = 0; i < 2; ++i) {
            if (!(o.driven & (1u << i)) || !armtrace::detail::valid(o.arm[i])) continue;
            a.driven |= 1u << i;
            for (unsigned k = 0; k < 4; ++k) a.angle[4 * i + k] = int16_t(std::lround(o.arm[i][k] / kStep));
        }
        return a;
    }
    // Of the own AC right now: only what is fresh and meant for the AC that is there.
    [[nodiscard]] static Arms own(arms::Mailbox& box, int64_t now) noexcept {
        const auto o = box.take();
        const auto seen = box.look();
        return o.generation && o.generation == seen.generation && o.stamp > 0 && now - o.stamp < arms::kStale ? of(o) : Arms{};
    }
    // From another PC: only angles an AC's arm can have.
    [[nodiscard]] bool sane() const noexcept {
        if (driven > 3) return false;
        for (unsigned i = 0; i < 2; ++i) for (unsigned k = 0; k < 4; ++k) {
            const float v = angle[4 * i + k] * kStep;
            if ((driven & (1u << i)) ? v < arms::kLow[k] - .02f || v > arms::kHigh[k] + .02f : angle[4 * i + k] != 0) return false;
        }
        return true;
    }
    [[nodiscard]] arms::Angles side(unsigned i) const noexcept {
        arms::Angles a{};
        for (unsigned k = 0; k < 4; ++k) a[k] = std::clamp(angle[4 * i + k] * kStep, arms::kLow[k], arms::kHigh[k]);
        return a;
    }
    // Part of the way to a later pose. An arm that is only in one of them stays as it is here.
    [[nodiscard]] Arms towards(const Arms& later, float k) const noexcept {
        Arms a = *this;
        for (unsigned i = 0; i < 2; ++i) if (driven & later.driven & (1u << i))
            for (unsigned n = 4 * i; n < 4 * i + 4; ++n) a.angle[n] = int16_t(std::lround(angle[n] + (later.angle[n] - angle[n]) * k));
        return a;
    }
};

class PartnerArms {
public:
    void show(uintptr_t chr, const Arms& a, int64_t now) noexcept {
        box.put(arms::Order{box.look().generation, now, a.driven, {a.side(0), a.side(1)}});
        who.store(chr, std::memory_order_release);
    }
    // The AC is gone.
    void forget() noexcept { who.store(0, std::memory_order_release); }
    // The game finishes a pose: `models` and `holder` as in arms::Driver. False: it is not this AC's.
    template<class SyncLocal> bool pose(const mem::Memory& m, uintptr_t models, uintptr_t holder, int64_t now, SyncLocal sync) noexcept {
        const auto chr = who.load(std::memory_order_acquire);
        uintptr_t own{};
        if (!chr || !mem::get(m, chr + arms::off::Chr_PartModels, own) || own != models) return false;
        driver.updateOf(chr, m, models, holder, box, now, sync);
        return true;
    }
    [[nodiscard]] arms::Seen look() noexcept { return box.look(); }
    [[nodiscard]] const arms::Counters& counters() const noexcept { return driver.counters; }
private:
    arms::Mailbox box;
    arms::Driver driver;
    std::atomic<uintptr_t> who{};
};
}  // namespace ac6::cooppartner
