#pragma once
// AP, ACS strain, stagger and destruction of a character, from game memory
// (AC6 1.09.0.0), and what the solo cockpit makes of them. READ ONLY: nothing
// here writes to the game. Evidence: docs/ac6_memory_map.md, "AP と ACS".
//
//   AP       CSChrDataModule (slot +0x00): +0x278 now, +0x27C the maximum the HUD shows.
//            The game's own "destroyed" test (exe+0x82A240) is AP <= 0.
//   ACS      the module in slot +0xA0, the one the HUD gauge is filled from
//            (exe+0xD0C1E0, the same function for the player and for enemies):
//            +0x130 int strain, +0x1D8 byte full, +0x138 float seconds left of the
//            second half of a stagger.
//            Not slot +0x40: that is the older poise value.
//   Measured in AC TEST on 2026-12-22, the player and an enemy AC: AP falls with every
//   hit; the strain grows from 0 and drains again. Once it is full, +0x1D8 is 1 for about
//   1.7 s, then the strain is 0 and +0x138 runs from 1.5 s to 0. Every hit does two to
//   two and a half times the damage in both halves: the stagger is the two together.
//
// Any thread: a racy snapshot. A class, an owner or a number that does not fit
// makes the whole reading "unknown", and unknown leaves the cockpit normal.
#include "ac6_mem.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>

namespace ac6::vitals {

namespace rva {
    constexpr uint32_t DataVtable = 0x38067B8;  // CSChrDataModule
    constexpr uint32_t GaugeVtable = 0x3816528; // the ACS module (no class name in the exe); the player and enemy ACs
    constexpr uint32_t IsDead     = 0x082A240;  // cmp dword [rcx+278],0 ; setle al ; ret
    constexpr uint32_t StrainOf   = 0x086D170;  // mov eax,[rcx+130] ; ret
    constexpr uint32_t StaggerOf  = 0x086E8C0;  // movss xmm0,[rcx+138] ; (above epsilon)
    constexpr uint32_t IsHeld     = 0x086E540;  // push rbx ; sub rsp,20 ; cmp byte [rcx+1D8],0
    constexpr uint32_t GaugeSlot  = 0x0D0C202;  // mov rax,[rdx+320] ; mov rbp,[rax+A0]
}
namespace off {
    constexpr uint32_t Mod_Owner     = 0x08;    // ChrIns*, every module
    constexpr uint32_t Mod_Gauge     = 0xA0;    // module table slot
    constexpr uint32_t Data_Ap       = 0x278;   // int now, int shown maximum, int
    constexpr uint32_t Gauge_Strain  = 0x130;   // int
    constexpr uint32_t Gauge_Stagger = 0x138;   // float, seconds left
    constexpr uint32_t Gauge_Full    = 0x1D8;   // byte, 0 or 1
}
constexpr std::array<mem::Signature, 5> kSignatures{{
    {rva::IsDead, 11, {0x83, 0xB9, 0x78, 0x02, 0x00, 0x00, 0x00, 0x0F, 0x9E, 0xC0, 0xC3}},
    {rva::StrainOf, 7, {0x8B, 0x81, 0x30, 0x01, 0x00, 0x00, 0xC3}},
    {rva::StaggerOf, 8, {0xF3, 0x0F, 0x10, 0x81, 0x38, 0x01, 0x00, 0x00}},
    {rva::IsHeld, 13, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x80, 0xB9, 0xD8, 0x01, 0x00, 0x00, 0x00}},
    {rva::GaugeSlot, 14, {0x48, 0x8B, 0x82, 0x20, 0x03, 0x00, 0x00, 0x48, 0x8B, 0xA8, 0xA0, 0x00, 0x00, 0x00}},
}};
[[nodiscard]] inline bool supported(const mem::Memory& m) noexcept {
    if (!mem::supported(m)) return false;
    for (const auto& s : kSignatures)
        if (!mem::matches(m, s)) return false;
    return true;
}

enum class Issue : uint8_t { none, version, player, data, gauge, values, moved };
[[nodiscard]] constexpr const char* name(Issue i) noexcept {
    constexpr const char* names[]{"ok", "version", "no-player", "data-module", "gauge-module", "values", "moved"};
    return names[size_t(i)];
}

struct Reading {
    uint64_t actor{};  // the character object, not a model or an account
    int ap{}, maxAp{};
    int strain{};      // ACS strain now
    float stagger{};   // seconds left of the second half of a stagger
    bool full{};       // the first half: the strain has reached the maximum
    [[nodiscard]] bool staggered() const noexcept { return stagger > 0 || (full && strain > 0); }
    [[nodiscard]] bool down() const noexcept { return ap <= 0; }  // the game's own rule
};
struct Result {
    std::optional<Reading> reading;
    Issue issue{Issue::none};
    bool control{};  // the character is driven by the pad (mission, AC TEST, arena)
};

