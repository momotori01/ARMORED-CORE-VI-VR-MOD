#pragma once
// The game's own lists of HUD markers that follow something in the world:
// where it is drawing a waypoint, an enemy's gauge or a multi-lock sight right
// now, as world coordinates. Read only.
//
// AC6 1.09.0.0, from reading the exe (build/tmp/ws-markers/memory-notes.md,
// chapters 10 and 13). Seen in the running game (2026-12-22, read only): the
// nine code sites match, each part has its vtable and a sentinel head node, and
// with the trainer locked in AC TEST the gauge list holds one entry, whose key
// is the target's lock point object (the one LockTgtMan leads to), whose world
// position is that object's and whose gauge value is the target's AP ratio.
// Waypoints, multi-locks and gauges of enemies that are not locked have not
// been seen filled yet: they need a recording from a mission.
//
// The gauge entry also holds what the arcs above the sight show (static analysis
// 2026-12-22; an undamaged trainer reads as expected, values that move have not
// been seen yet). The stagger part is the same structure as the player's own at
// HUD data +0xB00, and the same function draws both (0x140FC3DF0):
//   entry +0x34   float  AP left, 0..1
//   entry +0x40   stagger part: +0x00 -> itself +0xA8, +0x08 byte on, +0x0C float (the arc is off
//                 while it is 0), +0x10 float the value, +0x14 float the value the arc is drawn
//                 with, +0x88 int 0..2 its colour, +0x8D byte staggered (the arc goes off and an
//                 effect plays), +0x90 -> itself +0xB8
//   entry +0x100  pulse armour part: +0x08 byte on, +0x0C float left, 0..1
//
//   HUD data = [CSFeMan + 0x3620]. Three of its parts keep one entry per
//   marker in a std::map (MSVC tree: head node at part+0x10, count at
//   part+0x18; node: left +0, parent +8, right +0x10, sentinel flag +0x19,
//   value from +0x20). 0x140E65F30 updates the parts every frame; the entry's
//   world position goes through the HUD's own projection (0x140D0C520).
//
//   part     clip                 entry pointer   world xyz1   "valid" byte
//   +0xC90   GenericMarker_%d     node +0x30      entry +0x70  none
//   +0xF40   LockPointMarker_%d   node +0x28      entry +0x20  entry +0x18
//   +0x1010  MultiLock%d          node +0x28      entry +0x20  entry +0x18
#include "ac6_targets.hpp"
#include "hud_lock_hide.hpp"
#include <span>

