#pragma once
// Keeps the game's FCS circle near the front of the flat HUD.
//
// While something is locked, the game moves two parts of the HUD to the lock point
// on the screen: the white circle with the arcs around it ("LockOn"), and the small
// sight inside it (the cross, with the red ring and arcs). That is up to 82 px (of
// 1920x1080) in ordinary aiming, but 900 px in a fast turn, out to the edge of the
// panel (four AC TEST runs, 2026-12-22). In the headset the target has its own
// marker, so neither need go there.
//
// How (AC6 1.09.0.0; evidence: docs/marker_world.md): each part takes a new place
// from its data only while a byte of its own is 1 (0x140FDB1F0 and 0x140FCF530). At
// 0 it stays where it was last put. This header writes those two bytes: 0 while the
// place in the data is more than `limit` from the front, and while there is nothing to
// follow; 1 otherwise. Apart from the moves themselves nothing reads the bytes.
//
// The two have a place each. That of the circle is the enemy itself, at once; that of the
// small sight comes after it. Until 42n the one of the small sight decided for both, only at
// lock level 3, and only while a part was near the front: a lock that began 712 px away had
// put the circle there before anyone looked, and with an enemy that is only seen (level 2)
// it stayed 27 degrees to the left for 69 seconds (a flight with the headset, 2026-12-25,
// 82 seconds in 58 times; BACKLOG 153). So a part at rest is held before a lock begins.
//
// The arcs over the circle (AP and stagger of the enemy that is locked, and the damage
// beside them) are a third part, an entry of the enemy gauges. It takes its place through a
// pointer (0x140FCF71F), which the game leads to the lock point: there it is on the circle to
// the pixel, but a held circle it left, and went after the enemy (a flight of 48 minutes with
// the headset, 2026-12-24: 64 % of the time with a lock, 113 px away in the middle, 404 px at
// the 99th percentile). So while the circle is held, that pointer leads to the circle's place.
//
// The front is where the sight rests with nothing locked. It is learned from the
// game (the place that has not moved for a while with nothing locked) and starts
// as the measured (960, 517).
#include "hud_sight_hide.hpp"
#include "hud_assist.hpp"
#include <cmath>

