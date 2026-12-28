#pragma once
// A shot-down AC on the ground: its pose, smoke and sparks, made of the game's own motions and effects
// (AC6 1.09.0.0). AC6仕様: "撃墜された機体はヒザを付く等、行動不能状態のゲーム内モーション姿勢。火花と煙も出ている".
//
// Nothing here decides when an AC is down or up again. The caller does (co-op), and passes it on every update.
// In a solo sortie nobody calls it, so the game's own destruction runs untouched. AP is not written here either
// (coop_revive_memory.hpp). While that one holds the NoDead bit the game stops AP at 1, never 0 (exe+0x82C6A0):
// the co-op entry is "AP <= 1 with the bit held", see down().
//
//   Pose     asks the character's event module (slot +0x58) for a motion, the way the game's scripts do
//            (exe+0x82D6C0): +0x28 int motion, +0x30 byte. The module hands it on once per update and sets -1 again.
//            Getting up is asked for one step further on (requestFading), so that it fades in from the pose on the ground.
//   Wreck    when and where smoke and sparks appear. Pure: time, seed and a few points of the body in, effects out.
//   spawn()  one effect at one place, the call the game's scripts use (exe+0x16242C0) and its release.
//
// Game thread only, inside the character's own update (ac6_strafe_hook.hpp). Unknown state = leave the game alone.
// Evidence: docs/downed_ac.md.
#include "ac6_mem.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace ac6::downed {

namespace rva {
    constexpr uint32_t EventVtable = 0x3806928;  // CSChrEventModule
    constexpr uint32_t InputVtable = 0x37FC628;  // CSCharaPrivateData (mem::off::Mod_PrivateData): what the state machine of the motions is asked for
    constexpr uint32_t EventUpdate = 0x082D310;  // void(module*): takes +0x28 once per update
    constexpr uint32_t EventPlay   = 0x082D6C0;  // void(module*, int motion, bool): the game's own way in
    constexpr uint32_t SfxManager  = 0x4E29820;  // CSSfxImp* (FD4Singleton static)
    constexpr uint32_t SfxCreate   = 0x16242C0;  // handle*(CSSfxImp*, handle* out, const int* effect, const float[12], int, int)
    constexpr uint32_t SfxRelease  = 0x2B4FCB0;  // void(handle*): drops our reference, the effect plays on
}
namespace off {
    constexpr uint32_t Mod_Owner     = 0x08;
    constexpr uint32_t Mod_Event     = 0x058;    // slot of the module table
    constexpr uint32_t Event_Motion  = 0x28;     // int, -1 = none
    constexpr uint32_t Event_Flag    = 0x30;     // byte beside it
    constexpr uint32_t Action_Motion = 0x3BCA0;  // int inside the module at Mod_AimTurn: the motion playing now
    constexpr uint32_t Action_States = 0x88;     // same module: -> +8 -> the file of the states (.bhv), whose i16 at States_Event is the one for "a motion by its number"
    constexpr uint32_t States_Event  = 0xA0;
    constexpr uint32_t Input_State   = 0x94;     // int, -1 = none: go to this state at the next update of the motions (exe+0x80FE1E takes it and clears it)
    constexpr uint32_t Input_Forced  = 0x99;     // byte beside it, 0xFF at rest. Not 0: whatever starts then starts without a fade (exe+0x80FE43, 0x811EC8)
    constexpr uint32_t Input_Motion  = 0xA8;     // int, -1 = none: the motion for the state above (exe+0x7BEC90)
    constexpr uint32_t Input_Flag    = 0xB4;     // byte
    constexpr uint32_t Ctrl_Anim     = 0x20;     // ChrCtrl -> the animation of the whole body
    constexpr uint32_t Anim_Player   = 0x1600;   // -> int +4 layers, +0x10 -> layers of 0x98 bytes: +0x10 -> pointers to what plays, int +0x18 how many
    constexpr uint32_t Play_State    = 0x50;     // int: 1 plays, 2 fades in, 3 fades out, 0 free
    constexpr uint32_t Play_Fade     = 0x74;     // two floats: how long the fade is, and how much of it is left (exe+0x3AE0D0)
}
constexpr std::array<mem::Signature, 6> kSignatures{{
    {rva::EventUpdate, 13, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x83, 0x79, 0x28, 0xFF, 0x48, 0x8B, 0xD9}},
    {rva::EventPlay, 16, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x41}},
    {0x0812890, 16, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x83, 0xBA, 0xA8, 0x00, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xDA}},  // off::Input_Motion
    {0x080FE39, 16, {0x80, 0xBE, 0x99, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x95, 0xC0, 0x88, 0x87, 0xC0, 0x01, 0x00, 0x00}},  // off::Input_Forced
    {rva::SfxCreate, 16, {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xEC}},
    {rva::SfxRelease, 16, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xFC, 0xB9, 0x0C, 0x00}},
}};
[[nodiscard]] inline bool supported(const mem::Memory& m) noexcept {
    if (!mem::supported(m)) return false;
    for (const auto& s : kSignatures)
        if (!mem::matches(m, s)) return false;
    return true;
}

