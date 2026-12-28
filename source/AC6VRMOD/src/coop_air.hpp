#pragma once
// A sortie with friends, seen from the own cabin: shutdown and restart, the voice, and the pause menu that does not
// stop the world. docs/coop_game_link.md chapters 6, 6b and 7. Off as long as nobody else is in the mission.
//
// Present thread: step() once per frame, voice() for every pair of eyes. The game's thread: update() through the one
// observer of ac6_strafe.hpp, see attach().
#include "ac6_downed_trial.hpp"
#include "coop_guide_windows.hpp"
#include "coop_origin.hpp"
#include "coop_pause_native.hpp"
#include "coop_squad_down.hpp"
#include "coop_voice_feed.hpp"

namespace ac6 {
class CoopAir {
public:
    explicit CoopAir(VoiceExchange& exchange = voiceExchange()) : radio(exchange) {}
    // What the cabin shows: Cockpit::Reboot.
    // `lost`: the whole squad lies there, and the mission is lost: dark until the next world. `obeys`: what comes then is the host's to choose.
    struct Cabin { bool active{}, ready{}, queued{}; float progress{}, press{}; bool lost{}, obeys{}; };
    // `load`: another number after every load. `company`: how many friends are in this mission. `hands`: both hands of
    // the pair of eyes that was shown last, while the cabin is dark.
    // `kept`: this PC does not end the mission by itself. A guest's: when all of them are down only the host's game loses it and asks its
    // pilot what now. The game stops the world behind that question, and a PC with a question of its own could not follow the host's
    // answer. So the guest lies there, in the dark and without a control, until the answer is done here as well: a new try by
    // coop_catch_up.hpp, the garage by coop_home.hpp.
    Cabin step(const mem::Memory& m, int64_t nowNs, uint64_t load, unsigned company, const coopdown::Friends& friends,
               const std::optional<RestartHands>& hands, const coopdown::PadRestart::Pad& pad = {}, bool kept = false) {
        // A full meter stays when the last friend is gone: this AC still waits for its starter.
        if (wiped != load) wiped = 0;
        desk.fly(company || full == load || wiped == load ? load : 0, load);
        const auto own = desk.view();
        const auto s = rescue.step(nowNs, own, friends);
        full = own.down && s.standby.ready ? load : 0;
        if (s.lost) wiped = load;
        else if (own.down && s.standby.inRange) wiped = 0;     // one was up after all, and stands beside him
        if (wiped && own.down && !kept) desk.giveUp(own.shutdown);
        led = wiped && own.down && kept;
        const auto key = seat.step(hands, own.down ? own.shutdown : 0, s.standby.ready);
        const bool button = padSeat.step(pad, own.down ? own.shutdown : 0, s.standby.ready);
        if (!own.down) queued = false;
        else if (key.pressed || button) { queued = true; desk.restart(own.shutdown); }
        shutWindows = guide.step(m, company != 0);
        runs = menu.step(m, company != 0 || begins);
        return {own.down && !wiped, s.standby.ready, queued, s.standby.progress, key.press, wiped != 0, led};
    }
    // The starter without a hand, for a check on one PC without a headset.
    void press() { if (const auto own = desk.view(); own.down) { queued = true; desk.restart(own.shutdown); } }
    // The mission is asked to begin again (coop_first.hpp). That is done in the update of the own AC, which a pause menu would stop.
    void begin(bool on) noexcept { begins = on; }
    [[nodiscard]] coopdown::SquadDown::View own() const noexcept { return desk.view(); }
    [[nodiscard]] bool fell() const noexcept { return wiped != 0; }          // the whole squad, in this world
    [[nodiscard]] bool obeys() const noexcept { return led; }                // and the host chooses for this PC
    [[nodiscard]] bool worldRuns() const noexcept { return runs; }  // the menu stands and the world goes on
    [[nodiscard]] unsigned windowsShut() const noexcept { return shutWindows; }   // that would stop the world of this PC alone
    // The pilots who can be heard: the others in the same mission of the squad `room`. For the pair of `time`, before
    // its first eye. Nobody there: the radio is off.
    bool voice(uint64_t self, uint64_t room, int32_t mission, std::span<const uint64_t> others, int64_t time,
               const std::optional<VoiceSquad::Sample>& health) {
        VoiceRoom r{self, room, mission > 0 ? uint64_t(mission) : 0};
        r.lobby = room;
        r.air = VoiceRoom::wholeLobby;         // heard in the garage, too
        for (const auto id : others) if (r.count < r.peers.size()) r.peers[r.count++] = id;
        const auto v = desk.view();
        last = r;
        return radio.publish(r, time, v.down || wiped, v.shutdown, health ? health->actorId : 0, health);
    }
    void silence(int64_t time = 0) {
        // The last one has left while the own AC still lies there: the cabin has to go on knowing it, for its darkness
        // and for the starter. A room without anybody: no microphone and no packet (VoiceRadio::start).
        if (const auto v = desk.view(); time && (v.down || wiped) && last.session) {
            last.count = 0;
            last.peers = {};
            if (radio.publish(last, time, true, v.shutdown)) return;
        }
        last = {};
        radio.stop();
    }
    coopdown::SquadDown desk;
private:
    coopdown::Rescue rescue;
    coopdown::SeatRestart seat;
    coopdown::PadRestart padSeat;
    cooppause::WorldRuns menu;
    coopguide::ShutWindows guide;
    VoiceAir radio;
    VoiceRoom last{};                                          // the last squad that could be heard
    bool queued{}, runs{}, begins{};
    unsigned shutWindows{};
    uint64_t full{};                                           // READY in this load, 0 = not
    uint64_t wiped{};                                          // the load in which everybody was down, 0 = not
    bool led{};
};
inline CoopAir& coopAir() { static CoopAir a; return a; }

// What else has to be done on the game's thread, in the update of the own AC: making ACs, enemies, and the way home.
inline std::array<std::atomic<void (*)()>, 4> coopGameWork{};
inline std::atomic<void (*)()> coopGarageWork{};               // the same where the player does not drive it: the garage

namespace coopairdetail {
// The game is above us here, and strafe::apply is noexcept: what fails (memory) is over with this update.
inline void run(const std::atomic<void (*)()>& work) noexcept {
    try {
        if (const auto call = work.load(std::memory_order_acquire)) call();
    } catch (...) {}
}
inline std::atomic<void (*)()> choiceTest{};   // AC6VR_TEST_CHOICE only (choice_test.hpp)
inline void doWork() noexcept { for (const auto& work : coopGameWork) run(work); run(choiceTest); }
inline void onUpdate(uintptr_t player, uintptr_t ctrl) try {
    auto& desk = coopAir().desk;
    const auto& m = mem::process();
    if (!mem::padDriven(m, ctrl).value_or(false)) { desk.leave(); run(coopGarageWork); return; }  // garage, demos
    if (!coopplace::moves(m)) doWork();                        // places mean nothing until the game has moved its origin
    static body::Reader reader;
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const auto body = desk.busy() ? downed::detail::bodyOf(m, reader) : downed::Body{{NAN, NAN, NAN}, {}, {}, {}};
    for (const auto& b : desk.update(m, player, body, now)) (void)downed::spawn(m, b);
} catch (...) {}
}
// After ac6::strafe::install(). False: a test run has the observer, or this is another version of the game.
inline bool attachCoopAir() noexcept {
    static const bool on = [] {
        void (*nobody)(uintptr_t, uintptr_t) = nullptr;
        (void)coopAir();
        return downed::supported(mem::process()) && strafe::state().observer.compare_exchange_strong(nobody, &coopairdetail::onUpdate);
    }();
    return on;
}
}  // namespace ac6
