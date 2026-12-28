#pragma once
// How loud it is, once a second in the log, so that a noise that nobody expected can be placed afterwards: what this game gives out,
// what goes to the headphones in all, and how many sounds of the MOD were in it. Windows keeps these numbers for its own mixer
// (the peak of the last hundredth of a second, 0..1): nothing is recorded, nothing is listened to, no microphone is touched.
//
// `game` high: it came out of the game, or of a voice of a friend. `all` high alone: another program. Neither: it was made behind
// Windows, in the cable, the adapter or the headphones.
//
// AC6VR_SOUND_LEVEL=0: off.
#include <windows.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace ac6::soundlevel {
struct Peak { float all{}, game{}; bool known{}; };   // of the outputs that the game plays on
struct Line { float all{}, game{}, before{}; int reads{}; bool loud{}; };

// The peaks of a second, against the loudest second of the last half minute.
class Seconds {
public:
    static constexpr int kPast = 30;
    static constexpr float kJump = 4, kHeard = .02f;  // 12 dB above all of them, and not next to nothing
    std::optional<Line> add(const Peak& p, uint64_t now) {
        std::optional<Line> out;
        if (!begun || now < since) { since = now; begun = true; }
        else if (now - since >= 1000) {
            if (is.reads) {
                is.before = n ? *std::max_element(past, past + std::min(n, kPast)) : 0;
                is.loud = n >= 3 && is.all > kHeard && is.all > kJump * is.before;
                past[n++ % kPast] = is.all;
                if (n >= 2 * kPast) n -= kPast;
                out = is;
            }
            is = {};
            since = now;
        }
        if (p.known) {
            const auto fine = [](float v) { return std::isfinite(v) && v > 0 ? v : 0.f; };
            is.all = std::max(is.all, fine(p.all));
            is.game = std::max(is.game, fine(p.game));
            ++is.reads;
        }
        return out;
    }
private:
    Line is{};
    float past[kPast]{};
    int n{};
    uint64_t since{};
    bool begun{};
};

// The outputs on which this process plays. One thread, which has called CoInitializeEx.
class Meters {
    template <class T> using Com = Microsoft::WRL::ComPtr<T>;
    struct Out { Com<IAudioMeterInformation> all; std::vector<Com<IAudioMeterInformation>> mine; };
    std::vector<Out> outs;
public:
    size_t find(DWORD who = GetCurrentProcessId()) {
        outs.clear();
        Com<IMMDeviceEnumerator> list;
        Com<IMMDeviceCollection> devices;
        UINT n = 0;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&list))) ||
            FAILED(list->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)) || FAILED(devices->GetCount(&n))) return 0;
        for (UINT i = 0; i < n; ++i) {
            Com<IMMDevice> device;
            Com<IAudioSessionManager2> manager;
            Com<IAudioSessionEnumerator> sessions;
            int count = 0;
            Out out;
            if (FAILED(devices->Item(i, &device)) || FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, &manager)) ||
                FAILED(manager->GetSessionEnumerator(&sessions)) || FAILED(sessions->GetCount(&count))) continue;
            for (int k = 0; k < count; ++k) {
                Com<IAudioSessionControl> session;
                Com<IAudioSessionControl2> whose;
                Com<IAudioMeterInformation> meter;
                DWORD id = 0;
                if (SUCCEEDED(sessions->GetSession(k, &session)) && SUCCEEDED(session.As(&whose)) && SUCCEEDED(whose->GetProcessId(&id)) &&
                    id == who && SUCCEEDED(session.As(&meter))) out.mine.push_back(std::move(meter));
            }
            if (!out.mine.empty() && SUCCEEDED(device->Activate(__uuidof(IAudioMeterInformation), CLSCTX_ALL, nullptr, &out.all))) outs.push_back(std::move(out));
        }
        return outs.size();
    }
    Peak read() {
        Peak p;
        for (const auto& o : outs) {
            float v = 0;
            if (FAILED(o.all->GetPeakValue(&v))) { outs.clear(); return {}; }   // the output has gone: looked for again
            p.known = true;
            p.all = std::max(p.all, v);
            for (const auto& m : o.mine) if (SUCCEEDED(m->GetPeakValue(&v))) p.game = std::max(p.game, v);
        }
        return p;
    }
    [[nodiscard]] bool any() const { return !outs.empty(); }
};

// For the life of the process, on a thread of its own. tell: called once a second as long as there is an output.
template <class Tell> void follow(Tell tell) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
    Meters meters;
    Seconds seconds;
    uint64_t looked = 0;
    for (;; Sleep(10)) {                        // Windows has a new peak every hundredth of a second
        const uint64_t now = GetTickCount64();
        if (!looked || now - looked >= (meters.any() ? 30'000u : 3'000u)) { looked = now; meters.find(); }
        if (const auto line = seconds.add(meters.read(), now)) tell(*line);
    }
}
[[nodiscard]] inline bool wanted() {
    wchar_t v[3]{};
    return !(GetEnvironmentVariableW(L"AC6VR_SOUND_LEVEL", v, 3) == 1 && v[0] == L'0');
}
}  // namespace ac6::soundlevel