constexpr int kMaxAp = 10'000'000, kMaxStrain = 10'000'000;
constexpr float kMaxStagger = 120.f;

// Works for every character with an ACS gauge: the player and enemy ACs.
[[nodiscard]] inline Result read(const mem::Memory& m, uintptr_t chr) noexcept {
    const auto fail = [](Issue i) { return Result{{}, i}; };
    if (!chr) return fail(Issue::player);
    const auto owned = [&](uintptr_t module) {
        return module && mem::ptr(m, module + off::Mod_Owner) == chr;
    };
    const auto data = mem::module(m, chr, mem::off::Mod_Data);
    uintptr_t vtable{};
    if (!owned(data) || !mem::get(m, data, vtable) || vtable != m.base() + rva::DataVtable) return fail(Issue::data);
    const auto gauge = mem::module(m, chr, off::Mod_Gauge);
    if (!owned(gauge) || !mem::get(m, gauge, vtable) || vtable != m.base() + rva::GaugeVtable) return fail(Issue::gauge);
    int32_t ap[2]{};
    uint8_t full{};
    Reading r;
    r.actor = chr;
    if (!mem::get(m, data + off::Data_Ap, ap) || !mem::get(m, gauge + off::Gauge_Strain, r.strain) ||
        !mem::get(m, gauge + off::Gauge_Stagger, r.stagger) || !mem::get(m, gauge + off::Gauge_Full, full) || full > 1)
        return fail(Issue::values);
    r.full = full;
    r.ap = ap[0];
    r.maxAp = ap[1];
    if (r.maxAp <= 0 || r.maxAp > kMaxAp || r.ap > r.maxAp || r.ap < -r.maxAp || r.strain < 0 || r.strain > kMaxStrain ||
        !std::isfinite(r.stagger) || std::abs(r.stagger) > kMaxStagger) return fail(Issue::values);
    if (r.ap < 0) r.ap = 0;
    if (r.stagger < 0) r.stagger = 0;
    // A map change frees the character on another thread: the links must still stand.
    if (mem::module(m, chr, mem::off::Mod_Data) != data || mem::module(m, chr, off::Mod_Gauge) != gauge ||
        !owned(data) || !owned(gauge)) return fail(Issue::moved);
    return {r, Issue::none};
}

// The version check once, then the local player once per call.
class Reader {
    int8_t version{-1};
public:
    [[nodiscard]] Result read(const mem::Memory& m) noexcept {
        if (version < 0) version = vitals::supported(m);
        if (!version) return {{}, Issue::version};
        const auto chr = mem::localPlayer(m);
        auto r = vitals::read(m, chr);
        r.control = r.reading && mem::padDriven(m, mem::chrCtrl(m, chr)).value_or(false);
        return r;
    }
};

// ------------------------------------------------------------------ the cockpit
// One presented frame: the XR display time and what the game shows. `shown` = the
// mission is on screen (no loading, no pause, no cutscene); `play` = the pilot also
// has the controls. An AC that goes down loses its controls, so a shutdown needs
// only `shown`.
struct View {
    int64_t now{};
    bool shown{}, play{};
    bool paused{};  // not shown, but only because a menu holds the mission
};
// The view from a reading and a scene (scene_step.hpp's Reading, or anything with the
// same fields). A scene that cannot be read shows nothing: the cockpit stays normal.
template <class Scene>
[[nodiscard]] View view(int64_t now, bool cinema, const Result& r, const Scene& s) noexcept {
    const bool there = s.known && !s.cut && !s.loading && !cinema && r.issue != Issue::player, shown = there && !s.paused;
    return {now, shown, shown && r.control, there && s.paused};
}
// What to stage for this frame. Nothing staged = a normal cockpit.
struct Cabin {
    uint64_t sortie{}, actor{};
    int64_t time{};  // when the numbers were read
    int ap{}, maxAp{};
    bool staggered{}, down{};
};

// Solo rule for a shutdown. The co-op cabin stays dark until a restart; alone there
// is none: the game puts up MISSION FAILED, over the dark cabin (Display::hudStands), and
// there it is worked. The cabin stays down until the AC has AP again or the mission leaves
// the screen, and the same AC cannot start another shutdown until it has had AP again.
class Feed {
public:
    struct Config {
        int64_t hold = 100'000'000;  // a lost reading keeps the last numbers this long
    };
    Feed() = default;
    explicit Feed(Config c) noexcept : config(c) {}

