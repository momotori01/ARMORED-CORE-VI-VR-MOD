#pragma once
// The device for click_sound.hpp: the one that Windows plays on, shared with everybody else, in steps as short as it allows. In the
// session of the game: the volume that Windows has for the game counts for the clicks, too. A thread of its own; it is there only
// while somebody sits in the cockpit.
#include "click_sound.hpp"
#include "log.h"
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <ksmedia.h>
#include <string>
#include <thread>
#include <wrl/client.h>

namespace ac6::clicksound {
class Device {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    static constexpr uint64_t kGone = 3000;      // ms without a picture from the cabin: the device is let go of
    static constexpr double kLeast = .005;       // seconds a step: shorter ones would cost every program on the device
    static constexpr double kWaits = .010;       // so much is always there for the device to fetch: this thread may be late by that
    std::atomic<uint64_t> wanted{};
    HANDLE stop{};
    std::thread thread;
    unsigned tries{};

    [[nodiscard]] bool asked() const { return GetTickCount64() - wanted.load(std::memory_order_relaxed) < kGone; }
    static std::wstring name(IMMDevice* d) {
        LPWSTR id{};
        std::wstring s;
        if (d && SUCCEEDED(d->GetId(&id)) && id) s = id;
        CoTaskMemFree(id);
        return s;
    }
    static Ptr<IMMDevice> usual(IMMDeviceEnumerator* all) {
        Ptr<IMMDevice> d;
        if (FAILED(all->GetDefaultAudioEndpoint(eRender, eConsole, &d))) return {};
        return d;
    }
    // Plays until it is no longer wanted, or the device is another one or gone. False: it cannot be had.
    bool play(IMMDeviceEnumerator* all) {
        const auto device = usual(all);
        if (!device) return false;
        const auto id = name(device.Get());
        Ptr<IAudioClient> client;
        Ptr<IAudioClient3> fine;
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf())))) return false;
        WAVEFORMATEX* mix{};
        if (FAILED(client->GetMixFormat(&mix)) || !mix) return false;
        const WAVEFORMATEX f = *mix;
        const bool floats = f.wBitsPerSample == 32 && f.nChannels >= 1 && f.nBlockAlign == 4 * f.nChannels && f.nSamplesPerSec >= 8000 &&
            (f.wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
             (f.wFormatTag == WAVE_FORMAT_EXTENSIBLE && reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mix)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT));
        UINT32 step = 0;
        bool open = false;
        if (floats && SUCCEEDED(client.As(&fine))) {
            UINT32 usualStep = 0, unit = 0, least = 0, most = 0;
            if (SUCCEEDED(fine->GetSharedModeEnginePeriod(mix, &usualStep, &unit, &least, &most)) && unit) {
                step = std::clamp((UINT32(kLeast * f.nSamplesPerSec) + unit - 1) / unit * unit, least, std::max(least, usualStep));
                open = SUCCEEDED(fine->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, step, mix, nullptr));
            }
            if (!open) {     // a client that has said no once takes no other order
                client.Reset();
                if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf())))) client.Reset();
            }
        }
        if (floats && !open && client) {
            REFERENCE_TIME usualStep = 0;
            open = SUCCEEDED(client->GetDevicePeriod(&usualStep, nullptr)) && SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, mix, nullptr));
            step = UINT32(usualStep * f.nSamplesPerSec / 10'000'000);
        }
        CoTaskMemFree(mix);
        if (!open || !step) return false;
        struct Event { HANDLE h = CreateEventW(nullptr, FALSE, FALSE, nullptr); ~Event() { if (h) CloseHandle(h); } } turn;
        UINT32 room = 0;
        UINT64 frequency = 0;
        Ptr<IAudioRenderClient> sink;
        Ptr<IAudioClock> hands;
        REFERENCE_TIME behind = 0;
        if (!turn.h || FAILED(client->SetEventHandle(turn.h)) || FAILED(client->GetBufferSize(&room)) || FAILED(client->GetService(IID_PPV_ARGS(&sink))) ||
            FAILED(client->GetService(IID_PPV_ARGS(&hands))) || FAILED(hands->GetFrequency(&frequency)) || !frequency) return false;
        if (FAILED(client->GetStreamLatency(&behind))) behind = 0;
        const UINT32 full = std::min(room, std::max(step, UINT32(kWaits * f.nSamplesPerSec) / step * step));
        UINT64 written = 0;
        const auto fill = [&] {
            UINT32 waits = 0;
            if (FAILED(client->GetCurrentPadding(&waits))) return false;
            if (waits >= full) return true;
            // When will the next sample be heard? The device says which one it plays, and since when.
            UINT64 at = 0, since = 0;
            int64_t when = picture::clock() + int64_t(waits) * 1'000'000'000 / f.nSamplesPerSec + behind * 100;
            if (hands->GetPosition(&at, &since) == S_OK && at > 0)
                when = int64_t(since) * 100 + int64_t((double(written) / f.nSamplesPerSec - double(at) / double(frequency)) * 1e9);
            BYTE* to{};
            if (FAILED(sink->GetBuffer(full - waits, &to))) return false;
            desk.render(reinterpret_cast<float*>(to), full - waits, f.nChannels, f.nSamplesPerSec, when);
            written += full - waits;
            return SUCCEEDED(sink->ReleaseBuffer(full - waits, 0));
        };
        if (!fill() || FAILED(client->Start())) return false;
        LOGI("Switch clicks: own output, %u Hz, %u channels, step %.1f ms, stream latency %.1f ms", unsigned(f.nSamplesPerSec), unsigned(f.nChannels),
             1000. * step / f.nSamplesPerSec, double(behind) / 1e4);
        desk.runs(true);
        uint64_t looked = GetTickCount64();
        for (bool good = true; good && asked();) {
            const HANDLE both[]{stop, turn.h};
            const auto w = WaitForMultipleObjects(2, both, FALSE, 500);
            if (w == WAIT_OBJECT_0) break;
            good = w == WAIT_OBJECT_0 + 1 && fill();
            if (const auto now = GetTickCount64(); now - looked > 2000 && desk.still()) {
                looked = now;
                good = good && name(usual(all).Get()) == id;       // the game goes to the new one as well
            }
        }
        desk.runs(false);
        client->Stop();
        return true;
    }
    void run() {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        // The priority that Windows has for sound. Without it the thread works, too.
        if (const auto lib = LoadLibraryExW(L"avrt.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            DWORD task = 0;
            if (const auto set = reinterpret_cast<HANDLE(WINAPI*)(LPCWSTR, LPDWORD)>(reinterpret_cast<void*>(GetProcAddress(lib, "AvSetMmThreadCharacteristicsW")))) set(L"Pro Audio", &task);
        }
        {
            Ptr<IMMDeviceEnumerator> all;
            if (com && SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all)))) {
                for (DWORD wait = 0; WaitForSingleObject(stop, wait) == WAIT_TIMEOUT;) {
                    wait = 200;
                    if (!asked()) continue;
                    const bool played = play(all.Get());
                    if (!played && ++tries <= 3) LOGW("Switch clicks: no output of our own%s", tries == 3 ? "; tried again now and then" : "");
                    if (!played) wait = tries < 10 ? 1000 : 10000;
                }
            } else LOGW("Switch clicks: no list of the devices; the game's sound engine plays them");
        }
        if (com) CoUninitialize();
    }
public:
    // With every picture in which the cabin can be heard.
    void want() {
        wanted = GetTickCount64();
        if (thread.joinable() || !desk.has()) return;
        if (!stop) stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stop) return;
        ResetEvent(stop);
        thread = std::thread([this] { run(); });
    }
    // The MOD goes, the game goes on.
    void close() {
        if (!thread.joinable()) return;
        SetEvent(stop);
        thread.join();
    }
};
// Never destroyed: at the end of the game its thread is gone before anything of this could be.
[[nodiscard]] inline Device& device() {
    static auto* one = new Device;
    return *one;
}
}  // namespace ac6::clicksound