namespace ac6::lockhud {
namespace rva {
    constexpr uint32_t ReticleUpdate = 0x0FCF55F;  // xor ebp,ebp ; cmp byte [rcx+0x68],bpl ; je over the move
    constexpr uint32_t ReticleCall   = 0x0FD06FD;  // lea rdx,[rdi+0x5F8] ; movaps ; lea rcx,[rsi+0x4118]
    constexpr uint32_t CircleMove    = 0x0FDB207;  // cmp byte [rcx+0x60],0 ; je over the move
    constexpr uint32_t CircleCall    = 0x0FD91B8;  // add r8,0x26E8 ; lea rcx,[rsi+0x12570]
    constexpr uint32_t CircleData    = 0x0FD91B1;  // mov r8,[rsi+0xF8]: with the line above, the data of the circle
    constexpr uint32_t CircleTakes   = 0x0FDB271;  // lea rdx,[r8+4]: the place in it, for the move
    constexpr uint32_t CircleClip    = 0x38E6D40;  // vtable of the circle's clip _Control_ (measured 2026-12-22 21:09)
    constexpr uint32_t GaugePlace    = 0x0FCF71F;  // mov rdx,[rdi+0x230] ; lea rcx,[rsp+0x20] ; call: reads two floats there
    constexpr uint32_t AssistPart    = 0x0E66367;  // lea rcx,[rdi+0x10E0]: the data of the target assist's frame, in the HUD's data
    constexpr uint32_t AssistShown   = 0x0FC2ECD;  // movzx edx,byte [rdi+8] ; call: the clip "LockAssistCursor" is seen or not
    constexpr uint32_t HudBuild      = 0x0FE356E;  // lea rcx,[rdi+0x4F0] ; mov r9,rbx: rsi above is the display side + 0x4F0
}
namespace off {
    constexpr uint32_t View_Reticle = 0x4118, View_Control = View_Reticle + 0xA0;   // the clip _Control_
    constexpr uint32_t View_Follows = View_Reticle + 0x68;                          // byte
    constexpr uint32_t View_Place   = View_Reticle + 0x70, View_Placed = View_Reticle + 0x78;  // float x, y ; byte: taken once
    constexpr uint32_t Reticle_Level = 0x1A, Reticle_Place = 0x20;                  // byte, 2 = an enemy is seen, 3 = locked ; float x, y
    constexpr uint32_t Display_Told = 0x4F0 + 0xF8, Told_Circle = 0x26E8 + 4;       // pointer ; there: float x, y, where the game has the circle go
    // The white circle, in the display side itself: the same bytes.
    constexpr uint32_t Display_Circle = 0x4F0 + 0x12570, Circle_Control = Display_Circle + 0x98;
    constexpr uint32_t Data_AssistFrame = 0x10E0 + 8;                               // byte: the frame of the target assist is seen
    constexpr uint32_t Gauge_ToPlace = 0x230, Gauge_Place = 0x374;                  // in an enemy gauge: pointer, float x, y
    constexpr uint32_t Circle_Follows = Display_Circle + 0x60, Circle_Place = Display_Circle + 0x68, Circle_Placed = Display_Circle + 0x70;
}
constexpr std::array<mem::Signature, 10> kHoldSignatures{{
    {rva::ReticleUpdate, 8, {0x33, 0xED, 0x40, 0x38, 0x69, 0x68, 0x74, 0x43}},
    {rva::ReticleCall, 16, {0x48, 0x8D, 0x97, 0xF8, 0x05, 0x00, 0x00, 0x0F, 0x28, 0xD6, 0x48, 0x8D, 0x8E, 0x18, 0x41, 0x00}},
    {rva::CircleMove, 6, {0x80, 0x79, 0x60, 0x00, 0x74, 0x46}},
    {rva::CircleCall, 14, {0x49, 0x81, 0xC0, 0xE8, 0x26, 0x00, 0x00, 0x48, 0x8D, 0x8E, 0x70, 0x25, 0x01, 0x00}},
    {rva::CircleData, 7, {0x4C, 0x8B, 0x86, 0xF8, 0x00, 0x00, 0x00}},
    {rva::CircleTakes, 4, {0x49, 0x8D, 0x50, 0x04}},
    {rva::GaugePlace, 13, {0x48, 0x8B, 0x97, 0x30, 0x02, 0x00, 0x00, 0x48, 0x8D, 0x4C, 0x24, 0x20, 0xE8}},
    {rva::AssistPart, 7, {0x48, 0x8D, 0x8F, 0xE0, 0x10, 0x00, 0x00}},
    {rva::AssistShown, 4, {0x0F, 0xB6, 0x57, 0x08}},
    {rva::HudBuild, 10, {0x48, 0x8D, 0x8F, 0xF0, 0x04, 0x00, 0x00, 0x4C, 0x8B, 0xCB}},
}};

struct Spot {
    float x{}, y{};
    bool operator==(const Spot&) const = default;
};
[[nodiscard]] inline float apart(Spot a, Spot b) noexcept { return std::hypot(a.x - b.x, a.y - b.y); }

enum class Held : uint8_t { circle, sight };  // the white circle with its arcs ; the cross and the red ring

// Game thread, every frame. `hidden` in a returned state means: held.
class Hold {
    struct Part {
        uintptr_t ours{};  // the byte this header set to 0, or 0
        uintptr_t at{};
        Spot shown{};
        State last{State::absent};
        std::optional<Spot> before;  // where the game had it go the frame before
        unsigned still{};            // frames that this has stood still with nothing locked
        unsigned lost{};             // frames without a lock
    };
    int checked{-1};     // -1 not yet, 0 other build, 1 supported
    std::array<Part, 2> parts{};
    float limit{};
    Spot front{960.f, 517.24f};
    uintptr_t lent{};    // the circle's place, as the last gauge was led to it
    unsigned led{};      // gauges that are led there now
    bool off_{};         // the circle is held, and the game has it go further than the limit
    State over{State::absent};

