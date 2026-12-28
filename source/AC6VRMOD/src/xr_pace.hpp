#pragma once
// Finished pairs reach the headset on a thread of their own.
//
// The loop of xr.cpp until 41p was: xrWaitFrame, the game's CPU frame, both eyes, xrEndFrame, all on
// the game's present thread. A pair then has one refresh and 3 ms until the compositor wants it. The
// game needs about that long (CPU 9 ms, then the right eye and the copies on the GPU), so whether a pair
// was on time was decided by fractions of a millisecond: every miss shows the previous picture a second
// time, which is seen as a flicker of both eyes while the head turns (docs/validation.md, 2026-12-21:
// 34 % of the refreshes of the second session).
//
// Here, as in ERVR's AsyncSubmit (stereo.cpp), a second thread runs xrWaitFrame, xrBeginFrame and
// xrEndFrame at the headset's pace and submits the newest pair the GPU has finished. The game's thread
// writes straight into the swapchain images; their release is held back until the game queue's fence has
// passed them, so the runtime never waits for the game's queue. The session gets a queue of its own.
// New against ERVR: Clock starts each pair as late as its usual duration allows, with `guard` and `margin` to
// spare. A light scene gets a younger pose than from the direct loop, a heavy one begins its pairs before the
// previous one is shown.
//
//   Clock      pure arithmetic, tests/xr_pace.cpp
//   FramePump  Display's side: ready, waitFrame, retire, submit. Everything else in xr.cpp is unchanged:
//              the time given out by waitFrame is the identity of the pair, as before.
//
// The headset check of 42p with the direct loop (2026-12-25, SteamVR, 75 Hz): a frame over 13.3 ms waits for the next refresh, and the
// frames after it stay at half rate for a while: 40 pictures a second in those tenths, and 9 of 10 times in the next one too. SteamVR then
// tells a period of 26.7 ms. A thread that always comes back in time gives it no reason to, and the game must not follow that period.
//
// Both loops can use one connection, one at a time: lead(). A recorded check can change over (Insert), to compare them in the headset.
//
// The pump is what a start gets. The first headset check of both (42r, 2026-12-26): at the same CPU and GPU times 7.9 pictures a second
// more than the direct loop. On another PC, with another runtime, it may not work at all, and the player would see nothing: then the
// direct loop takes over for the rest of the program, on the same connection where there is one, and one line in the log says why (giveUp).
//
// AC6VR_PACED=0: the direct loop only. Without XR_KHR_win32_convert_performance_counter_time that one runs, too.
//
// With SteamVR's motion smoothing on the game has the loop as well (steam_smoothing.hpp): the pump is never late, and the smoothing would
// never set in. AC6VR_PACED=1: the pump, whatever SteamVR's settings say.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <utility>

namespace ac6::pace {

// Nanoseconds throughout; the origin is the caller's.
class Clock {
public:
    // The compositor wants a pair some time before its refresh; no runtime tells how long. 3 ms is a guess on the
    // safe side. With 2.5 and 0.7 a light scene missed 2 % (75 Hz) to 6 % (90 Hz) of the test headset's
    // refreshes: a pose 2 ms older is not seen, a picture shown twice is.
    static constexpr int64_t guard = 3'000'000;
    // The game's own frame times (tests/xr_pace_game.inc) uneven as they are: with 2 ms and the 92nd percentile 3.4 %
    // of the refreshes repeat, with these 1.7 %, for a pose 3 ms older. The direct loop repeats 9.8 %.
    static constexpr int64_t margin = 4'000'000;
    static constexpr int window = 48;
    // A longer period counts when it was told so often in a row: motion smoothing, another rate of the headset. A shorter one at once.
    static constexpr int patience = 150;
    // The runtime wants to be asked for the next frame before a period is over: so much before.
    static constexpr int64_t back = 1'500'000;
    struct Start { int64_t at{}, display{}; };

