#pragma once
// The sound of the cabin powering up at the starter button (docs/boot_sound.md). The game plays it itself: its sound engine
// (Wwise) is asked, by number, for one of the game's own sounds. Nothing of the game is copied or shipped, and the volume
// settings and the output device are the game's. armoredcore6.exe exports the functions under their names.
// The game mixes these sounds 14 to 25 dB below what is in its files, to lie under a scene: alone in the cabin they were
// lost under the hum of the place. So they are played louder, on this MOD's own object only.
//
// Always kChosen of kChoices, picked by the user by ear on 12-23. BOOT_SOUND= in AC6VR.cockpit.ini is from the time of the choice.
#include <windows.h>
#include "sound_gate.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <type_traits>

namespace ac6::boot {
// Play_<name> by its Wwise number. All of them are in banks that stay loaded from the title on, need no place in the world
// and start at once; how they were picked: docs/boot_sound.md.
// `gain`: 8 for the first choice, 10 dB above the hum of the training ground (measured 12-23) and still below full scale with
// every volume of the game at its highest; the others as loud as that one to the ear, by the levels in the game's files.
struct Choice { uint32_t event; const char* name; float gain; };
inline constexpr std::array<Choice, 5> kChoices{{
    {2947440078u, "p000230001", 6.f},    // 2.1 s: swells until the monitor is white, electronic tones while the view opens
    {784092717u, "v000003105", 2.5f},    // 2.7 s: a chord that rises and dies away
    {4248634339u, "f000001008", 16.f},   // 3.1 s: a hard start, then a held tone; the game takes all that is high out of it
    {2947440077u, "p000230002", 8.f},    // 2.5 s: the swell alone
    {1639226652u, "p000200000", 8.f},    // 5.0 s: three swells, longer than the monitor takes
}};
inline constexpr float kMostGain = 16.f;  // the engine takes no more
inline constexpr const char* kName = "BOOT_SOUND";
inline constexpr int kCount = 1 + int(kChoices.size());
inline constexpr int kChosen = 5;

// How Wwise numbers a name: FNV-1 of the lower case letters.
[[nodiscard]] constexpr uint32_t number(std::string_view event) noexcept {
    uint32_t h = 2166136261u;
    for (char c : event) h = h * 16777619u ^ uint8_t(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return h;
}
// Game parameters of the mixer, 0..1: the three volumes a sound effect goes through, and the pause, which takes these sounds away.
inline constexpr std::array<uint32_t, 3> kVolumes{number("MasterVolume"), number("InGameMasterVolume"), number("SEVolume")};
inline constexpr uint32_t kPause = number("IsPause");

// The part of Wwise 2021.1 used here, all of it safe to call from any thread. A test brings its own.
struct Engine {
    bool (*initialized)(){};
    int (*registerObject)(uint64_t, const char*){};
    int (*listeners)(uint64_t, uint64_t*, uint32_t&){};
    uint32_t (*post)(uint32_t event, uint64_t object, uint32_t flags, void* callback, void* cookie, uint32_t, void*, uint32_t){};
    void (*stop)(uint32_t playing, int32_t fadeMs, int curve){};
    uint32_t (*eventOf)(uint32_t playing){};  // 0 once it has ended
    // Without these the sound still plays, at the game's own level.
    int (*defaultListeners)(uint64_t object){};
    int (*gain)(uint64_t object, uint64_t listener, float){};
    int (*parameter)(uint32_t id, uint64_t object, uint32_t playing, float& value, int& scope){};
    [[nodiscard]] bool usable() const { return initialized && registerObject && listeners && post && stop && eventOf; }
    [[nodiscard]] static Engine of(HMODULE exe) {
        Engine e;
        const auto find = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(exe, name)));
        };
        find(e.initialized, "?IsInitialized@SoundEngine@AK@@YA_NXZ");
        find(e.registerObject, "?RegisterGameObj@SoundEngine@AK@@YA?AW4AKRESULT@@_KPEBD@Z");
        find(e.listeners, "?GetListeners@Query@SoundEngine@AK@@YA?AW4AKRESULT@@_KPEA_KAEAK@Z");
        find(e.post, "?PostEvent@SoundEngine@AK@@YAKK_KKP6AXW4AkCallbackType@@PEAUAkCallbackInfo@@@ZPEAXKPEAUAkExternalSourceInfo@@K@Z");
        find(e.stop, "?StopPlayingID@SoundEngine@AK@@YAXKJW4AkCurveInterpolation@@@Z");
        find(e.eventOf, "?GetEventIDFromPlayingID@Query@SoundEngine@AK@@YAKK@Z");
        find(e.defaultListeners, "?ResetListenersToDefault@SoundEngine@AK@@YA?AW4AKRESULT@@_K@Z");
        find(e.gain, "?SetGameObjectOutputBusVolume@SoundEngine@AK@@YA?AW4AKRESULT@@_K0M@Z");
        find(e.parameter, "?GetRTPCValue@Query@SoundEngine@AK@@YA?AW4AKRESULT@@K_KKAEAMAEAW4RTPCValue_type@123@@Z");
        return e;
    }
    // A parameter as it is for the whole game, `otherwise` if that cannot be read.
    [[nodiscard]] float whole(uint32_t id, float otherwise) const {
        float v = otherwise;
        int scope = 1;  // global
        return parameter && parameter(id, ~0ull, 0, v, scope) == 1 && v >= 0 && v <= 1 ? v : otherwise;
    }
};