    // Reads one part: the byte at `at`, its place and "taken once" behind it, the clip that proves it.
    void look(const mem::Memory& m, Part& p, uintptr_t at, uintptr_t clip, uint32_t vtable) noexcept {
        uint8_t follows{}, placed{};
        p.at = at;
        p.last = State::absent;
        if (!detail::holds(m, clip, m.base() + vtable) || !mem::get(m, at, follows) || !mem::get(m, at + 8, p.shown) ||
            !mem::get(m, at + 16, placed)) return;  // `ours` stays: it may still hold our 0
        // The HUD is rebuilt with every mission, and a new one follows by itself.
        if (p.ours && (p.ours != at || follows != 0)) p.ours = 0;
        p.last = follows > 1 || placed != 1 || (follows == 0 && !p.ours) ? State::foreign : p.ours ? State::hidden : State::shown;
    }
    [[nodiscard]] static bool finite(Spot s) noexcept { return std::isfinite(s.x) && std::isfinite(s.y); }
    // Whether a part is to stand where it is, while the game has it go to `to`. `locked`: with an enemy, locked or only seen.
    [[nodiscard]] bool stands(Part& p, Spot to, bool locked) noexcept {
        p.lost = locked ? 0 : std::min(p.lost + 1, settle);
        if (!finite(to)) {                      // behind the camera there is no place: as before
            p.before.reset();
            p.still = 0;
            return p.ours != 0;
        }
        // Where it will be next frame counts too: a fast turn is 80 px a frame, and the byte works from the next frame on.
        const Spot was = p.before.value_or(to), next{2 * to.x - was.x, 2 * to.y - was.y};
        const float step = apart(to, was), off = apart(to, front), stood = apart(p.shown, front);
        p.still = !locked && p.before && step < .01f ? std::min(p.still + 1, settle) : 0;
        p.before = to;
        if (off > limit || apart(next, front) > limit) {
            if (p.still >= settle) return false;        // a free sight that rests somewhere else
            // Held from a place that is itself near the front, never from out there; and not on the way back.
            return p.ours != 0 || stood <= limit * 1.3f || stood <= limit * 2 && off >= apart(was, front);
        }
        if (step <= .5f && apart(p.shown, to) <= .5f) return true;     // nothing to follow: it waits for the next lock
        if (locked) return false;
        // Back from a lock it creeps the last pixels, and the next lock may begin before it is there.
        if (off <= 4 && stood <= 4) return step > .01f;
        return p.ours != 0 && p.lost < 8;                    // a lock that is gone for a moment
    }
    void set(const mem::Memory& m, Part& p, bool hold) noexcept {
        if (p.last == State::shown && hold) {
            if (!finite(p.shown)) return;
            if (!lockhud::replace(m, p.at, uint8_t{1}, uint8_t{0})) { p.last = State::failed; return; }
            p.ours = p.at;
            p.last = State::hidden;
        } else if (p.last == State::hidden && !hold) {
            if (!lockhud::replace(m, p.at, uint8_t{0}, uint8_t{1})) { p.last = State::failed; return; }
            p.ours = 0;
            p.last = State::shown;
        }
    }
    // The gauge of the enemy that is locked goes with the circle at `place` while that is held, every other one its own way.
    void lead(const mem::Memory& m, uintptr_t place, bool held) noexcept {
        over = State::absent;
        if (!held && !led) return;
        const uintptr_t manager = mem::ptr(m, m.base() + targets::rva::LockTgtMan);
        const uintptr_t target = manager ? mem::ptr(m, manager + targets::off::Man_Target) : 0;
        const uintptr_t point = target ? mem::ptr(m, target + targets::off::Entry_Point) : 0;
        unsigned now = 0;
        const bool whole = hudlist::walk(m, hudlist::Kind::gauge, [&](uint64_t key, uintptr_t g) {
            const uint64_t own = g + off::Gauge_Place, with = place;
            const bool mine = point && key == point;
            uint64_t to{};
            if (!detail::holds(m, g, m.base() + rva::GaugeVtable) || !mem::get(m, g + off::Gauge_ToPlace, to)) return true;
            if (to != own && to != with && (!lent || to != lent)) {  // not as the game builds it
                if (mine) over = State::foreign;
                return true;
            }
            const uint64_t want = mine && held ? with : own;
            const bool done = to == want || lockhud::replace(m, g + off::Gauge_ToPlace, to, want);
            if ((done ? want : to) != own) ++now;
            if (mine) over = !done ? State::failed : held ? State::hidden : State::shown;
            return true;
        });
        led = whole ? now : std::max(now, led);
        lent = place;
    }
    void step(const mem::Memory& m, bool allow) noexcept {
        const uintptr_t data = hudlist::data(m);
        const uintptr_t v = data && lockhud::sight(m) == data + off::Data_Sight ? lockhud::view(m, data) : 0;
        const uintptr_t display = v ? mem::ptr(m, mem::ptr(m, m.base() + rva::CSFeMan) + off::Fe_Display) : 0;
        const uintptr_t r = data + off::Data_Reticle;
        uint8_t level{};
        Spot now{};
        for (auto& p : parts) p.last = State::absent;
        off_ = false;
        if (!v || !display || !detail::holds(m, r, r + 0x58) || !detail::holds(m, r + 0x40, r + 0x87) ||
            !mem::get(m, r + off::Reticle_Level, level) || !mem::get(m, r + off::Reticle_Place, now)) {
            for (auto& p : parts) { p.before.reset(); p.still = 0; }
            return;
        }
        Part& circle = parts[size_t(Held::circle)];
        Part& sight = parts[size_t(Held::sight)];
        look(m, circle, display + off::Circle_Follows, display + off::Circle_Control, rva::CircleClip);
        look(m, sight, v + off::View_Follows, v + off::View_Control, rva::ClipVtable);
        // A free sight at rest is the front. Not in a corner: the place is (0, 0) before the first aim.
        const bool locked = level > 1;
        if (!locked && sight.still >= settle && sight.before && apart(*sight.before, now) < .01f &&
            now.x > 480.f && now.x < 1440.f && now.y > 270.f && now.y < 810.f) front = now;
        const uintptr_t told = mem::ptr(m, display + off::Display_Told);
        Spot goes{};
        if (!told || !mem::get(m, told + off::Told_Circle, goes)) goes = now;
        const bool one = stands(circle, goes, locked), other = stands(sight, now, locked);
        set(m, circle, allow && one);
        set(m, sight, allow && other);
        off_ = circle.last == State::hidden && !(apart(goes, front) <= limit);
        lead(m, circle.at + 8, locked && circle.last == State::hidden);
    }
    // For the board of the headset: where the circle is, and whether the frame of the target assist is there, which goes with it.
    void tell(const mem::Memory& m) const noexcept {
        const Part& c = parts[size_t(Held::circle)];
        const uintptr_t data = hudlist::data(m);
        uint8_t shown{};
        const bool there = c.last != State::absent && finite(c.shown) && data && mem::get(m, data + off::Data_AssistFrame, shown);
        hudaim::tell({there && shown, there ? c.shown.x - 960.f : 0.f, there ? c.shown.y - 517.24f : 0.f});
    }
public:
    static constexpr float usual = 100.f, least = 40.f, most = 400.f;  // px of a 1920x1080 screen
    static constexpr unsigned settle = 30;  // frames
    explicit Hold(float px = usual) noexcept : limit(px) {}
    void choose(float px) noexcept { limit = px >= least && px <= most ? px : usual; }
    // False gives both back. Returns the state of the white circle.
    State tick(const mem::Memory& m, bool allow) noexcept {
        if (checked < 0) {
            checked = lockhud::supported(m) && hudlist::supported(m) ? 1 : 0;
            for (const auto& s : kHoldSignatures)
                if (!mem::matches(m, s)) checked = 0;
        }
        if (checked == 1) {
            step(m, allow);
            tell(m);
        }
        return current();
    }
    [[nodiscard]] State current(Held which = Held::circle) const noexcept { return parts[size_t(which)].last; }
    // The circle is held off a place that the game has it go to. Held at rest it is not.
    [[nodiscard]] bool away() const noexcept { return off_; }
    // Of the arcs over the circle; hidden: they are led to it. absent: nobody is locked, or the circle is free.
    [[nodiscard]] State arcs() const noexcept { return over; }
    [[nodiscard]] bool holding() const noexcept { return parts[0].ours || parts[1].ours || led; }
    [[nodiscard]] bool usable() const noexcept { return checked == 1; }
    [[nodiscard]] Spot rest() const noexcept { return front; }
};
}  // namespace ac6::lockhud