// Is this AC to be treated as shut down in a co-op sortie? `held`: the NoDead bit is ours.
[[nodiscard]] constexpr bool down(int ap, bool held) noexcept { return ap <= (held ? 1 : 0); }

// ------------------------------------------------------------------ pose
[[nodiscard]] inline uintptr_t eventModule(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto module = mem::module(m, chr, off::Mod_Event);
    uintptr_t vtable{};
    return module && mem::get(m, module, vtable) && vtable == m.base() + rva::EventVtable &&
           mem::ptr(m, module + off::Mod_Owner) == chr ? module : 0;
}
// The motion playing now; nullopt when it cannot be read.
[[nodiscard]] inline std::optional<int> motion(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto action = mem::module(m, chr, mem::off::Mod_AimTurn);
    int32_t now{};
    if (!action || !mem::get(m, action + off::Action_Motion, now)) return {};
    return now;
}
// Asks for a motion. Never replaces a request that is still waiting (the game's or ours).
inline bool request(const mem::Memory& m, uintptr_t chr, int wanted) noexcept {
    const auto module = eventModule(m, chr);
    int32_t waiting{};
    if (!module || wanted < 0 || !mem::get(m, module + off::Event_Motion, waiting) || waiting != -1) return false;
    return mem::put<uint8_t>(m, module + off::Event_Flag, 0) && mem::put<int32_t>(m, module + off::Event_Motion, wanted);
}

