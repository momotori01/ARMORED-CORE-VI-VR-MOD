#pragma once
// The own AC shot down with friends in the same mission: from the shutdown to the restart. docs/coop_game_link.md
// chapter 6.
//
//   SquadDown    between the threads. The present thread says whether friends are here, that the pilot has pressed the
//                starter, or that nobody can help any more; the game's thread does it (OwnDown).
//   Rescue       present thread: REBOOT STANDBY nn % from the distance of the nearest friend who is up, and the end if
//                there is none left.
//   SeatRestart  present thread: the stroke of a finger on the starter of the dark cabin.
//
// Every PC decides about its own AC and tells the others its AP (coop_partner_stream.hpp). No packet can shoot
// anybody down or start anybody again.
#include "coop_down_native.hpp"
#include "coop_restart_hands.hpp"
#include "coop_strain_part.hpp"

namespace ac6::coopdown {
// The game's own way out (exe+0x739670): AP 0, and the mark that every update of a character asks for (exe+0x746B30).
// AP 0 alone does nothing to an AC that is updated in full, as the own one is; only the short update of those far away
// (exe+0x7566A0) looks at AP. False: it is destroyed already, or cannot be read.
inline bool destroy(const mem::Memory& m, uintptr_t chr) noexcept {
    constexpr uint32_t Chr_Marks = 0x366, Ctrl_State = 0xC8, State_Bits = 0x28;   // bit 0 each: is to be, is destroyed
    const auto data = mem::module(m, chr, mem::off::Mod_Data);
    const auto ctrl = mem::ptr(m, chr + mem::off::Chr_ChrCtrl), state = ctrl ? mem::ptr(m, ctrl + Ctrl_State) : 0;
    uint32_t bits{};
    uint8_t marks{};
    if (!data || !state || !mem::get(m, state + State_Bits, bits) || (bits & 1) || !mem::get(m, chr + Chr_Marks, marks)) return false;
    return mem::put<int32_t>(m, data + revive::off::Data_Hp, 0) && mem::put(m, chr + Chr_Marks, uint8_t(marks | 1));
}

class SquadDown {
public:
    struct View {
        bool down{};
        uint64_t shutdown{};                                   // counts the own shutdowns of this program, only grows
        bool operator==(const View&) const = default;
    };
    // Present thread. A number for this stay with friends; 0 = alone, and the game's own rules count.
    // `load`: another number after every load, also for who flies alone.
    void fly(uint64_t stay, uint64_t load = 0) noexcept {
        map.store(load, std::memory_order_relaxed);
        sortie.store(stay, std::memory_order_release);
    }
    void restart(uint64_t shutdown) noexcept { up.store(shutdown, std::memory_order_release); }
    void giveUp(uint64_t shutdown) noexcept { lost.store(shutdown, std::memory_order_release); }
    [[nodiscard]] View view() const noexcept {
        const auto v = shown.load(std::memory_order_acquire);
        // After a load nobody lies there, also before the first update of the new AC.
        return {(v & 1) != 0 && lay.load(std::memory_order_relaxed) == map.load(std::memory_order_relaxed), v >> 1};
    }
    // Any thread, for a hit on the AC with this part (module 0xA0, which takes the hits). True: that one is the own AC and
    // lies there, or has just been restarted. The hit may be shown; it must not be worked out. The AP would stay at 1 without this, but the strain would
    // fill, and the AC would stagger, jerk and be thrown out of its pose, and away from the friend beside it. The table of
    // the part itself is left alone, unlike with coopfire::Shell: the gauges of the cabin know the part by it (ac6_vitals.hpp).
    [[nodiscard]] bool spares(const mem::Memory& m, uintptr_t part) const noexcept {
        constexpr uint32_t Part_Owner = 8;
        return part && still.load(std::memory_order_acquire) == part && mem::ptr(m, part + Part_Owner) == lying.load(std::memory_order_relaxed);
    }
    // Test runs: the next update leaves the AC with the AP that the game writes when it is shot down under the bit.
    void shoot() noexcept { shot.store(true, std::memory_order_release); }
    // The game's thread. There is something to do, so the places of smoke and sparks are worth reading.
    [[nodiscard]] bool busy() const noexcept { return isDown || still.load(std::memory_order_relaxed) != 0 || sortie.load(std::memory_order_acquire) != 0; }
    // The game's thread, in the update of the own AC after its controller has decided.
    downed::Bursts update(const mem::Memory& m, uintptr_t chr, const downed::Body& body, double now) noexcept {
        const auto stay = sortie.load(std::memory_order_acquire), at = map.load(std::memory_order_relaxed);
        const bool rises = chr == seen && at == flown && !over && own.rises();
        // Another AC, or the same place after a load: what was true of the last one is over, and this one is not
        // destroyed for it.
        if (chr != seen || at != flown) { seen = chr; flown = at; over = isDown = false; }
        if (isDown && (!stay || lost.load(std::memory_order_acquire) == total)) {
            // The end: the bit is taken back, and the game destroys the AC as it does alone.
            own.release(m);
            (void)destroy(m, chr);
            over = true;
        }
        if (stay && !over && shot.exchange(false)) {
            const auto data = mem::module(m, chr, mem::off::Mod_Data);
            if (data) (void)mem::put<int32_t>(m, data + revive::off::Data_Hp, 1);
        }
        const uint64_t again = isDown && up.load(std::memory_order_acquire) == total ? inner : 0;
        // The last friend may go in the moment of the restart: it is kept until it stands.
        if (stay) held = stay;
        const auto s = own.step(m, chr, {over ? 0 : stay ? stay : rises ? held : 0, again, body, now});
        if (s.wentDown) { ++total; inner = s.shutdown; }
        isDown = s.down;
        lying.store(s.helpless ? chr : 0, std::memory_order_relaxed);
        still.store(s.helpless ? mem::module(m, chr, coopfoes::off::Mod_Strain) : 0, std::memory_order_release);
        lay.store(at, std::memory_order_relaxed);
        shown.store(total << 1 | (isDown ? 1 : 0), std::memory_order_release);
        return s.bursts;
    }
    // The game's thread, while nobody drives an AC. After another load who lay there is not down any more; a film in
    // the middle of a mission changes nothing.
    void leave() noexcept {
        const auto at = map.load(std::memory_order_acquire);
        if (at == flown) return;
        flown = at;
        isDown = over = false;
        seen = 0;
        still.store(0, std::memory_order_release);
        shown.store(total << 1, std::memory_order_release);
    }
private:
    std::atomic<uint64_t> sortie{}, map{}, up{}, lost{}, shown{};
    std::atomic<uint64_t> lay{};                               // the load of what `shown` says
    std::atomic<uintptr_t> still{}, lying{};                   // the part that takes the hits of the AC that lies there, and that AC
    std::atomic<bool> shot{};
    OwnDown own;                                               // from here on the game's thread
    uint64_t total{}, inner{}, flown{}, held{};                // held: the last stay with friends
    uintptr_t seen{};
    bool isDown{}, over{};
};

// Who could help: friends who are up in this mission, and the nearest of them.
struct Friends {
    unsigned up{};
    std::optional<RebootStandby::Ally> nearest;
};
// At 100 % the AC waits for its pilot, however long that takes: nothing starts it by itself (BACKLOG 161), and nobody else waits for it.
// Who is down does not count as up for the others, so they lose the mission after kAlone; what ends it for all, and the way home
// without the host, take a pilot who lies there with them (tests/coop_campaign.cpp).
class Rescue {
public:
    static constexpr int64_t kSecond = 1'000'000'000;
    static constexpr int64_t kAlone = 5 * kSecond;             // everybody is down: the mission is lost
    struct Step {
        RebootStandby::View standby;
        bool lost{};                                           // give up
    };
    Step step(int64_t nowNs, SquadDown::View own, const Friends& f) {
        Step s;
        s.standby = meter.step(nowNs, own.down ? own.shutdown : 0, f.nearest);
        if (!own.down) { alone = 0; return s; }
        if (f.up || s.standby.ready) alone = 0; else if (!alone) alone = nowNs;
        s.lost = alone && nowNs - alone >= kAlone;
        return s;
    }
private:
    RebootStandby meter;
    int64_t alone{};
};

// The eight switches of the cabin stay up when the AC goes down (BACKLOG 146): one that was not up yet is raised at any time.
// From 100 % on the starter alone is left, and it answers only with all eight up. Here is the starter, nothing else.
class SeatRestart {
public:
    struct Step { float press{}; bool pressed{}; };
    // `pair`: both hands in the seat of the pair of eyes that was just shown (Display::restartInput).
    Step step(const std::optional<RestartHands>& pair, uint64_t shutdown, bool ready) {
        if (!pair || !shutdown || pair->shutdown != shutdown || pair->when <= 0) { keys.reset(); last = 0; return {}; }
        if (pair->when == last) return {keys.travel[Ignition::Starter], false};
        const auto dt = pair->when - last;
        const bool first = !last || dt < 0 || dt > 200'000'000;
        last = pair->when;
        if (first) { keys.reset(); return {}; }
        GlovePose hands[2]{};
        for (int i = 0; i < 2; ++i) {
            hands[i].basis = pair->hands[i].basis;
            hands[i].index = pair->hands[i].index;
            hands[i].visible = !pair->hands[i].unseen;
        }
        for (int k = 0; k < Ignition::switches; ++k) keys.travel[k] = 1;  // no finger is taken by a switch in here
        keys.startEnabled = ready && pair->switches;
        keys.update(hands, float(dt) * 1e-9f);
        if (!keys.powered) return {keys.travel[Ignition::Starter], false};
        keys.reset();
        return {1, true};
    }
private:
    Ignition keys;
    int64_t last{};
};

// The same without a hand on the starter, with a cabin and without one: the A button of the gamepad, or Z on the keyboard. Only a press
// that begins at 100 % counts, so that nobody starts by a button that was already down, or that has just closed a menu.
// The A of a VR controller is none of these while a cabin stands: Display::pad() gives of them nothing but the menu then.
class PadRestart {
public:
    static constexpr int kA = 0x1000;                          // XINPUT_GAMEPAD_A
    struct Pad {
        int held = -1;                                         // padHeld(): the buttons that the game read, below 0 = none
        bool free{};                                           // no menu that takes the button itself
        int key = -1;                                          // Z: 1 down, 0 up, below 0 = the game's window is not in front
    };
    bool step(const Pad& pad, uint64_t shutdown, bool ready) noexcept {
        if (shutdown != seen) { seen = shutdown; armed[0] = armed[1] = false; }
        const int is[2]{pad.held < 0 ? -1 : pad.held & kA, pad.key};
        bool pressed = false;
        for (int i = 0; i < 2; ++i) {
            const bool counts = pad.free && is[i] >= 0 && shutdown && ready;
            pressed |= counts && armed[i] && is[i];
            armed[i] = counts && !is[i];
        }
        return pressed;
    }
private:
    uint64_t seen{};
    bool armed[2]{};
};
}  // namespace ac6::coopdown
