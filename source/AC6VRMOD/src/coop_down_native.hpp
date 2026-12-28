#pragma once
// Shot down and up again in a co-op sortie, on the running game (AC6 1.09.0.0). docs/coop_game_link.md chapter 6.
//
//   OwnDown      the own AC. Holds the game's "is not destroyed" bit, so that the game stops AP at 1; that is this
//                pilot's shutdown. A restart the host confirmed writes half of the maximum AP and lets it get up.
//   PartnerDown  another pilot's AC in this world. Its owner's PC decides its AP: the bit is held here for as long
//                as it exists, and the AP the owner sent is written.
//
// The motions of the pose would destroy the AC by themselves: coop_deathmark.hpp keeps that mark away as long as the bit
// is held. Without it there is no pose.
//
// The pose, smoke and sparks are ac6_downed.hpp, the AP and the bit coop_revive_memory.hpp, the five seconds beside
// a friend coop_reboot.hpp, the requests that are taken away while it is down coop_partner_native.hpp. This only
// decides and calls them. Call it on the game thread, once per update of the
// character. A solo sortie never gets here, so the game's own destruction stays as it is.
#include "ac6_downed.hpp"
#include "coop_deathmark.hpp"
#include "coop_partner_native.hpp"
#include "coop_reboot.hpp"
#include "coop_revive_memory.hpp"