    std::optional<Cabin> step(const View& v, const std::optional<Reading>& fresh) noexcept {
        if (v.now <= last) return {};
        last = v.now;
        if (fresh) {
            if (fresh->actor != seen.actor) {
                ++sortie;
                alive = spent = dark = false;
            }
            seen = *fresh;
            readAt = v.now;
        }
        Cabin c{sortie, seen.actor, readAt, seen.ap, seen.maxAp, seen.staggered(), dark};
        if (!v.shown) {                      // loading, pause, cutscene
            if (dark && v.paused) return c;  // a menu lifts nobody up
            if (dark) spent = true;          // the shutdown does not come back after the others
            dark = false;
            return {};
        }
        // Without a reading the numbers go, but who is down stays down.
        if (!readAt || v.now - readAt > config.hold) return dark ? std::optional(c) : std::nullopt;
        c.down = false;
        if (!seen.down()) {
            spent = dark = false;
            if (!v.play) return {};
            alive = true;
            return c;
        }
        // AP 0 on an AC never seen flying is a map being set up, not a shutdown.
        if (!alive || spent) return {};
        c.down = dark = true;
        return c;
    }
private:
    Config config{};
    Reading seen{};
    uint64_t sortie{};
    int64_t last{}, readAt{};
    bool alive{}, spent{}, dark{};
};

// What the cockpit makes of it: 0 normal, 1 red instruments, 2 dark. The rule itself is the
// cockpit's (cockpit_sparks.hpp, a fifth of the AP); this copy is for the log.
[[nodiscard]] constexpr int lamps(const std::optional<Cabin>& c) noexcept {
    return !c ? 0 : c->down ? 2 : 5LL * c->ap <= c->maxAp ? 1 : 0;
}
// The same decision in every run, headset or not, for the log only: a cabin that would turn red
// or dark at a wrong moment shows up in anybody's run. The answer comes when it changes.
class Rehearsal {
    Feed feed;
    int shown{};
public:
    [[nodiscard]] std::optional<int> step(const View& v, const std::optional<Reading>& fresh) noexcept {
        const int now = lamps(feed.step(v, fresh));
        if (now == shown) return {};
        shown = now;
        return now;
    }
};
// For a test run: every loss of AP counts `times` times, so that a short AC TEST reaches the red
// instruments and the shutdown. The game's own AP is not touched.
[[nodiscard]] inline std::optional<Reading> heavier(std::optional<Reading> r, int times) noexcept {
    if (r && times > 1) r->ap = int((std::max)(0LL, r->maxAp - (static_cast<long long>(r->maxAp) - r->ap) * times));
    return r;
}

// CabinDamage::Frame without pulling the cockpit headers in here.
template <class Frame>
[[nodiscard]] Frame frame(const Cabin& c, int64_t now) {
    Frame f{};
    f.nowNs = now;
    f.sortie = c.sortie;
    f.localActor = c.actor;
    f.active = true;
    f.down = c.down;
    if (!c.down) {
        auto& h = f.health.emplace();
        h.timeNs = c.time;
        h.actorId = c.actor;
        h.ap = c.ap;
        h.maxAp = c.maxAp;
        h.acsStaggered = c.staggered;
    }
    return f;
}

// ------------------------------------------------------------------ the log
// One line when something happened: the reading came or went, a stagger, a
// shutdown, or the AP or the strain moved. The strain moves all through a fight, so
// those lines are spaced out and have their own limit: a shutdown is never crowded out.
class Log {
    std::optional<Reading> old;
    Issue issue{Issue::version};
    uint64_t at{};
    unsigned events{}, moves{};
    bool first{true}, control{};
public:
    static constexpr unsigned kMaxEvents = 1000, kMaxMoves = 2000;
    static constexpr uint64_t kGap = 500;  // ms
    [[nodiscard]] bool due(const Result& r, uint64_t ms) noexcept {
        bool now = first || r.issue != issue || r.control != control || r.reading.has_value() != old.has_value();
        bool moved = false;
        if (r.reading && old) {
            const auto &a = *r.reading, &b = *old;
            now |= a.actor != b.actor || a.maxAp != b.maxAp || a.staggered() != b.staggered() || a.down() != b.down();
            moved = a.ap != b.ap || a.strain != b.strain;
        }
        if (now ? events >= kMaxEvents : !moved || ms - at < kGap || moves >= kMaxMoves) return false;
        ++(now ? events : moves);
        first = false;
        old = r.reading;
        issue = r.issue;
        control = r.control;
        at = ms;
        return true;
    }
};
[[nodiscard]] inline std::array<char, 160> text(const Result& r) noexcept {
    std::array<char, 160> s{};
    if (const auto& v = r.reading)
        std::snprintf(s.data(), s.size(), "ap=%d/%d strain=%d full=%d stagger=%.2f down=%d control=%d actor=%llx", v->ap, v->maxAp, v->strain,
                      v->full, double(v->stagger), v->down(), r.control, static_cast<unsigned long long>(v->actor));
    else
        std::snprintf(s.data(), s.size(), "unknown (%s)", name(r.issue));
    return s;
}

}  // namespace ac6::vitals
