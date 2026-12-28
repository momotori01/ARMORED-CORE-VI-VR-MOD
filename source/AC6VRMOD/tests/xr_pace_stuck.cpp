// src/xr_pace.hpp against a runtime that does not come back. No headset; the GPU is WARP, and nothing is drawn.
//  - xrEndFrame holds the pump, and with it the lock, or xrWaitFrame does: the game goes on without pictures, never waits long,
//    and has the pump's pictures again when the call comes back. After FramePump::enough the direct loop gets the headset then.
//  - the direct loop and the pump take turns on one connection (lead).
//  - no picture of a chain is lost: each one lent is given back, or stays the game's.
//  - xrWaitFrame of a stopped session comes back late, with an error, when the session runs again: no failure of that one.
//  - the runtime refuses while the game waits for its next answer: the game hears of it, and does not wait for ever.
//  - a PC on which the pump brings no picture at all (no answer, no period, another clock): within seconds the direct loop has the headset,
//    and the log says why. One that only starts late, or asks for no pictures yet, keeps the pump.
// A frame of the game that takes 60 s ends the test (exit 3): it stands still, whatever the PC has to do.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#define XR_USE_GRAPHICS_API_D3D12
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include "xr_pace.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#define CHECK(x) do { if (!(x)) { std::printf("xr_pace_stuck line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)
using namespace ac6;