// The same, but the motion fades in from what the AC does now. The game fades from motion to motion by itself (the length is a mark of
// the motion in its table: 0.27 s for getting up), except for those from the event module: exe+0x812890 marks them as forced, and
// what is forced starts with a fade of 0 s. From the pose on the ground to getting up that is 4 m in one frame, in the cockpit too.
// So this writes what the event module would hand on, without that mark. False = nothing was written.
inline bool requestFading(const mem::Memory& m, uintptr_t chr, int wanted) noexcept {
    const auto module = eventModule(m, chr), input = mem::module(m, chr, mem::off::Mod_PrivateData), action = mem::module(m, chr, mem::off::Mod_AimTurn);
    uintptr_t vtable{};
    int32_t waiting{}, state{}, motion{};
    int16_t event{};
    uint8_t forced{}, flag{};
    if (wanted < 0 || !module || !input || !action || !mem::get(m, input, vtable) || vtable != m.base() + rva::InputVtable) return false;
    if (!mem::get(m, module + off::Event_Motion, waiting) || !mem::get(m, input + off::Input_State, state) || !mem::get(m, input + off::Input_Motion, motion) ||
        !mem::get(m, input + off::Input_Forced, forced) || !mem::get(m, input + off::Input_Flag, flag)) return false;
    if (waiting != -1 || state != -1 || motion != -1 || forced != 0xFF || flag != 0) return false;  // somebody else asks for something
    const auto states = mem::ptr(m, action + off::Action_States), file = states ? mem::ptr(m, states + 8) : 0;
    if (!file || !mem::get(m, file + off::States_Event, event) || event <= 0) return false;
    // The state last: without it the game takes nothing of the rest.
    if (mem::put<uint8_t>(m, input + off::Input_Forced, 0) && mem::put<int32_t>(m, input + off::Input_Motion, wanted) &&
        mem::put<int32_t>(m, input + off::Input_State, event)) return true;
    mem::put<int32_t>(m, input + off::Input_Motion, -1);
    mem::put<uint8_t>(m, input + off::Input_Forced, 0xFF);
    return false;
}
// Makes the fade that has just begun on the whole body `seconds` long. What is done of it stays done: length and rest get the same factor,
// for the motion that comes and for those that go, so that nothing jumps. Returns how many were changed, 0 = no such fade (yet).
inline unsigned stretchFade(const mem::Memory& m, uintptr_t chr, float seconds) noexcept {
    struct Fade { float length, left; };
    struct Found { uintptr_t at; Fade fade; };
    const auto ctrl = mem::chrCtrl(m, chr), anim = ctrl ? mem::ptr(m, ctrl + off::Ctrl_Anim) : 0, player = anim ? mem::ptr(m, anim + off::Anim_Player) : 0,
               layers = player ? mem::ptr(m, player + 0x10) : 0;
    int32_t count{};
    if (!layers || !mem::get(m, player + 4, count)) return 0;
    std::array<Found, 16> found;
    unsigned n{};
    float coming{};
    for (int i = 0; i < std::min(count, 4); ++i) {
        const auto layer = layers + 0x98 * uintptr_t(i), list = mem::ptr(m, layer + 0x10);
        int32_t plays{};
        if (!list || !mem::get(m, layer + 0x18, plays) || plays <= 0 || plays > 64) continue;
        for (int k = 0; k < plays && n < found.size(); ++k) {
            const auto at = mem::ptr(m, list + 8 * uintptr_t(k));
            int32_t state{};
            Fade fade{};
            if (!at || !mem::get(m, at + off::Play_State, state) || (state != 2 && state != 3) || !mem::get(m, at + off::Play_Fade, fade)) continue;
            if (!(fade.length > .01f && fade.length < seconds && fade.left > 0 && fade.left <= fade.length)) continue;  // also what is not a number
            if (state == 2) coming = fade.length;
            found[n++] = {at, fade};
        }
    }
    unsigned done{};
    for (unsigned i = 0; coming > 0 && i < n; ++i)
        if (const auto f = found[i].fade; std::abs(f.length - coming) < .001f)
            done += mem::put(m, found[i].at + off::Play_Fade, Fade{seconds, f.left / f.length * seconds});
    return done;
}

// Motions of the AC's own table (c0000 a00.tae), docs/downed_ac.md. The game leaves a motion at the end of its file (the
// same for all legs unless said), not at the end of its marks in the table: 10001 is 1.00 s there and 3.33 s here. The game's own shot-down
// motions: discharges over the body, a blast at the core, then the wreck with sparks at the joints. The sparks are part
// of the motions. The 80000s with promising names are placeholders without any movement (seen 2026-12-22).
// Chosen from the bones: on one knee, bent forward, 1.2 m behind the place where it was hit. (10010 ends in the same pose,
// but 7 m away; 10020 and 10030 lie on the side, 14 m away.)
struct Motions {
    int fall{10000};          // goes down: at rest from 3.5 s on (four legs: 4.4), the blast at the core at 3.93
    double fallSeconds{4.70};
    int hold{10001};          // stays down, without any movement; begun again before the game ends it
    double holdSeconds{1.00};
    int rise{25200};          // gets up: out of a crouch, 0.8 s, and any order of the pilot cuts it short
    // Shot down in the air, the game's own set for it: hit, falling, then the blast on the ground and the wreck.
    int airFall{10100};       // 0 = the ground's motions there too
    double airFallSeconds{1.00};
    int airTurn{10101};       // turns over, once; 0 = none
    double airTurnSeconds{1.67};
    int airHold{10102};       // until it touches the ground
    double airHoldSeconds{2.00};
    int land{10103};          // the wreck lies 1 m beside the end of it: changed within the blast (0.63 s)
    double landSeconds{1.15};
    int landHold{10104};
    double landHoldSeconds{1.00};
    double riseFade{1.0};     // seconds from the pose on the ground into the way up; 0 = at once, as the game's scripts do it
};
// The game's motions of an AC in the air: those of the ground + 100000 (docs/locomotion_strafe.md).
[[nodiscard]] constexpr bool flying(int motion) noexcept { return motion >= 100000 && motion < 200000; }
// Standing, walking, boosting. Hits and the shot-down motions belong to neither: they do not tell.
[[nodiscard]] constexpr bool grounded(int motion) noexcept { return motion >= 0 && (motion < 4000 || (motion >= 20000 && motion < 40000)); }

