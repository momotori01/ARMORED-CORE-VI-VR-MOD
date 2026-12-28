#pragma once
// The AC of another pilot is thrown here when its strain gauge is full at its owner's. build/tmp/ws-coop/friend/REST.md, 1.
//
// No hit counts for that AC in this world (coopfire::Shell), so the game never begins the reaction to a full gauge for
// it here: it stands and only the gauge over it shows what happened. Its owner's PC sends the mark the game sets for
// as long as that reaction plays (Strain::full). When the mark comes, the game's own reaction is begun here by the
// game's own function, as for an enemy that a friend has thrown (coopfoes::Reactions: a hit without damage and strain
// that names the reaction, given behind the last stage of that AC's update). The game then plays the motion, sets the
// mark itself, refuses and takes the pilot's requests as its state table says, and ends it.
//
// Until the reaction has begun the mark of the AC here is left as the game has it: Reactions gives nothing to an AC
// that staggers already, and the mark is what it looks at.
//
// Pure but for the memory it is given: the mark is read, nothing is written here.
#include "coop_partner_aim.hpp"

namespace ac6::cooppartner {
class Stun {
public:
    // Begins the reaction of the game on that AC at the end of its update; (x, z) is the way the hit goes, of length 1.
    // False: not now. On the game's thread.
    using Begin = bool (*)(const mem::Memory&, uintptr_t chr, uint64_t handle, float x, float z);
    static constexpr uint64_t kTries = 300;                     // ms after the mark came in which a refusal is asked again
    static constexpr uint64_t kWait = 1300;                     // ms the mark here is left to the game: two tries of Reactions, 500 ms apart
    unsigned begun{}, refused{};                                // how often it was asked for and taken; and not taken

    // Once per update of the AC, on the game's thread, before its strain is written. `told` is what its owner sent for the
    // moment that is shown, `up` false for a wreck, `yaw` its heading there. What is to be written.
    [[nodiscard]] Strain step(const mem::Memory& m, uintptr_t chr, uint64_t handle, const Strain& told, bool up, float yaw, Begin begin, uint64_t now) noexcept {
        if (!up || !begin || !handle) { silent(); return told; }
        const bool full = told.full == 1;
        // The first that is seen of it may be the middle of a reaction: nothing is begun then.
        const bool came = known && full && !was;
        known = true;
        was = full;
        if (came) { since = now; waits = asks = true; }
        if (!full || now - since > kWait) waits = asks = false;
        if (!waits) return told;
        uint8_t own{};
        const auto gauge = mem::module(m, chr, coopfire::off::Mod_Damage);
        if (!gauge || !mem::get(m, gauge + off::Gauge_Full, own)) { waits = asks = false; return told; }
        if (own) { waits = asks = false; return told; }         // the game has begun it, or the AC was thrown here by itself
        if (asks && now - since > kTries) asks = false;
        if (asks && std::isfinite(yaw)) {
            // From the front: who threw it there is not known here.
            if (begin(m, chr, handle, -std::sin(yaw), -std::cos(yaw))) { asks = false; ++begun; }
            else ++refused;
        }
        Strain s = told;
        s.full = 0;
        return s;
    }
    // Nothing is shown of that pilot, or the AC is a wreck.
    void silent() noexcept { known = was = waits = asks = false; }
    void forget() noexcept { silent(); }
private:
    bool known{}, was{}, waits{}, asks{};
    uint64_t since{};
};
}  // namespace ac6::cooppartner