namespace ac6::hudlist {
namespace rva {
    constexpr uint32_t WaypointPart   = 0x0E6630D;  // lea rcx,[rdi+0xC90] ; movaps xmm1,xmm6 ; call
    constexpr uint32_t GaugePart      = 0x0E66349;  // lea rcx,[rdi+0xF40] ; ...
    constexpr uint32_t MultiLockPart  = 0x0E66358;  // lea rcx,[rdi+0x1010] ; ...
    constexpr uint32_t WaypointNode   = 0x0E65130;  // mov rdi,[rbx+0x30] ; lea rdx,[rdi+0x130]
    constexpr uint32_t WaypointEntry  = 0x0E71986;  // lea rdx,[rsi+0x70] ; movzx r8d,byte [rsi+0x81]
    constexpr uint32_t GaugeNode      = 0x0E654F3;  // mov rcx,[rbx+0x28] ; call
    constexpr uint32_t GaugeEntry     = 0x0E791E4;  // lea rdx,[rsi+0x20] ; lea rcx,[rsp+0x60] ; call
    constexpr uint32_t MultiLockNode  = 0x0E65660;  // movaps xmm1,xmm7 ; mov rcx,[rbx+0x28] ; call
    constexpr uint32_t MultiLockEntry = 0x0E77206;  // movzx eax,byte [rbx+0x18] ; movaps xmm0,[rbx+0x20]
    constexpr uint32_t GaugeStagger   = 0x0FCF96C;  // lea rdx,[rdi+0x40] ; lea rcx,[rsi+0xA68] (clip Stagger2) ; movaps xmm2,xmm6
    constexpr uint32_t GaugePulse     = 0x0FCF97F;  // lea rdx,[rdi+0x100] ; lea rcx,[rsi+0x2608] (clip PA)
}
namespace off {
    constexpr uint32_t Part_Head  = 0x10;  // std::map head node*
    constexpr uint32_t Part_Count = 0x18;  // std::map size
    constexpr uint32_t Gauge_Value = 0x34; // gauge entry: float, 0..1, the bar without its delayed part
    constexpr uint32_t Gauge_Stagger = 0x40, Gauge_Pulse = 0x100;  // the two parts inside the gauge entry
    constexpr uint32_t Stagger_ToBefore = 0x00, Stagger_On = 0x08, Stagger_Value = 0x0C, Stagger_Down = 0x8C, Stagger_Stopped = 0x8D,
                       Stagger_Before = 0xA8, Stagger_ToArc = 0x90, Stagger_Arc = 0xB8;
    // Stagger_Value: what has built up / the most it holds, capped at 1 by the game (0x140D0C1E0). Stagger_Stopped: the
    // game stops the arc, for a stagger and for other reasons (pulse armour among them). Stagger_Down: the timer at the
    // end of a stagger. Recorded twice (2026-12-22, trainer and player): full and Stopped for 1.8 s, then value 0 with
    // Down and Stopped for 1.4 s; hits in both parts did 2 to 2.6 times the damage, so both are the stagger.
    constexpr uint32_t Pulse_On = 0x08, Pulse_Value = 0x0C;
    constexpr uint32_t Node_Left = 0x00, Node_Parent = 0x08, Node_Right = 0x10, Node_Nil = 0x19, Node_Key = 0x20;
}
constexpr std::array<mem::Signature, 11> kSignatures{{
    {rva::WaypointPart, 11, {0x48, 0x8D, 0x8F, 0x90, 0x0C, 0x00, 0x00, 0x0F, 0x28, 0xCE, 0xE8}},
    {rva::GaugePart, 11, {0x48, 0x8D, 0x8F, 0x40, 0x0F, 0x00, 0x00, 0x0F, 0x28, 0xCE, 0xE8}},
    {rva::MultiLockPart, 11, {0x48, 0x8D, 0x8F, 0x10, 0x10, 0x00, 0x00, 0x0F, 0x28, 0xCE, 0xE8}},
    {rva::WaypointNode, 11, {0x48, 0x8B, 0x7B, 0x30, 0x48, 0x8D, 0x97, 0x30, 0x01, 0x00, 0x00}},
    {rva::WaypointEntry, 12, {0x48, 0x8D, 0x56, 0x70, 0x44, 0x0F, 0xB6, 0x86, 0x81, 0x00, 0x00, 0x00}},
    {rva::GaugeNode, 5, {0x48, 0x8B, 0x4B, 0x28, 0xE8}},
    {rva::GaugeEntry, 10, {0x48, 0x8D, 0x56, 0x20, 0x48, 0x8D, 0x4C, 0x24, 0x60, 0xE8}},
    {rva::MultiLockNode, 8, {0x0F, 0x28, 0xCF, 0x48, 0x8B, 0x4B, 0x28, 0xE8}},
    {rva::MultiLockEntry, 8, {0x0F, 0xB6, 0x43, 0x18, 0x0F, 0x28, 0x43, 0x20}},
    {rva::GaugeStagger, 11, {0x48, 0x8D, 0x57, 0x40, 0x48, 0x8D, 0x8E, 0x68, 0x0A, 0x00, 0x00}},
    {rva::GaugePulse, 7, {0x48, 0x8D, 0x97, 0x00, 0x01, 0x00, 0x00}},
}};
// Reads code bytes: call it once and keep the answer.
[[nodiscard]] inline bool supported(const mem::Memory& m) noexcept {
    if (!targets::supported(m) || !mem::matches(m, lockhud::kSignatures.back())) return false;  // HudDataRead
    for (const auto& s : kSignatures)
        if (!mem::matches(m, s)) return false;
    return true;
}

enum class Kind : uint8_t { waypoint, gauge, multiLock };
struct Layout {
    uint32_t part;      // inside the HUD data
    uint32_t entry;     // inside the node: the entry pointer
    uint32_t world;     // inside the entry: float xyz1
    int32_t valid;      // inside the entry: byte, or -1 when the entry has none
};
[[nodiscard]] constexpr Layout layout(Kind kind) noexcept {
    switch (kind) {
    case Kind::waypoint: return {0xC90, 0x30, 0x70, -1};
    case Kind::gauge: return {0xF40, 0x28, 0x20, 0x18};
    default: return {0x1010, 0x28, 0x20, 0x18};
    }
}
constexpr size_t kMost = 64;  // more than the HUD ever shows; a larger count is a torn or foreign list

struct Marker {
    uint64_t key{};      // the map's key: tells one marker from another across frames
    uintptr_t entry{};   // identity only, never dereference later
    mem::Vec3 world{};
    float ratio{-1};     // gauges: AP left, 0..1. -1 for the other kinds and for a value outside that
    float stagger{-1};   // gauges: how full the stagger arc is, 0..1, 1 while staggered. -1 unknown or not shown by the game
    float pulse{-1};     // gauges: pulse armour left, 0..1. -1 while there is none
    bool down{};         // gauges: staggered now
};

namespace detail {
struct Node {
    uintptr_t left{}, parent{}, right{};
    bool nil{};
};
[[nodiscard]] inline bool node(const mem::Memory& m, uintptr_t at, Node& out) noexcept {
    uint64_t links[3]{};
    uint8_t nil{};
    if (!mem::plausible(at) || !m.read(at, links, sizeof links) || !mem::get(m, at + off::Node_Nil, nil)) return false;
    out = {uintptr_t(links[0]), uintptr_t(links[1]), uintptr_t(links[2]), nil != 0};
    return mem::plausible(out.left) && mem::plausible(out.parent) && mem::plausible(out.right);
}
// The arcs of a gauge entry other than AP. What does not look as built stays unknown.
inline void arcs(const mem::Memory& m, Marker& one) noexcept {
    const uintptr_t s = one.entry + off::Gauge_Stagger, p = one.entry + off::Gauge_Pulse;
    uint8_t on{}, down{}, stopped{};
    float value{};
    if (mem::ptr(m, s + off::Stagger_ToBefore) == s + off::Stagger_Before && mem::ptr(m, s + off::Stagger_ToArc) == s + off::Stagger_Arc &&
        mem::get(m, s + off::Stagger_On, on) && mem::get(m, s + off::Stagger_Down, down) && mem::get(m, s + off::Stagger_Stopped, stopped) &&
        mem::get(m, s + off::Stagger_Value, value) && on == 1 && down <= 1 && stopped <= 1 && value >= 0.f && value <= 1.f) {
        one.down = down == 1 || (stopped == 1 && value >= 1.f);
        one.stagger = one.down ? 1.f : value;
    }
    if (mem::get(m, p + off::Pulse_On, on) && mem::get(m, p + off::Pulse_Value, value) && on == 1 && value >= 0 && value <= 1.f) one.pulse = value;
}
// The node after `at` in key order, or `head` after the last. 0 when the tree does not hold together.
[[nodiscard]] inline uintptr_t next(const mem::Memory& m, uintptr_t head, uintptr_t at, const Node& x) noexcept {
    Node n{};
    if (!node(m, x.right, n)) return 0;
    if (!n.nil) {  // leftmost of the right subtree
        uintptr_t to = x.right;
        for (size_t depth = 0; depth < kMost; ++depth) {
            Node l{};
            if (!node(m, n.left, l)) return 0;
            if (l.nil) return to;
            to = n.left;
            n = l;
        }
        return 0;
    }
    uintptr_t child = at, up = x.parent;  // climb while coming from the right
    for (size_t depth = 0; depth < kMost; ++depth) {
        if (up == head) return head;
        Node p{};
        if (!node(m, up, p) || p.nil) return 0;
        if (p.right != child) return up;
        child = up;
        up = p.parent;
    }
    return 0;
}
}

[[nodiscard]] inline uintptr_t data(const mem::Memory& m) noexcept {
    const uintptr_t fe = mem::ptr(m, m.base() + lockhud::rva::CSFeMan);
    return fe ? mem::ptr(m, fe + lockhud::off::Fe_Data) : 0;
}

// Calls each(key, entry) for every entry of one kind, in key order. False when the list changes or does
// not hold together while it is walked, or when each() says so: what was seen until then is worth nothing.
template <class Each>
[[nodiscard]] bool walk(const mem::Memory& m, Kind kind, Each&& each) noexcept {
    const uintptr_t hud = hudlist::data(m);
    if (!hud) return false;
    const Layout l = layout(kind);
    const uintptr_t head = mem::ptr(m, hud + l.part + off::Part_Head);
    uint64_t count{};
    detail::Node h{};
    if (!head || !mem::get(m, hud + l.part + off::Part_Count, count) || count > kMost || !detail::node(m, head, h) || !h.nil) return false;
    uintptr_t at = h.left;  // begin()
    for (uint64_t i = 0; i < count; ++i) {
        detail::Node x{};
        uint64_t key{};
        if (at == head || !detail::node(m, at, x) || x.nil) return false;
        const uintptr_t entry = mem::ptr(m, at + l.entry);
        if (!entry || !mem::get(m, at + off::Node_Key, key) || !each(key, entry)) return false;
        at = detail::next(m, head, at, x);
        if (!at) return false;
    }
    uint64_t after{};
    return at == head && mem::get(m, hud + l.part + off::Part_Count, after) && after == count;
}

// The markers of one kind the HUD holds now, in key order. Entries the game
// marks invalid or whose position is not a place in the world are left out.
// All or nothing: a list that changes or does not hold together while it is
// read gives 0, never half of itself. Does not check supported().
[[nodiscard]] inline size_t read(const mem::Memory& m, Kind kind, std::span<Marker> out) noexcept {
    if (out.empty()) return 0;
    const Layout l = layout(kind);
    size_t found = 0;
    const bool whole = walk(m, kind, [&](uint64_t key, uintptr_t entry) {
        Marker one{};
        float p[4]{};
        uint8_t valid = 1;
        one.key = key;
        one.entry = entry;
        if (!mem::get(m, entry + l.world, p) || (l.valid >= 0 && !mem::get(m, entry + uint32_t(l.valid), valid))) return false;
        // xyz1 is known for the lock sight's own entry, which the last two kinds share; the waypoint's w is not known yet.
        if (valid == 1 && (l.valid < 0 || p[3] == 1.f) && targets::plausiblePoint(p) && (p[0] != 0 || p[1] != 0 || p[2] != 0)) {
            if (found == out.size()) return false;  // the caller's room is the limit of what it can show
            one.world = {p[0], p[1], p[2]};
            if (kind == Kind::gauge) {
                float ratio{};
                if (!mem::get(m, one.entry + off::Gauge_Value, ratio)) return false;
                if (ratio >= 0 && ratio <= 1) one.ratio = ratio;
                detail::arcs(m, one);
            }
            out[found++] = one;
        }
        return true;
    });
    return whole ? found : 0;
}
}
