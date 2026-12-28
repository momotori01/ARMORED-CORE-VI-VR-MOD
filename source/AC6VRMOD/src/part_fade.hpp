#pragma once
// A part of the own AC that the pilot does not want to see (OWN HEAD, OWN ARMS with all weapons, OWN LEGS) leaves the picture
// behind a band of digital noise that runs over it once, and comes back the same way (docs/core_hide.md). This is the
// clock of it: what is wanted, what the game draws, and how far the band is. No graphics here; part_fade_pass.hpp draws.
//
// The game draws a part or it does not, there is nothing between. So the picture and the depth of both eyes are kept from
// just before the change, and the band goes from one to the other:
//   Rest   the game thread sees a wish (hide()) and asks for the pictures
//   Ask    the Present thread keeps both eyes of one pair (kept())
//   Kept   the game thread switches the parts at its next camera write and notes the time of that picture
//   Run    from that picture on the band runs, by the time the picture is shown: the same in both eyes
// From Kept on until then the picture is drawn at 0 already, so that a part which goes or comes a picture early or late
// does not flash: what is missing against the kept picture is filled from it.
// Without pictures (no depth, start-up, the AC is down) the parts change at once after kWait. Out of the seat they are all
// drawn and nothing runs. While the game stands still (pause(), a menu) nothing begins, and not before kClear after it: the game
// blurs a paused picture and takes 0.1 s to clear it, and a part kept in between stood blurred before a clear world for 0.2 s
// (mission 2030, 2026-12-24).
#include <atomic>
#include <cstdint>

namespace ac6::partfade {
enum Part : unsigned { Head = 1, Arms = 2, Legs = 4, Weapons = 8 };
inline constexpr float kSeconds = .36f;
inline constexpr uint64_t kWait = 250, kStuck = 1500, kClear = 200;   // ms
inline constexpr unsigned kLinger = 3;                   // camera writes
// The lid over the hole of a part goes when the band gets to the core, which is where it ends, and comes where it begins.
inline constexpr float kLid = .8f;

// For whoever plays a sound to it: `serial` is a new number with the first picture that shows the band.
struct Cue { unsigned serial{}, parts{}; bool leaving{}; float seconds{kSeconds}; };

class Fade {
public:
    // Game thread, once per camera write. want: what the pilot does not want to see; seat: this write is the seat in the own
    // core. Returns what is to be out of the game's picture from now on.
    [[nodiscard]] unsigned hide(unsigned want, bool seat, uint64_t now) noexcept {
        const auto s = state_.load(std::memory_order_acquire);
        if (!seat) {
            // Up to kLinger writes may miss the seat and the core stays hidden (CoreSwitch::linger): so does this.
            if (missed_ < kLinger) { ++missed_; return out_; }
            // Everything is drawn there anyway. What was going on is not worth an end.
            if (s != Rest) state_.store(Rest, std::memory_order_release);
            return put(want);
        }
        missed_ = 0;
        if (stood_.exchange(false, std::memory_order_relaxed) || still_.load(std::memory_order_relaxed)) stoodAt_ = now, stoodOnce_ = true;
        if (s == Rest) {
            const unsigned gone = out_ & ~want, away = want & ~out_;
            if (!(gone | away) || still_.load(std::memory_order_relaxed) || (stoodOnce_ && now - stoodAt_ < kClear)) return out_;
            leaving_.store(away != 0, std::memory_order_relaxed);      // both at once: what leaves goes first
            parts_.store(away ? away : gone, std::memory_order_relaxed);
            since_ = now;
            state_.store(Ask, std::memory_order_release);
            return out_;
        }
        if (s == Kept) {
            const unsigned p = parts_.load(std::memory_order_relaxed);
            switched_.store(0, std::memory_order_relaxed);
            fresh_ = true;
            since_ = now;
            put(leaving_.load(std::memory_order_relaxed) ? out_ | p : out_ & ~p);
            state_.store(Run, std::memory_order_release);
            return out_;
        }
        if (now - since_ > (s == Ask ? kWait : kStuck)) {
            auto was = s;
            if (state_.compare_exchange_strong(was, Rest, std::memory_order_acq_rel) && s == Ask) {
                const unsigned p = parts_.load(std::memory_order_relaxed);
                plain_.fetch_add(1, std::memory_order_relaxed);
                tell(p, leaving_.load(std::memory_order_relaxed));     // the sound belongs to the change, with a band or without
                return put(leaving_.load(std::memory_order_relaxed) ? out_ | p : out_ & ~p);
            }
        }
        return out_;
    }
    // Game thread, the same camera write: the time its picture is made for (XrTime).
    void at(int64_t time) noexcept {
        if (!fresh_ || !time) return;
        fresh_ = false;
        switched_.store(time, std::memory_order_release);
    }