// Has a falling AC come to rest? Its height keeps within 5 cm for 0.3 s; the top of a jump takes 0.25 s at 9.8 m/s2.
// Only time with updates counts: the pause menu in the middle of a fall is no landing.
class Drop {
public:
    static constexpr float band = .05f;
    static constexpr double rest = .3;
    static constexpr double longest = 15.;  // seconds in the air; after that as on the ground
    void reset() noexcept { *this = {}; }
    [[nodiscard]] bool landed(const mem::Memory& m, uintptr_t chr, double now) noexcept {
        const auto pose = mem::physicsPose(m, chr);
        if (!pose || !std::isfinite(pose->position.y)) return true;
        const double step = any ? std::clamp(now - last, 0., .05) : 0;
        last = now;
        still += step;
        all += step;
        if (!any || std::abs(pose->position.y - height) > band) {
            any = true;
            height = pose->position.y;
            still = 0;
        }
        return still >= rest || all > longest;
    }
private:
    bool any{};
    float height{};
    double last{}, still{}, all{};
};

class Pose {
public:
    enum class Phase : uint8_t { up, falling, down, rising, dropping };  // dropping: shot down in the air, not on the ground yet
    static constexpr double again = 1.0;    // seconds before a pose that the game left is asked for again
    static constexpr double early = .15;    // the next motion is asked for this long before the end of the last
    static constexpr double giveUp = 3.0;   // seconds to try the way down or up; after that the next phase
    static constexpr double fadeBegins = .25;  // seconds to look for the fade of the way up