static std::atomic<int> waits{}, ends{}, inWait{}, inEnd{}, released{};
static std::atomic<int> stands{};                         // calls that are held: not a wait or an end that had begun before
static std::atomic<bool> holdWait{}, holdEnd{}, open{}, lateFails{}, noPeriod{}, hidden{};
static std::atomic<int64_t> otherClock{};                 // the runtime's refreshes are so far from its own conversion
static std::atomic<uint64_t> frameFrom{};                 // when the frame in hand was begun, 0 between two
static int64_t clockNow() {
    LARGE_INTEGER t{}, f{};
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return t.QuadPart / f.QuadPart * 1'000'000'000 + t.QuadPart % f.QuadPart * 1'000'000'000 / f.QuadPart;
}
static XrResult XRAPI_CALL convert(XrInstance, const LARGE_INTEGER*, XrTime* out) { *out = clockNow(); return XR_SUCCESS; }
extern "C" {
XrResult XRAPI_CALL xrGetInstanceProcAddr(XrInstance, const char*, PFN_xrVoidFunction* p) {
    *p = reinterpret_cast<PFN_xrVoidFunction>(convert);
    return XR_SUCCESS;
}
XrResult XRAPI_CALL xrWaitFrame(XrSession, const XrFrameWaitInfo*, XrFrameState* fs) {
    ++waits;
    ++inWait;
    const bool late = holdWait;
    stands += late;
    while (holdWait) Sleep(1);
    stands -= late;
    Sleep(11);
    --inWait;
    if ((late && lateFails) || !open) return XR_ERROR_SESSION_NOT_RUNNING;
    fs->predictedDisplayPeriod = noPeriod ? 0 : 11'111'111;
    fs->predictedDisplayTime = clockNow() + 22'000'000 + otherClock;
    fs->shouldRender = hidden ? XR_FALSE : XR_TRUE;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL xrBeginFrame(XrSession, const XrFrameBeginInfo*) { return XR_SUCCESS; }
XrResult XRAPI_CALL xrReleaseSwapchainImage(XrSwapchain, const XrSwapchainImageReleaseInfo*) { ++released; return XR_SUCCESS; }
XrResult XRAPI_CALL xrEndFrame(XrSession, const XrFrameEndInfo*) {
    ++ends;
    ++inEnd;
    const bool late = holdEnd;
    stands += late;
    while (holdEnd) Sleep(1);
    stands -= late;
    --inEnd;
    return XR_SUCCESS;
}
}

int main() {
    using Microsoft::WRL::ComPtr;
    setvbuf(stdout, nullptr, _IONBF, 0);                  // what was said is there, however it ends
    std::thread([] {
        for (;; Sleep(500)) if (const auto from = frameFrom.load(); from && GetTickCount64() - from > 60'000) {
            std::puts("xr_pace_stuck: a frame of the game does not come back");
            TerminateProcess(GetCurrentProcess(), 3);
        }
    }).detach();
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> game;
    const D3D12_COMMAND_QUEUE_DESC q{D3D12_COMMAND_LIST_TYPE_DIRECT};
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) &&
          SUCCEEDED(device->CreateCommandQueue(&q, IID_PPV_ARGS(&game))));
    pace::FramePump pump;
    CHECK(pump.queue(device.Get()) && pump.open({}, {}, device.Get()));
    XrFrameState state{XR_TYPE_FRAME_STATE};
    XrSwapchain image{};                                  // one picture, given to nobody
    // One frame of the game, as Display::start, blitImage and endFrame do it.
    int acquired = 0, drawn = 0, skipped = 0;
    bool kept = false;                                    // begun, and not taken by the pump: the next pair is drawn into it
    uint64_t longest = 0;
    const auto once = [&] {
        const auto r = pump.waitFrame(state);
        if (r == XR_TIMEOUT_EXPIRED) { ++skipped; return XR_SUCCESS; }
        if (XR_FAILED(r)) return r;
        if (!pump.retire()) { ++skipped; return pump.busy() ? XR_SUCCESS : XR_ERROR_RUNTIME_FAILURE; }
        if (!std::exchange(kept, false)) ++acquired;
        CHECK(acquired - released == 1);                  // one picture at a time is out
        XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
        info.displayTime = state.predictedDisplayTime;
        const auto s = pump.submit(info, game.Get(), {&image, 1});
        if (s == XR_TIMEOUT_EXPIRED) { ++skipped; kept = true; return XR_SUCCESS; }
        if (XR_FAILED(s)) { kept = true; return s; }      // the session refused before it took anything
        ++drawn;
        return s;
    };
    const auto frame = [&] {
        const auto from = GetTickCount64();
        frameFrom = from;
        const auto r = once();
        frameFrom = 0;
        longest = std::max(longest, GetTickCount64() - from);
        return r;
    };
    const auto play = [&](int n) { for (int i = 0; i < n; ++i) if (const auto r = frame(); XR_FAILED(r)) return r; return XR_SUCCESS; };
    // Frames that were drawn: without an answer of the runtime there are none.
    const auto draw = [&](int n) { for (const int to = drawn + n; drawn < to;) if (const auto r = frame(); XR_FAILED(r)) return r; else if (r == XR_SUCCESS) Sleep(1); return XR_SUCCESS; };

    open = true;
    pump.begin();
    pump.run(true);
    CHECK(pump.paced() && draw(30) == XR_SUCCESS && ends > 5);

    // Stopped, while a call of the runtime does not come back; it does when the session runs again, with an error of its own time.
    holdWait = lateFails = true;
    while (!stands) { CHECK(play(1) == XR_SUCCESS); Sleep(1); }
    Sleep(30);
    pump.run(false);                                      // waits a second for it
    CHECK(!pump.resting());
    pump.run(true);
    holdWait = false;
    int before = ends;
    CHECK(draw(20) == XR_SUCCESS && ends > before + 5);
    lateFails = false;
    // An error of the session that runs is one. It would come again: the next connection has the direct loop.
    open = false;
    const auto late = GetTickCount64();
    XrResult r = XR_SUCCESS;
    while (XR_SUCCEEDED(r) && GetTickCount64() - late < 5000) r = frame();
    CHECK(r == XR_ERROR_SESSION_NOT_RUNNING && pace::gaveUp);
    pace::gaveUp = false;
    pump.run(false);
    CHECK(pump.resting());
    open = true;
    pump.run(true);
    CHECK(draw(10) == XR_SUCCESS);

    // It refuses while the game waits for its next answer: two pairs are begun, the third is not without one. Slower than `moment`
    // the game would be out of there by itself; five times, so that a busy PC meets it too.
    longest = 0;
    for (int i = 0; i < 5; ++i) {
        holdWait = true;
        while (!stands) { CHECK(play(1) == XR_SUCCESS); Sleep(1); }
        std::thread refuse([] { Sleep(60); open = false; holdWait = false; });
        const auto from = GetTickCount64();
        r = XR_SUCCESS;
        while (XR_SUCCEEDED(r) && GetTickCount64() - from < 20'000) r = frame();
        refuse.join();
        CHECK(r == XR_ERROR_SESSION_NOT_RUNNING && pace::gaveUp);
        pace::gaveUp = false;
        pump.run(false);
        CHECK(pump.resting());
        open = true;
        pump.run(true);
        CHECK(draw(10) == XR_SUCCESS);
    }
    std::printf("refused while the game waited: its longest frame %llu ms\n", longest);

    // The direct loop, as Display has it beside a pump that rests.
    ComPtr<ID3D12Fence> through;
    CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&through))));
    uint64_t passed = 0;
    const auto direct = [&](int n) {
        CHECK(!pump.paced() && pump.resting());
        for (int i = 0; i < n; ++i) {
            XrFrameWaitInfo w{XR_TYPE_FRAME_WAIT_INFO};
            XrFrameState s{XR_TYPE_FRAME_STATE};
            CHECK(inWait == 0 && inEnd == 0 && xrWaitFrame({}, &w, &s) == XR_SUCCESS && waits > 0);   // nobody else is in there
            CHECK(pump.retire());
            if (!std::exchange(kept, false)) ++acquired;
            CHECK(acquired - released == 1 && pump.follow(game.Get()));
            xrReleaseSwapchainImage(image, nullptr);
            XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
            info.displayTime = s.predictedDisplayTime;
            pump.remember(info);
            CHECK(xrEndFrame({}, &info) == XR_SUCCESS);
        }
        // The session's queue got past every wait for the game's.
        CHECK(SUCCEEDED(pump.queue(device.Get())->Signal(through.Get(), ++passed)));
        for (int i = 0; i < 2000 && through->GetCompletedValue() < passed; ++i) Sleep(1);
        CHECK(through->GetCompletedValue() == passed);
    };
    for (int i = 0; i < 6; ++i) {
        CHECK(pump.lead(false) && !pump.lead(false));
        const int rest = waits;
        Sleep(40);
        CHECK(waits == rest);                             // the pump is out of the runtime
        direct(5);
        before = ends;
        CHECK(pump.lead(true) && pump.paced() && !pump.lead(true) && draw(12) == XR_SUCCESS && ends > before + 5);
    }

    // The runtime stands still in one of the two calls, for 2 s and for 11.5 s. What Display::start does about it.
    for (const bool end : {false, true}) for (const int ms : {2000, 11'500}) {
        auto& hold = end ? holdEnd : holdWait;
        hold = true;
        while (!stands) { CHECK(play(1) == XR_SUCCESS); Sleep(1); }
        std::thread later([&hold, ms] { Sleep(DWORD(ms)); hold = false; });
        const auto from = GetTickCount64();
        const int had = drawn;
        longest = 0;
        unsigned frames = 0;
        bool changed = false;
        while (hold) {
            CHECK(frame() == XR_SUCCESS);
            if (pace::gaveUp && pump.paced() && !pump.away()) changed = pump.lead(false);
            ++frames;
            Sleep(5);
        }
        const auto took = GetTickCount64() - from;
        later.join();
        std::printf("%s for %llu ms: %u frames of the game, the longest %llu ms, %d pairs drawn, %s\n", end ? "xrEndFrame" : "xrWaitFrame", took, frames, longest,
                    drawn - had, pace::gaveUp ? "given up" : "waited for");
        CHECK(frames > unsigned(ms / 40) && longest < 400 && drawn - had <= 2 && !changed);
        CHECK(pace::gaveUp == (ms > 10'000));
        if (!pace::gaveUp) {
            before = ends;
            CHECK(pump.paced() && draw(20) == XR_SUCCESS && ends > before + 5);
            continue;
        }
        // It answers again: the headset is the direct loop's, on the same connection.
        for (int i = 0; i < 400 && pump.paced(); ++i) {
            if (!pump.away()) pump.lead(false);
            if (pump.paced()) CHECK(frame() == XR_SUCCESS);
            Sleep(5);
        }
        before = ends;
        direct(20);
        CHECK(ends == before + 20);
        pace::gaveUp = false;                             // for the next case only; the program never does
        CHECK(pump.lead(true) && draw(10) == XR_SUCCESS);
    }

    // It never comes back, and the game ends or drops the connection: that stays open (Display::disconnect looks at resting()).
    holdEnd = true;
    while (!stands) Sleep(1);
    CHECK(play(50) == XR_SUCCESS);
    pump.run(false);
    CHECK(!pump.resting());
    holdEnd = false;                                      // the end of the test: it has to be let go
    for (int i = 0; i < 2000 && !pump.resting(); ++i) Sleep(1);
    CHECK(pump.resting());
    pump.close();

    // A connection of its own each time, on which nothing was seen yet: the pump from its first frame, as in every start of the game.
    // `why`: what the one line of the log is to say when the direct loop takes over; null: the pump stays, and there is no such line.
    wchar_t folder[MAX_PATH]{};
    GetTempPathW(MAX_PATH, folder);
    const std::wstring log = std::wstring(folder) + L"xr_pace_stuck-" + std::to_wstring(GetCurrentProcessId()) + L".log";
    const auto start = [&](const char* what, const char* why, int from, int to, auto&& set, auto&& undo) {
        pace::gaveUp = false;
        holdWait = holdEnd = noPeriod = hidden = false;
        otherClock = 0;
        ervr::LogInit(log, ervr::LogLevel::Info);
        pace::FramePump fresh;
        CHECK(fresh.queue(device.Get()) && fresh.open({}, {}, device.Get()) && !fresh.barren());
        set();
        fresh.begin();
        fresh.run(true);
        const auto at = GetTickCount64();
        int shown = 0, after = 0;
        uint64_t gave = 0, slowest = 0;
        // To the end of its time, or to thirty frames of the direct loop, however long a busy PC takes for them.
        while (after < 30 && GetTickCount64() - at < (why ? 40'000u : 7'500u)) {
            const auto one = GetTickCount64();
            frameFrom = one;
            if (one - at >= 6'200) undo();                // the runtime comes to itself, whoever has the headset by then
            if (pace::gaveUp && !gave) gave = GetTickCount64() - at;
            if (gave && fresh.paced() && !fresh.away()) fresh.lead(false);
            if (fresh.paced()) {
                const auto r = fresh.waitFrame(state);
                CHECK(r == XR_SUCCESS || r == XR_TIMEOUT_EXPIRED);
                if (r == XR_SUCCESS && state.shouldRender && fresh.retire()) {
                    XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
                    info.displayTime = state.predictedDisplayTime;
                    shown += fresh.submit(info, game.Get(), {&image, 1}) == XR_SUCCESS;
                }
            } else {
                XrFrameWaitInfo w{XR_TYPE_FRAME_WAIT_INFO};
                XrFrameState s{XR_TYPE_FRAME_STATE};
                CHECK(fresh.resting() && inWait == 0 && xrWaitFrame({}, &w, &s) == XR_SUCCESS && fresh.follow(game.Get()));
                ++after;
            }
            frameFrom = 0;
            slowest = std::max(slowest, GetTickCount64() - one);
            Sleep(1);
        }
        fresh.close();
        ervr::LogShutdown();
        int lines = 0, right = 0;
        if (FILE* f = nullptr; !_wfopen_s(&f, log.c_str(), L"r") && f) {
            for (char line[512]; fgets(line, sizeof(line), f);) if (std::strstr(line, "XR loop: back with the game for the rest of this start: ")) {
                ++lines;
                right += why && std::strstr(line, why) != nullptr;
            }
            fclose(f);
        }
        _wremove(log.c_str());
        std::printf("start with %s: %s after %.1f s, %d pairs of the pump, %d frames of the direct loop, %d line in the log, slowest frame %llu ms\n", what,
                    gave ? "back with the game" : "kept", double(gave) * 1e-3, shown, after, lines, slowest);
        CHECK(bool(gave) == (why != nullptr) && slowest < 400);
        CHECK(!why || (gave >= uint64_t(from) && gave <= uint64_t(to) && after == 30 && lines == 1 && right == 1));
        CHECK(why || (after == 0 && shown > 20 && lines == 0 && !fresh.barren()));
        pace::gaveUp = false;
    };
    const auto nothing = [] {};
    start("nothing wrong", nullptr, 0, 0, nothing, nothing);
    start("a runtime that answers after 3 s", nullptr, 0, 0, [] { holdWait = true; std::thread([] { Sleep(3000); holdWait = false; }).detach(); }, nothing);
    start("a headset nobody has on, and no period either", nullptr, 0, 0, [] { hidden = noPeriod = true; }, [] { hidden = noPeriod = false; });
    start("no answer", "has not answered for 5 s", 4'900, 6'800, [] { holdWait = true; }, [] { holdWait = false; });
    start("no period", "names no refresh", 3'900, 5'800, [] { noPeriod = true; }, nothing);
    start("another clock", "on another clock", 3'900, 5'800, [] { otherClock = 3'600'000'000'000; }, nothing);
    start("another clock, behind", "on another clock", 3'900, 5'800, [] { otherClock = -5'000'000'000; }, nothing);
    static_assert(pace::absent(XR_ERROR_SESSION_LOST) && pace::absent(XR_ERROR_FORM_FACTOR_UNAVAILABLE) && !pace::absent(XR_ERROR_RUNTIME_FAILURE) &&
                  !pace::absent(XR_ERROR_GRAPHICS_DEVICE_INVALID) && !pace::absent(XR_ERROR_VALIDATION_FAILURE));
    std::puts("xr_pace_stuck OK");
    return 0;
}