namespace ac6::coopdown {
// The requests that use a weapon: all of the game's table of them (exe+0x4CAFE74). A hand or a shoulder each, held and
// pressed: 20 to 27. Three more with a weapon of their own: 19 63, 52 14, 51 29. Not among them: moving, reloading (30 to
// 33) and the repair kit (37).
inline constexpr uint64_t kAttacks = 0xFFull << 20 | 1ull << 19 | 1ull << 63 | 1ull << 52 | 1ull << 14 | 1ull << 51 | 1ull << 29;
[[nodiscard]] inline bool attacks(const cooppartner::Intent& i) noexcept { return (i.request[0] & kAttacks) != 0; }

// The moment of getting up. After a restart the cabin is black for 1.2 s, the picture comes from 1.8 s on, and the controls
// answer at 3.2 s: an AC that got up at once would stand before its pilot sees anything. So it lies a while longer, on
// every PC alike, and it cannot be hurt before its pilot can do something about it.
class Rest {
public:
    static constexpr double kLies = 2.6, kHelpless = 3.2;      // seconds after the restart
    static constexpr double kUnseen = 6.2;                     // the enemies choose it again: 3 s after the controls answer, or at once when it shoots
    void step(uintptr_t chr, bool down, double now) noexcept {
        if (chr != actor || now < last) { *this = Rest{}; actor = chr; }   // another AC stands
        last = now;
        if (down) { since = now; fell = true; fired = false; }
        gone = fell ? now - since : kNever;
    }
    [[nodiscard]] double after() const noexcept { return gone; }   // seconds since the restart; 0 = is down, very many = was not
    [[nodiscard]] bool lies() const noexcept { return gone < kLies; }
    [[nodiscard]] bool helpless() const noexcept { return gone < kHelpless; }
    [[nodiscard]] bool unseen() const noexcept { return !fired && gone < kUnseen; }
    void fires() noexcept { fired |= !helpless(); }            // what it asks for before that does nothing
private:
    static constexpr double kNever = 1e9;
    uintptr_t actor{};
    double last{}, since{}, gone{kNever};
    bool fell{}, fired{};
};

class OwnDown {
public:
    struct Input {
        uint64_t sortie{};     // the co-op sortie that runs, 0 = none
        uint64_t restarted{};  // the shutdown number whose restart the host confirmed, 0 = none
        downed::Body body{};
        double now{};          // seconds
    };
    struct Step {
        bool down{}, wentDown{}, gotUp{};                      // gotUp: restarted in this update
        bool lies{}, helpless{};                               // down, or just restarted: Rest
        uint64_t shutdown{};   // counts this pilot's shutdowns in this sortie, from 1 (CoopSession counts the same)
        int32_t ap{}, apMax{};
        downed::Bursts bursts;
    };
    // `chr` is the own AC, or 0 while there is none (a load).
    Step step(const mem::Memory& m, uintptr_t chr, const Input& in) noexcept {
        // Another AC, or none: the old one went with its map, and its memory may be something else by now. Nothing is
        // written there. A new one after a checkpoint stands with its own AP.
        if (chr != own) {
            survive = {};
            mark = {};
            own = chr;
            isDown = false;
        }
        if (in.sortie != sortie) {
            release(m);
            restore.reset();
            actor = downed::Actor{};
            rest = {};
            isDown = false;
            number = 0;
            sortie = in.sortie;
        }
        Step out;
        if (!sortie) return out;
        const bool held = survive.hold(m, chr, true, true), pose = mark.hold(m, chr, rest.unseen());
        const auto ap = held ? revive::read(m, chr) : std::nullopt;
        if (ap) {
            out.ap = ap->now;
            out.apMax = ap->max;
            if (!isDown && downed::down(ap->now, true)) {
                isDown = true;
                out.wentDown = true;
                ++number;
            }
            // A wreck is not repaired: neither a kit nor a refill of the game counts before the restart.
            const auto data = mem::module(m, chr, mem::off::Mod_Data);
            if (isDown && ap->now > 1 && data && mem::put<int32_t>(m, data + revive::off::Data_Hp, 1)) out.ap = 1;
            if (isDown && in.restarted == number) {
                restore.request(number);
                const auto r = restore.apply(m, chr);
                if (r != revive::Restore::Result::Waiting) {
                    isDown = false;
                    out.gotUp = true;
                    if (const auto now = revive::read(m, chr)) out.ap = now->now;
                }
            }
        }
        out.down = isDown;
        out.shutdown = number;
        rest.step(chr, isDown, in.now);
        if (rest.unseen() && !rest.helpless()) if (const auto asked = cooppartner::intent(m, chr); asked && attacks(*asked)) rest.fires();
        out.lies = rest.lies();
        out.helpless = rest.helpless();
        // The machine does nothing its pilot asks for. The call comes right after the game's decision of this update.
        if (chr && out.lies) (void)cooppartner::ask(m, cooppartner::controls(m, chr), {});
        if (chr) out.bursts = actor.step(m, chr, out.lies && pose, in.body, in.now).bursts;
        return out;
    }
    // Restarted, but not on its feet yet: the motions it lies in would still destroy it without the bit and the mark.
    [[nodiscard]] bool rises() const noexcept { return !isDown && (rest.helpless() || actor.phase() != downed::Pose::Phase::up); }
    // The add-on goes away while the AC is there, or gives it up: what keeps it goes, too.
    void release(const mem::Memory& m) noexcept { survive.release(m); mark.release(m); }
private:
    revive::Survive survive;
    DeathMark mark;
    revive::Restore restore;
    downed::Actor actor;
    Rest rest;
    uint64_t sortie{}, number{};
    uintptr_t own{};
    bool isDown{};
};

class PartnerDown {
public:
    struct Told { int32_t ap{}; bool down{}, attacks{}; };  // from the owner's PC
    // False while the character cannot be read.
    bool step(const mem::Memory& m, uintptr_t chr, const Told& told, const downed::Body& body, double now, downed::Bursts& bursts) noexcept {
        bursts = {};
        if (chr != own) { survive = {}; mark = {}; own = chr; }
        rest.step(chr, told.down, now);
        if (told.attacks) rest.fires();
        const auto ap = survive.hold(m, chr, true, true) ? revive::read(m, chr) : std::nullopt;
        if (!ap) return false;
        const bool pose = mark.hold(m, chr, rest.unseen());
        const auto want = told.down ? 1 : std::clamp(told.ap, 1, ap->max);
        const auto data = mem::module(m, chr, mem::off::Mod_Data);
        if (ap->now != want && !(data && mem::put(m, data + revive::off::Data_Hp, want))) return false;
        bursts = actor.step(m, chr, rest.lies() && pose, body, now).bursts;
        return true;
    }
    // Down, or just restarted: it does nothing.
    [[nodiscard]] bool lies() const noexcept { return rest.lies(); }
private:
    revive::Survive survive;
    DeathMark mark;
    downed::Actor actor;
    Rest rest;
    uintptr_t own{};
};

// The friend beside the wreck, from the positions in this world. Metres; nothing for an unreadable one.
[[nodiscard]] inline std::optional<float> between(const mem::Memory& m, uintptr_t a, uintptr_t b) noexcept {
    mem::Vec3 p[2];
    for (int i = 0; i < 2; ++i) {
        const auto body = mem::module(m, i ? b : a, mem::off::Mod_Physics);
        if (!body || !mem::get(m, body + mem::off::Phys_Position, p[i])) return {};
    }
    const auto d = std::hypot(p[0].x - p[1].x, p[0].y - p[1].y, p[0].z - p[1].z);
    return std::isfinite(d) ? std::optional(float(d)) : std::nullopt;
}
}  // namespace ac6::coopdown