    explicit constexpr Pose(Motions motions = {}) noexcept : motions(motions) {}
    // Every update of this character. `now` in seconds. Returns true in the update in which a motion was asked for.
    bool step(const mem::Memory& m, uintptr_t chr, bool isDown, double now) noexcept {
        if (!chr || !std::isfinite(now)) return false;
        if (chr != actor || now < last) {  // another character object (a new sortie or map), or another clock
            *this = Pose{motions};
            actor = chr;
        }
        last = now;
        // The way up has been asked for with a fade: the game begins it with its own length, in the next update or the one after it.
        if (fading >= 0 && (stretchFade(m, chr, static_cast<float>(motions.riseFade)) || now - fading > fadeBegins)) fading = -1;
        const auto playing = motion(m, chr);
        if (playing && (state == Phase::up || state == Phase::rising) && (flying(*playing) || grounded(*playing)))
            air = motions.airFall > 0 && flying(*playing);
        if (isDown && (state == Phase::up || state == Phase::rising)) {
            enter(air ? Phase::dropping : Phase::falling, now);
            drop.reset();
            part = 0;
        }
        if (!isDown && state != Phase::up && state != Phase::rising) enter(Phase::rising, now);
        if (state == Phase::up || !playing) return false;
        if (state == Phase::dropping && drop.landed(m, chr, now)) enter(Phase::falling, now);
        const auto [wanted, seconds] = current();
        const bool on = *playing == wanted;
        if (on && begun < 0) begun = now;
        switch (state) {
        case Phase::dropping:
            if (on && now - begun >= seconds - early) {
                part = part == 0 && motions.airTurn > 0 ? 1 : 2;
                if (!ask(m, chr, current().motion, now)) return false;
                begun = now;
                return true;
            }
            if (!on) begun = -1;
            break;
        case Phase::rising:
            if (on || now - since > giveUp) { state = Phase::up; return false; }  // begun: the game takes over from here
            break;
        case Phase::falling:
            if (begun >= 0 ? now - begun >= seconds - early || !on : now - since > giveUp) {  // !on: cut short by a hit
                enter(Phase::down, now);
                return ask(m, chr, current().motion, now);
            }
            break;
        case Phase::down:
            if (on && now - begun >= seconds - early) {
                if (!ask(m, chr, wanted, now)) return false;
                begun = now;
                return true;
            }
            if (!on) begun = -1;
            // Back on its feet by itself (the request came too late, a long frame): down again at once. A hit gets its second.
            if (std::exchange(kept, on) && !on && grounded(*playing)) return ask(m, chr, wanted, now);
            break;
        case Phase::up: break;
        }
        if (on) { asked = now; return false; }  // `again` counts from the moment the pose is left
        return now - asked >= again && ask(m, chr, wanted, now);
    }
    [[nodiscard]] Phase phase() const noexcept { return state; }

private:
    struct Take { int motion; double seconds; };
    [[nodiscard]] Take current() const noexcept {
        switch (state) {
        case Phase::dropping:
            return part == 0 ? Take{motions.airFall, motions.airFallSeconds}
                 : part == 1 ? Take{motions.airTurn, motions.airTurnSeconds} : Take{motions.airHold, motions.airHoldSeconds};
        case Phase::falling: return air ? Take{motions.land, motions.landSeconds} : Take{motions.fall, motions.fallSeconds};
        case Phase::down: return air ? Take{motions.landHold, motions.landHoldSeconds} : Take{motions.hold, motions.holdSeconds};
        case Phase::rising: case Phase::up: break;
        }
        return {motions.rise, 0};
    }
    void enter(Phase next, double now) noexcept { state = next; since = now; begun = fading = -1; asked = -1e9; kept = false; }
    bool ask(const mem::Memory& m, uintptr_t chr, int wanted, double now) noexcept {
        // The first time with a fade; if the game does not take it, the plain way after a second.
        if (state == Phase::rising && asked < 0 && motions.riseFade > 0 && requestFading(m, chr, wanted)) fading = now;
        else if (!request(m, chr, wanted)) return false;
        asked = now;
        return true;
    }
    Motions motions;
    uintptr_t actor{};
    Phase state{Phase::up};
    bool air{};      // in the air when it was shot down
    bool kept{};     // the last update saw the pose of an AC that is down
    uint8_t part{};  // of the way down there: 0 hit, 1 turning over, 2 falling, again and again
    Drop drop;
    double since{}, asked{-1e9}, begun{-1}, last{-1e18}, fading{-1};
};

// ------------------------------------------------------- smoke and sparks
// Points of the body in the world, metres. For another player's AC without a skeleton reading: around().
struct Body {
    mem::Vec3 core{}, head{}, left{}, right{};
    [[nodiscard]] bool usable() const noexcept {
        for (const auto* p : {&core, &head, &left, &right})
            if (!std::isfinite(p->x) || !std::isfinite(p->y) || !std::isfinite(p->z) ||
                std::max({std::abs(p->x), std::abs(p->y), std::abs(p->z)}) > 1e5f) return false;
        return true;
    }
    // From the position on the ground only: a kneeling AC. Standing, the seat is 9.9 m up (docs/body_camera.md).
    // The heights here are an estimate; measured joints go first.
    [[nodiscard]] static constexpr Body around(mem::Vec3 feet) noexcept {
        const auto at = [feet](float x, float y, float z) { return mem::Vec3{feet.x + x, feet.y + y, feet.z + z}; };
        return {at(0, 7.0f, 0), at(0, 8.6f, 0), at(-2.4f, 7.6f, 0), at(2.4f, 7.6f, 0)};
    }
};