    // The headset's own answer: this refresh is shown at `display`. `inTime`: it was asked for when `until` had said.
    void refresh(int64_t display, int64_t period, bool inTime = true) noexcept {
        if (display <= 0 || period < 2'000'000 || period > 100'000'000) return;
        grid_ = display;
        if (settle_) --settle_;
        if (!period_ || period < period_ + period_ / 4 || ++longer_ >= patience) {
            if (longer_ >= patience) early_ = 0;
            period_ = period;
            longer_ = 0;
            early_ -= std::min<int64_t>(early_, 1'000);
        } else if (!settle_ && inTime && (longer_ == 1 || longer_ % 25 == 0)) early_ = std::min(early_ + 1'000'000, period_ * 2 / 5);
    }
    // The thread takes the frame loop over: what the runtime says in the first half second is about the one before it.
    void begin() noexcept { settle_ = 40; longer_ = 0; }
    // When the frame of `display`, for which the runtime woke the thread at `woke`, has to be ended (both on our clock): `guard` before
    // its refresh, and in time for the next wait. No runtime tells when that is. One that goes to half rate although it was asked in
    // time was kept waiting, whatever its times say: a millisecond earlier each time and while it stays there, and back over a minute.
    [[nodiscard]] int64_t until(int64_t display, int64_t woke) const noexcept { return std::min(display - guard, woke + period_ - back - early_); }
    // So long before its refresh a pair is waited for, no longer: `guard`, or more with a runtime that wants its frames earlier.
    void need(int64_t ahead) noexcept {
        ahead = std::clamp(ahead, guard, std::max(guard, period_));
        ahead_ = ahead > ahead_ ? ahead : ahead_ - (ahead_ - ahead) / 16;
    }
    [[nodiscard]] int64_t ahead() const noexcept { return ahead_; }
    [[nodiscard]] bool known() const noexcept { return period_ > 0; }
    [[nodiscard]] int64_t period() const noexcept { return period_; }
    // Begin of the game's frame -> its last GPU work done.
    void finished(int64_t took) noexcept {
        if (took <= 0 || took > 200'000'000) return;   // a loading hitch says nothing about the next pair
        took_[next_++ % window] = took;
        used_ = std::min(used_ + 1, window);
        auto sorted = took_;
        std::sort(sorted.begin(), sorted.begin() + used_);
        usual_ = sorted[(used_ - 1) / 2];
        slow_ = sorted[(used_ - 1) * 49 / 50];
    }
    // The refresh the next pair is for: the first one it can reach with its usual duration, never the
    // previous pair's. It begins early enough for a slow one. A game that needs a whole refresh for its own work
    // begins at once: every moment slept would come off its pairs per second.
    [[nodiscard]] Start next(int64_t now) noexcept {
        const int64_t usual = used_ ? usual_ : period_, slow = used_ ? slow_ : period_;
        const int64_t reach = now + usual + ahead_, follow = last_ + period_ - period_ / 4, earliest = std::max(reach, follow);
        // Smallest grid point at or after `earliest`, whichever side of the grid's last answer it is on.
        const int64_t d = earliest - grid_;
        const int64_t steps = d > 0 ? (d + period_ - 1) / period_ : -((-d) / period_);
        last_ = grid_ + steps * period_;
        if (began_) {
            // The previous pair's begin until the game is back for the next one, its waits for the GPU included.
            auto& b = busy_[turn_++ % window];
            total_ += std::clamp<int64_t>(now - began_, 0, 3 * period_) - b;
            b = std::clamp<int64_t>(now - began_, 0, 3 * period_);
        }
        const bool bound = turn_ >= window && total_ / window > period_ - period_ / 20;
        // One that keeps up with the headset all the same, 12.7 to 13.3 ms a frame, wins a little time with every pair, and its poses got
        // older and older: 44 ms where 27 are usual, in a run with the loader. So it is let half a period ahead and no further.
        began_ = bound && reach >= follow ? now : std::max(now, last_ - ahead_ - margin - slow - (bound ? period_ / 2 : 0));
        return {began_, last_};
    }
    [[nodiscard]] int64_t usual() const noexcept { return usual_; }
    [[nodiscard]] int64_t slow() const noexcept { return slow_; }
private:
    std::array<int64_t, window> took_{}, busy_{};
    int64_t grid_{}, period_{}, last_{}, usual_{}, slow_{}, began_{}, total_{};
    unsigned next_{}, turn_{};
    int used_{}, longer_{}, settle_{};
    int64_t ahead_{guard}, early_{};
};

// Does refresh `shown` take a pair made for `meant`? An early pair waits for its own refresh.
[[nodiscard]] constexpr bool due(int64_t meant, int64_t shown, int64_t period) noexcept {
    return meant <= shown + period / 4;
}
// Has the next connection the pump? `said`: AC6VR_PACED as it was written, empty if it was not. `layer`: AC6VR_OFXR has its own half
// rate, which the pump would hide (frame_layer.hpp). `onCpu`: AC6VR_WAIT_GPU=1 waits for the GPU on the game's thread.
[[nodiscard]] constexpr bool chosen(std::wstring_view said, bool layer, bool onCpu, bool gave) noexcept {
    return said != L"0" && !layer && !onCpu && !gave;
}

}  // namespace ac6::pace

#if defined(XR_USE_GRAPHICS_API_D3D12)
#include "log.h"
#include "picture_time.hpp"
#include "xr_layers.hpp"
#include <atomic>
#include <chrono>
#include <mutex>
#include <span>
#include <thread>
#include <wrl/client.h>
// xrConvertWin32PerformanceCounterToTimeKHR, spelled out: openxr_platform.h has it behind a define of its own.
using ConvertCounter = XrResult(XRAPI_PTR*)(XrInstance, const LARGE_INTEGER*, XrTime*);

namespace ac6::pace {

// The runtime's time minus the clock of picture_time.hpp, for either loop. The reading with the least time around it counts.
[[nodiscard]] inline bool clockShift(XrInstance instance, int64_t& shift) {
    ConvertCounter convert{};
    if (XR_FAILED(xrGetInstanceProcAddr(instance, "xrConvertWin32PerformanceCounterToTimeKHR", reinterpret_cast<PFN_xrVoidFunction*>(&convert))) || !convert) return false;
    int64_t least = INT64_MAX;
    for (int i = 0; i < 5; ++i) {
        LARGE_INTEGER counter{};
        XrTime same{};
        const auto before = picture::clock();
        QueryPerformanceCounter(&counter);
        const auto after = picture::clock();
        if (XR_FAILED(convert(instance, &counter, &same))) return false;
        if (after - before < least) { least = after - before; shift = same - (before + after) / 2; }
    }
    return true;
}

// The runtime stood still under the pump, or refused what it was given: for the rest of the program the direct loop has the headset.
inline std::atomic<bool> gaveUp{};
inline void giveUp(const char* why, XrResult result = XR_SUCCESS) {
    if (gaveUp.exchange(true)) return;
    if (XR_FAILED(result)) LOGW("XR loop: back with the game for the rest of this start: %s (result %d)", why, int(result));
    else LOGW("XR loop: back with the game for the rest of this start: %s", why);
}
// A headset or a runtime that is gone, or not there yet: nobody's fault, and it says nothing about the pump.
[[nodiscard]] constexpr bool absent(XrResult r) noexcept {
    return r == XR_ERROR_SESSION_LOST || r == XR_ERROR_INSTANCE_LOST || r == XR_ERROR_RUNTIME_UNAVAILABLE || r == XR_ERROR_FORM_FACTOR_UNAVAILABLE ||
           r == XR_ERROR_SYSTEM_INVALID || r == XR_ERROR_LIMIT_REACHED;
}

class FramePump {
    using Lock = std::unique_lock<std::timed_mutex>;
    // A runtime that does not come back from a call holds the pump, not the game: that one goes on in its window and draws
    // nothing for the headset (away). So long the game waits for the lock, which the pump holds in xrEndFrame, and so long
    // after the last answer it still draws.
    static constexpr int64_t moment = 100'000'000;
    // After so long the game gets the frame loop as soon as the runtime answers, for the rest of the program.
    static constexpr int64_t enough = 10'000'000'000;
    // Before the first picture of a connection sooner: the player is waiting for one, and nothing says yet that it works on this PC.
    static constexpr int64_t early = 5'000'000'000;
    // So long the runtime may answer with refreshes nothing can be made for.
    static constexpr int64_t odd = 4'000'000'000;
    std::atomic<bool> seen{}, called{};               // on this connection: a picture of the pump was taken; the runtime asked for one
    std::atomic<int64_t> strange{};                   // since when its answers cannot be used, 0: they can
    std::atomic<bool> nameless{};                     // and it is the refresh that is missing, not the clock that is another one
    bool busy_{};                                     // game thread only: the lock was not to be had in this frame
    int64_t still{};                                  // game thread only: how long the runtime has been silent, once that is worth a line
    std::atomic<unsigned> answers{};                  // of xrWaitFrame
    unsigned answered{}, pairs{};                     // game thread only: pairs since the last of them
    [[nodiscard]] bool got(Lock& l) {
        busy_ = !l.try_lock_for(std::chrono::nanoseconds(moment));
        return !busy_;
    }
    XrSession session{};
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> own;   // the session's queue, never the game's
    Microsoft::WRL::ComPtr<ID3D12Fence> fence;        // signalled on the game's queue
    HANDLE changed{}, deadline{};                     // wake the pump: a pair or its GPU work, too late for this refresh
    HANDLE taken{}, reached{}, timer{};               // wake the game: shown, GPU done, time to begin
    HANDLE done{}, stopwatch{};                       // the GPU is through with a pair: a thread pool wait notes when
    std::thread thread;
    std::atomic<bool> stop{}, running{}, idle{true}, render{true};
    std::atomic<XrResult> failure{XR_SUCCESS};
    std::atomic<int64_t> alive{};                     // when the runtime last let the loop go on
    bool leads{};                                     // game thread only: the frames are the pump's, not the direct loop's
    std::atomic<unsigned> turn{};                     // counts run(): what was asked before a stop answers for nothing after it