    // Any thread: a menu is open or the game is paused.
    void pause(bool on) noexcept {
        still_.store(on, std::memory_order_relaxed);
        if (on) stood_.store(true, std::memory_order_relaxed);
    }

    // Present thread, for every eye that is drawn, the left one first. `written`: what at() got for this picture, `time`: when
    // it is shown. `eyes`: 1 where one eye is all. lids: the parts whose lids are to be seen in it.
    struct Step { bool keep{}, draw{}, leaving{}; unsigned parts{}, lids{15}; float progress{}; };
    [[nodiscard]] Step eye(unsigned index, int64_t written, int64_t time, unsigned eyes = 3) noexcept {
        if (index == 0) {
            pair_ = written;
            taken_ = 0;
            eyes_ = eyes;
            return left_ = begin(written, time);
        }
        // The other eye of the same picture sees the same, whatever the game thread has done meanwhile.
        if (index > 1 || written != pair_) return {};
        Step out = left_;
        out.keep = out.keep && taken_ == 1;
        return out;
    }
    // Present thread: the picture and depth of this eye are in our textures.
    void kept(unsigned index) noexcept {
        taken_ |= 1u << index;
        if ((taken_ & eyes_) != eyes_) return;
        auto was = Ask;
        state_.compare_exchange_strong(was, Kept, std::memory_order_acq_rel);
    }
    [[nodiscard]] Cue cue() const noexcept {
        const unsigned c = cue_.load(std::memory_order_acquire);
        return {c >> 5, c & 15u, (c & 16u) != 0, kSeconds};
    }
    [[nodiscard]] bool busy() const noexcept { return state_.load(std::memory_order_relaxed) != Rest; }
    [[nodiscard]] unsigned plain() const noexcept { return plain_.load(std::memory_order_relaxed); }   // changes without a band

private:
    enum State : unsigned { Rest, Ask, Kept, Run };
    [[nodiscard]] Step begin(int64_t written, int64_t time) noexcept {
        Step out;
        const auto s = state_.load(std::memory_order_acquire);
        const unsigned here = ~shown_.load(std::memory_order_relaxed) & 15u;
        out.lids = here;
        out.keep = s == Ask;
        if (s != Kept && s != Run) return out;
        const auto from = switched_.load(std::memory_order_acquire);
        const unsigned parts = parts_.load(std::memory_order_relaxed);
        const bool leaving = leaving_.load(std::memory_order_relaxed);
        float p = 0;                                                    // until the change is in the picture
        if (s == Run && from && written >= from) {
            if (told_ != from) { told_ = from; begun_ = time; tell(parts, leaving); }
            if (time > begun_) p = float(time - begun_) * 1e-9f / kSeconds;
            if (p >= 1) {
                auto was = Run;
                state_.compare_exchange_strong(was, Rest, std::memory_order_acq_rel);
                return out;
            }
        }
        out.draw = true;
        out.leaving = leaving;
        out.parts = parts;
        out.progress = p;
        out.lids = (here & ~parts) | ((leaving ? p < kLid : p > 1 - kLid) ? parts : 0);
        return out;
    }
    unsigned put(unsigned out) noexcept { out_ = out; shown_.store(out, std::memory_order_relaxed); return out; }
    void tell(unsigned parts, bool leaving) noexcept {
        const unsigned serial = (cue_.load(std::memory_order_relaxed) >> 5) + 1;
        cue_.store(serial << 5 | (leaving ? 16u : 0u) | (parts & 15u), std::memory_order_release);
    }
    std::atomic<State> state_{Rest};
    std::atomic<unsigned> parts_{}, shown_{}, cue_{}, plain_{};
    std::atomic<bool> leaving_{}, still_{}, stood_{};
    std::atomic<int64_t> switched_{};
    // game thread
    unsigned out_{}, missed_{kLinger};
    uint64_t since_{}, stoodAt_{};       // stoodAt_: the last write that found the game standing still, or the first after it
    bool fresh_{}, stoodOnce_{};
    // Present thread
    Step left_;
    unsigned taken_{}, eyes_{3};
    int64_t pair_{}, told_{}, begun_{};
};
inline Fade& fade() noexcept { static Fade f; return f; }
}  // namespace ac6::partfade