struct Effects {
    int smoke{400014};  // one puff, 1.5 s
    int sparks{};       // one crackle now and then; 0 = none: the motions bring their own
    int burst{};        // one when it goes down; 0 = none, as above
};
struct Burst { int effect{}; mem::Vec3 at{}; };
struct Bursts {
    std::array<Burst, 4> item{};
    unsigned count{};
    void add(int effect, mem::Vec3 at) noexcept { if (count < item.size() && effect > 0) item[count++] = {effect, at}; }
    [[nodiscard]] const Burst* begin() const noexcept { return item.data(); }
    [[nodiscard]] const Burst* end() const noexcept { return item.data() + count; }
};

// Smoke without a gap from the core, sparks now and then from the joints, both only while the AC is down.
class Wreck {
public:
    static constexpr double smokeEvery = 1.1;                  // shorter than one puff: the column does not break
    static constexpr double sparkShort = .5, sparkLong = 2.2;  // seconds between two crackles

    explicit constexpr Wreck(Effects effects = {}, unsigned seed = 1) noexcept : effects(effects), random(seed ? seed : 1) {}
    [[nodiscard]] Bursts step(bool isDown, const Body& body, double now) noexcept {
        Bursts out;
        if (!isDown || !std::isfinite(now) || !body.usable()) { on = on && isDown; return out; }
        if (!on || now < last) {
            on = true;
            out.add(effects.burst, body.core);
            smoke = now;
            spark = now + .35;
        }
        last = now;
        if (now >= smoke) {
            out.add(effects.smoke, jitter(body.core, .35f));
            smoke = now + smokeEvery;  // a long pause is not made up for
        }
        if (now >= spark) {
            const mem::Vec3 at[]{body.left, body.right, body.head, body.core};
            out.add(effects.sparks, jitter(at[next() % 4], .3f));
            spark = now + sparkShort + (sparkLong - sparkShort) * unit();
        }
        return out;
    }

private:
    unsigned next() noexcept {
        random ^= random << 13;
        random ^= random >> 17;
        return random ^= random << 5;
    }
    float unit() noexcept { return float(next() >> 8) * (1.f / 16777216.f); }
    mem::Vec3 jitter(mem::Vec3 p, float r) noexcept {
        p.x += r * (2 * unit() - 1);
        p.y += r * (2 * unit() - 1);
        p.z += r * (2 * unit() - 1);
        return p;
    }
    Effects effects;
    unsigned random;
    bool on{};
    double last{}, smoke{}, spark{};
};

// Plays one effect of the game in the world. False when the effect system is not there. Call supported() once before.
inline bool spawn(const mem::Memory& m, Burst b) noexcept {
    const auto manager = mem::ptr(m, m.base() + rva::SfxManager);
    if (!manager || b.effect <= 0) return false;
    // Rows of a 3x4 matrix with the position in the fourth column, as the game's own callers build it.
    alignas(16) const float place[12]{1, 0, 0, b.at.x, 0, 1, 0, b.at.y, 0, 0, 1, b.at.z};
    alignas(16) std::array<std::byte, 0x400> handle{};  // the game's callers reserve at most 0x2E0
    using Create = void* (*)(uintptr_t, void*, const int*, const float*, int, int);
    using Release = void (*)(void*);
    const int effect = b.effect;
    reinterpret_cast<Create>(m.base() + rva::SfxCreate)(manager, handle.data(), &effect, place, 0, 0);
    reinterpret_cast<Release>(m.base() + rva::SfxRelease)(handle.data());
    return true;
}

// Pose and effects of one AC. One object per character, stepped in that character's update.
class Actor {
public:
    struct Step { bool asked{}; Bursts bursts{}; };
    explicit constexpr Actor(Motions motions = {}, Effects effects = {}, unsigned seed = 1) noexcept
        : pose(motions), wreck(effects, seed) {}
    // Asks for the motion itself; the caller hands `bursts` to spawn().
    Step step(const mem::Memory& m, uintptr_t chr, bool isDown, const Body& body, double now) noexcept {
        Step out;
        out.asked = pose.step(m, chr, isDown, now);
        out.bursts = wreck.step(isDown && chr != 0, body, now);
        return out;
    }
    [[nodiscard]] Pose::Phase phase() const noexcept { return pose.phase(); }

private:
    Pose pose;
    Wreck wreck;
};
}  // namespace ac6::downed