    std::timed_mutex lock;                                  // everything below, and every release against xrEndFrame
    Clock clock;
    int64_t shift{};                                  // XrTime minus our own clock
    Layers shown, waiting;
    bool have{}, novel{};                             // a pair is waiting; `shown` has not been submitted yet
    XrTime meant{};
    int64_t began{};
    bool timed{};                                     // the waiting pair's duration is known
    uint64_t value{};
    std::array<XrSwapchain, 3> held{};
    unsigned holding{};
    int64_t emptySince{};
    unsigned empties{};                               // frames without a picture in a row
    unsigned fresh{}, again{}, hurried{}, missed{};
    int64_t reported{};
    int64_t told{};                                   // the period as the runtime gave it last, pump only
    int64_t meantAt{};                                // when the last frame was to be ended, pump only
    unsigned led{~0u};                                // the turn the clock knows of, pump only

    int64_t beginning{};                              // game thread only: when the frame in hand was started

    static int64_t now() noexcept {
        static const int64_t rate = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f.QuadPart; }();
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return t.QuadPart / rate * 1'000'000'000 + t.QuadPart % rate * 1'000'000'000 / rate;
    }
    [[nodiscard]] bool complete() const { return fence->GetCompletedValue() >= value; }
    // Under the lock, the GPU has finished the waiting pair: its images go back and it is what is shown.
    void promote() {
        for (unsigned i = 0; i < holding; ++i) {
            XrSwapchainImageReleaseInfo info{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            const auto r = xrReleaseSwapchainImage(held[i], &info);
            if (XR_FAILED(r)) failure = r;
        }
        holding = 0;
        shown = waiting;
        have = false;
        novel = true;
        time(now());
        SetEvent(taken);
    }
    // A pair is often promoted long after it was finished, so that is not when its duration ends.
    void time(int64_t t) {
        if (!std::exchange(timed, true)) clock.finished(t - began);
    }
    static void CALLBACK finished(void* self, BOOLEAN) {
        const auto t = now();
        auto& p = *static_cast<FramePump*>(self);
        Lock guard(p.lock);
        if (p.have && p.complete()) p.time(t);
    }
    void loop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        while (!stop) {
            if (!running) {
                idle = true;
                WaitForSingleObject(changed, 20);
                continue;
            }
            idle = false;
            if (!running) continue;                       // run(false) in between has seen it at rest: not into the runtime
            XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
            XrFrameState state{XR_TYPE_FRAME_STATE};
            const auto mine = turn.load();
            const auto asked = now();
            auto r = xrWaitFrame(session, &wait, &state);
            if (XR_SUCCEEDED(r)) {
                XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
                r = xrBeginFrame(session, &begin);
            }
            if (XR_FAILED(r)) {
                if (mine != turn) continue;
                if (running) failure = r;   // told to the game's thread; run() clears it
                running = false;
                continue;
            }
            const auto woke = now();
            const bool inTime = mine == led && asked <= meantAt + 1'000'000;
            alive = woke;
            ++answers;
            const auto display = state.predictedDisplayTime;
            told = state.predictedDisplayPeriod;
            render = state.shouldRender != XR_FALSE;
            Lock guard(lock);
            if (std::exchange(led, mine) != mine) clock.begin();
            clock.refresh(display, told, inTime);
            // Without a period there is no next refresh. And one that is seconds from now by the runtime's own conversion is on another clock:
            // the poses would be asked for a time that is not the picture's.
            const int64_t from = display - shift - woke;
            nameless = !clock.known();
            if (!state.shouldRender || (!nameless && from > -1'000'000'000 && from < 1'000'000'000)) strange = 0;
            else if (!strange) strange = woke;
            if (state.shouldRender) called = true;
            const auto period = std::max<int64_t>(clock.period(), 1'000'000);
            const int64_t until = meantAt = clock.until(display - shift, woke);
            clock.need(display - shift - until);
            SetEvent(taken);
            if (!state.shouldRender) {
                guard.unlock();
                Layers none;
                r = none.end(session, display);
                alive = now();
            } else {
                // The pair of this refresh may still be on the GPU: wait for it, but not past the deadline.
                for (;;) {
                    if (have && due(meant, display, period) && complete()) promote();
                    if (novel || (have && !due(meant, display, period))) break;
                    const int64_t left = until - now();
                    if (left <= 0 || stop || !running) break;
                    if (have) fence->SetEventOnCompletion(value, changed);
                    guard.unlock();
                    // A timer, not the wait's own timeout: that one counts whole milliseconds and ends late.
                    const HANDLE either[]{changed, deadline};
                    WaitForMultipleObjects(wake(deadline, left) ? 2 : 1, either, FALSE, 20);
                    guard.lock();
                }
                const bool brought = novel;
                if (novel) ++fresh;
                else { ++again; missed += have && due(meant, display, period); }
                novel = false;
                // Nothing to show (loading, a pair that could not be made): the last one stays for a moment.
                if (Layers::dark(empties, now() - emptySince)) shown = {};
                r = shown.end(session, display);
                alive = now();
                if (brought && XR_SUCCEEDED(r)) seen = true;
                report();
            }
            if (XR_FAILED(r) && mine == turn) failure = r;
        }
        idle = true;
    }
    void report() {
        const auto t = now();
        if (!reported) reported = t;
        if (t - reported < 5'000'000'000) return;
        LOGI("XR pace 5 s: new=%u again=%u (late %u) taken early=%u pair usual=%.1fms slow=%.1fms period=%.3fms (told %.3f) needed %.1fms before", fresh, again,
             missed, hurried, double(clock.usual()) * 1e-6, double(clock.slow()) * 1e-6, double(clock.period()) * 1e-6, double(told) * 1e-6,
             double(clock.ahead()) * 1e-6);
        fresh = again = missed = hurried = 0;
        reported = t;
    }
    // A connection that is gone is nobody's fault. Anything else the runtime says no to would come again with the next one.
    static XrResult refused(XrResult r) {
        if (!absent(r)) giveUp("the runtime refused the thread of its own", r);
        return r;
    }
    static bool wake(HANDLE t, int64_t in) {
        LARGE_INTEGER relative{};
        relative.QuadPart = -std::max<int64_t>(in / 100, 1);
        return SetWaitableTimer(t, &relative, 0, nullptr, nullptr, FALSE) != FALSE;
    }
    static HANDLE fineTimer() {
        const auto t = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        return t ? t : CreateWaitableTimerW(nullptr, FALSE, nullptr);
    }
    void sleepUntil(int64_t t) {
        const int64_t left = t - now() - 200'000;
        if (left > 0 && wake(timer, left)) WaitForSingleObject(timer, 100);
    }

public:
    ~FramePump() { close(); }
    [[nodiscard]] explicit operator bool() const noexcept { return thread.joinable(); }
    [[nodiscard]] bool paced() const noexcept { return leads; }
    // Game thread. The lock was not to be had: this frame is nobody's fault and is left out.
    [[nodiscard]] bool busy() const noexcept { return busy_; }
    // Game thread: the runtime has the pump in one of its calls for longer than any refresh takes.
    bool away() {
        const int64_t quiet = idle ? 0 : now() - alive;
        if (quiet < moment) {
            if (still) LOGI("XR pace: the runtime answers again after %.1f s%s", double(still) * 1e-9, gaveUp ? "; from now on the game has the frame loop" : "");
            still = 0;
            return false;
        }
        if (quiet > 10 * moment) {
            if (!still) LOGW("XR pace: the runtime does not come back from a call; the game goes on in its window");
            still = quiet;
        }
        if (!seen && quiet > early) giveUp("no picture yet, and the runtime has not answered for 5 s");
        else if (quiet > enough) giveUp("the runtime has not answered for 10 s");
        return true;
    }
    // Game thread, between two frames: the pump has the frame loop from now on, or the caller. False: not changed (yet).
    bool lead(bool on) {
        if (!*this || on == leads) return false;
        if (!on) {
            if (running) run(false);
            if (!idle) return false;                  // the runtime has it: in a later frame
            if (!retire()) { failure = XR_ERROR_RUNTIME_FAILURE; return false; }
        }
        leads = on;
        if (on) { reported = 0; fresh = again = missed = hurried = 0; empties = 0; run(true); }
        return true;
    }
    // The pump ran on this connection and never brought a picture there, although the runtime asked for some, or never answered at all.
    [[nodiscard]] bool barren() const noexcept { return turn && !seen && (called || !answers); }
    // Before xrBeginSession: the first frame is the pump's.
    void begin() noexcept { leads = true; }
    // The direct loop's picture: what the pump shows until it has a pair of its own.
    void remember(const XrFrameEndInfo& info) { if (!leads && info.layerCount && !shown.take(info)) shown = {}; }
    // The direct loop on this connection: the session's queue waits for what the game's has been given. Before the images go back.
    bool follow(ID3D12CommandQueue* game) {
        return SUCCEEDED(game->Signal(fence.Get(), ++value)) && SUCCEEDED(own->Wait(fence.Get(), value));
    }
    // After run(false): the loop is out of the runtime. False: a dead runtime holds it.
    [[nodiscard]] bool resting() const noexcept { return idle || !thread.joinable(); }
    // Before xrCreateSession: the queue its binding gets.
    [[nodiscard]] ID3D12CommandQueue* queue(ID3D12Device* device) {
        D3D12_COMMAND_QUEUE_DESC d{};
        d.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        d.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
        if (!own && FAILED(device->CreateCommandQueue(&d, IID_PPV_ARGS(&own)))) return nullptr;
        return own.Get();
    }
    bool open(XrInstance instance, XrSession made, ID3D12Device* device) {
        ConvertCounter convert{};
        LARGE_INTEGER counter{};
        XrTime same{};
        if (!own || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) ||
            XR_FAILED(xrGetInstanceProcAddr(instance, "xrConvertWin32PerformanceCounterToTimeKHR",
                                            reinterpret_cast<PFN_xrVoidFunction*>(&convert))) || !convert) return false;
        const auto mine = now();
        QueryPerformanceCounter(&counter);
        if (XR_FAILED(convert(instance, &counter, &same))) return false;
        shift = same - mine;
        changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        taken = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        reached = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        timer = fineTimer();
        deadline = fineTimer();
        done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!changed || !taken || !reached || !timer || !deadline || !done ||
            !RegisterWaitForSingleObject(&stopwatch, done, finished, this, INFINITE, WT_EXECUTEINWAITTHREAD)) return false;
        session = made;
        thread = std::thread([this] { loop(); });
        LOGI("XR pace: own submit thread, clock shift=%lldns", static_cast<long long>(shift));
        return true;
    }
    // After xrBeginSession, and before xrEndSession: the loop is out of the runtime when this returns.
    void run(bool on) {
        if (!*this) return;
        ++turn;
        if (on) { failure = XR_SUCCESS; alive = now(); strange = 0; }
        running = on;
        SetEvent(changed);
        for (int i = 0; !on && !idle && i < 1000; ++i) Sleep(1);
    }
    void close() {
        if (*this) {
            run(false);
            stop = true;
            SetEvent(changed);
            thread.join();
        }
        if (stopwatch) { UnregisterWaitEx(stopwatch, INVALID_HANDLE_VALUE); stopwatch = nullptr; }   // waits for the callback
        for (auto* h : {&changed, &deadline, &taken, &reached, &timer, &done}) if (*h) { CloseHandle(*h); *h = nullptr; }
    }
    // Game thread. Instead of xrWaitFrame and xrBeginFrame: returns when the next pair should be begun. XR_TIMEOUT_EXPIRED: no pair now.
    XrResult waitFrame(XrFrameState& out) {
        if (const auto r = failure.load(); XR_FAILED(r)) return refused(r);
        if (away()) return XR_TIMEOUT_EXPIRED;
        if (const auto since = strange.load(); since && now() - since > odd) {
            giveUp(nameless ? "the runtime names no refresh for 4 s" : "the runtime's refreshes are on another clock for 4 s");
            return XR_TIMEOUT_EXPIRED;
        }
        if (!running) {                                   // it was to rest, and is to go on
            if (!idle) return XR_TIMEOUT_EXPIRED;
            run(true);
        }
        // Two pairs at most for one answer of the runtime: the images of a third may all be with it, and it does not give them back.
        while (pairs >= 2 && answered == answers) {
            // Refused just now, the pump rests: no answer comes any more, and away() says nothing about one that rests.
            if (const auto r = failure.load(); XR_FAILED(r)) return refused(r);
            if (!running || away()) return XR_TIMEOUT_EXPIRED;
            WaitForSingleObject(taken, 10);
        }
        if (answered != answers) { answered = answers; pairs = 0; }
        Lock guard(lock, std::defer_lock);
        if (!got(guard)) return XR_TIMEOUT_EXPIRED;
        // Not where it asks for no pictures: the game's window goes on at its own pace.
        for (int i = 0; !clock.known() && i < (render ? 10 : 1); ++i) {
            guard.unlock();
            WaitForSingleObject(taken, 10);
            if (!got(guard)) return XR_TIMEOUT_EXPIRED;
        }
        if (!clock.known()) return XR_TIMEOUT_EXPIRED;   // the headset has not answered yet: nothing to draw
        const auto t = now();
        const auto start = clock.next(t + shift);
        out.predictedDisplayTime = start.display;
        out.predictedDisplayPeriod = clock.period();
        out.shouldRender = render ? XR_TRUE : XR_FALSE;
        guard.unlock();
        sleepUntil(start.at - shift);
        beginning = now();
        return XR_SUCCESS;
    }
    // Game thread, before the first acquire of a frame: the runtime lends one image of a chain at a time. False and busy(): later.
    bool retire() {
        Lock guard(lock, std::defer_lock);
        if (!got(guard)) return false;
        for (int i = 0; have; ++i) {
            if (complete()) {
                if (holding) { ++hurried; promote(); }
                break;
            }
            // 20 s: a GPU held up for seconds goes on again (gpu_wait.hpp), and the pump shows the last pair meanwhile.
            if (i == 1000) { LOGE("XR GPU fence failed at %llu; suspending output", value); return false; }
            const auto wanted = value;
            guard.unlock();
            if (SUCCEEDED(fence->SetEventOnCompletion(wanted, reached))) WaitForSingleObject(reached, 20);   // `changed` is the pump's
            if (!got(guard)) return false;
        }
        return true;
    }
    // Game thread, instead of releasing `images` and of xrEndFrame. All work on them is on `game` already. XR_TIMEOUT_EXPIRED: they
    // were not taken, the runtime holds the pump; they are still the caller's.
    XrResult submit(const XrFrameEndInfo& info, ID3D12CommandQueue* game, std::span<const XrSwapchain> images) {
        if (const auto r = failure.load(); XR_FAILED(r)) return refused(r);
        Layers next;
        if (!next.take(info)) return XR_ERROR_VALIDATION_FAILURE;
        if (!images.empty() && !retire()) return busy_ ? XR_TIMEOUT_EXPIRED : XR_ERROR_RUNTIME_FAILURE;
        Lock guard(lock, std::defer_lock);
        if (!got(guard)) return XR_TIMEOUT_EXPIRED;
        if (images.empty()) {
            // No picture this time. Not a black one: see loop().
            if (!empties++) emptySince = now();
            return XR_SUCCESS;
        }
        if (images.size() > held.size() || FAILED(game->Signal(fence.Get(), ++value))) return XR_ERROR_RUNTIME_FAILURE;
        std::copy(images.begin(), images.end(), held.begin());
        holding = unsigned(images.size());
        waiting = next;
        have = true;
        meant = info.displayTime;
        began = beginning;
        timed = false;
        fence->SetEventOnCompletion(value, done);
        empties = 0;
        ++pairs;
        SetEvent(changed);
        return XR_SUCCESS;
    }
};

}  // namespace ac6::pace
#endif