class Player {
    // Of this MOD alone: the game's own objects have 32-bit numbers.
    static constexpr uint64_t kObject = 0xAC6'0000'B007ull;
    static constexpr uint64_t kLongestMs = 15000;
    std::mutex guard;
    Engine engine;
    soundgate::Gate gate;
    bool ended{};
    uint32_t playing{};
    uint64_t since{};  // the start of the sound
public:
    struct Said {
        enum What { Nothing, Silent, NoEngine, Refused, Started, Ended } what{};
        int choice{};
        uint32_t event{}, playing{}, listeners{};
        uint64_t ms{};
        float gain{}, volume{};  // `volume`: what the game's three settings leave, -1 if unknown
    };
    explicit Player(const Engine& e) : engine(e) {}
    [[nodiscard]] bool usable() const { return engine.usable(); }
    [[nodiscard]] const Engine& sound() const { return engine; }
    // While the game is paused its mixer takes these sounds down to a hundredth or to nothing.
    [[nodiscard]] bool muffled() const { return engine.usable() && engine.initialized() && engine.whole(kPause, 0) > 0; }
    // Once per press of the starter, or to let the player hear a choice. One at a time: the last one makes room.
    Said play(uint64_t now, int choice) {
        const std::lock_guard lock(guard);
        Said out{Said::Silent, choice};
        if (playing && !ended) engine.stop(playing, 80, 4);  // 4: a straight fade
        gate.gone(playing);
        playing = 0;
        since = now;
        if (choice <= 0 || choice >= kCount) return out;
        out.what = Said::NoEngine;
        if (!engine.usable() || !engine.initialized()) return out;
        out.what = Said::Refused;
        // It is heard through the game's default listener, as each of the game's own objects is.
        if (engine.registerObject(kObject, "AC6VR cabin") != 1) return out;  // each time: the game may have let go of all objects. Known already: nothing happens
        if (engine.listeners(kObject, nullptr, out.listeners) != 1) out.listeners = 0;
        out.event = kChoices[size_t(choice - 1)].event;
        out.volume = 1;
        for (const auto id : kVolumes) {
            const float v = engine.whole(id, -1);
            out.volume = v < 0 || out.volume < 0 ? -1 : out.volume * v;
        }
        // The gain is kept beside a copy of the object's listeners: they are taken anew each time, then all of them are set (~0).
        // The engine works through its orders in turn, so this counts from the first sample on.
        const bool settable = !engine.defaultListeners || engine.defaultListeners(kObject) == 1;
        const auto t = gate.post(engine, {soundgate::Kind::Start, false, out.event, kObject, kChoices[size_t(choice - 1)].gain}, now, settable);
        out.gain = t.gain;
        out.playing = playing = t.playing;
        ended = false;
        if (playing) out.what = Said::Started;
        return out;
    }
    // Every frame: tells once when the sound has ended, so that the log shows whether it was really played.
    Said watch(uint64_t now) {
        const std::lock_guard lock(guard);
        Said out;
        if (playing) gate.watch(engine, now);
        if (playing && !ended && (!engine.eventOf(playing) || now - since > kLongestMs)) {
            out = {Said::Ended, 0, 0, playing, 0, now - since};
            ended = true;
        }
        return out;
    }
};
inline Player& player() {
    static Player one{Engine::of(GetModuleHandleW(nullptr))};
    return one;
}
}  // namespace ac6::boot
