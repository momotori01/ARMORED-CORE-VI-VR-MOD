#pragma once
// What the lobby tells the voice, what the voice tells the lobby's list, and nothing else (AC6仕様.txt 329-331).
//
// LobbyVoice: who is in the lobby, how loud each of them is to be here, how loud the own voice goes out, and where
// everybody is. Written by the lobby (coop_lobby_room.hpp) once per presented frame, read by the voice whenever it
// likes, from any thread.
//
//  - Volumes and mutes are set in the lobby's list, are kept per person for as long as the game runs, and are the same
//    in the garage, in AC TEST and in a mission. In a mission nothing here changes them; the knob of the cabin is one
//    more factor for all of them together, and belongs to the voice.
//  - The own mute and COM, the switch of the cabin, are one switch with two handles, in the garage, in AC TEST and in a
//    mission: it closes the microphone and does nothing else. So are the MUTE of the lobby (lobbyMute) and the button of
//    the cabin: the others are not heard here (the player, 2026-12-24). speakInLobby() in addon.cpp keeps them the same.
//  - Everybody in the lobby hears everybody who speaks, wherever they are, also while a PC loads or shows a film.
//  - Tests and runs on one PC never open a microphone because of this: VoiceLoop::mode (voice_loop.hpp) is Quiet
//    before the first put().
//  - put() has to come with every presented frame, also while nothing changes: the voice goes by the time of the last
//    one. A very old one is no lobby (LobbyRadioOf::patience).
//
// LobbyEar: what really happens, for the lamps of the list. Written by the voice, once per presented frame.
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>

namespace ac6 {
struct LobbyVoice {
    using Id = uint64_t;                       // SteamID64
    static constexpr float loudest = 2, step = .1f;
    enum class Place : uint8_t {
        Garage,                                // every screen of the garage
        Test,                                  // the pilot's own AC TEST: a cabin, but what happens to it is not heard
        Mission                                // out with the lobby, from the moment the sortie is decided (before the
                                               // load) to the return: hits and a shutdown are heard on the voice
    };
    struct Pilot {
        Id id{};
        float volume{1};                       // 0..2 in steps of 0.1; 1 = as it comes
        bool muted{};
        Place place{Place::Garage};            // where that pilot is, by what its PC says
        bool operator==(const Pilot&) const = default;
    };
    Id self{}, room{};                         // room 0: in no lobby, the voice is off
    std::array<Pilot, 3> others{};             // the first `count`; the host first, the order does not jump
    unsigned count{};
    float send{1};                             // the own row: how loud the others get this pilot, 0..2
    bool sendMuted{};                          // nothing of the own voice leaves this PC: COM is off
    Place place{Place::Garage};
    int32_t mission{};                         // with Place::Mission: which one
    bool operator==(const LobbyVoice&) const = default;
};
struct LobbyEar {
    enum class Mic : uint8_t {
        Closed,                                // no lobby, or nobody else in it
        Muted,                                 // COM is off, or the own volume is 0
        Missing,                               // Windows gives none; the others are heard, and it is looked for
        Soon,                                  // opens in a moment, after the lamp and a short sound have said so
        Open                                   // the others can hear this pilot
    } mic{Mic::Closed};
    float own{};                               // how loud the own voice goes out now, 0..1, for a lamp
    std::array<float, 3> others{};             // the same of LobbyVoice::others, after their volume and mute
    bool listens{};                            // the others are heard here: SteamSquad::radio(listens, mission)
};
template <class T> class LobbyBox {
public:
    using Clock = std::chrono::steady_clock;
    struct Dated { T value; Clock::time_point at; };       // `at`: the epoch as long as nobody has written
    void put(const T& v) { const std::scoped_lock hold(lock); now = {v, Clock::now()}; }
    [[nodiscard]] T get() const { return dated().value; }
    [[nodiscard]] Dated dated() const { const std::scoped_lock hold(lock); return now; }
private:
    mutable std::mutex lock;
    Dated now{};
};
inline LobbyBox<LobbyVoice>& lobbyVoice() { static LobbyBox<LobbyVoice> box; return box; }
inline LobbyBox<LobbyEar>& lobbyEar() { static LobbyBox<LobbyEar> box; return box; }
// MUTE. To be read and written by anybody at any time.
inline std::atomic<bool>& lobbyMute() { static std::atomic<bool> on{}; return on; }
}  // namespace ac6
