#pragma once
// The game's multi-lock sights ("MultiLock%d" of the HUD: a missile launcher counts its locks on each enemy): how
// many there are on whom, and a way to take one off the flat HUD while the add-on shows the number at the enemy.
// Layout and evidence: docs/marker_world.md. Read from the code; no recording holds one yet.
//
// AC6 1.09.0.0. An entry of the list at HUD data +0x1010 (hud_marker_lists.hpp), 0x1C0 bytes, 16-aligned:
//   key    the lock point object of the enemy, as in the gauge list (0x140CE2975)
//   +0x18  byte valid, +0x20 float4 place in the world
//   +0x30, +0x78, +0xC0, +0x108  one part for each weapon (2, 3, 0, 1): +0x08 int locks, +0x0C float how far the next
//          one has come, 0..1, +0x10 pointer to its own +0x3C
//   +0x158 pointer to +0x1B0, +0x168 to +0x1BC, +0x170 to +0x1BD: what the display reads
//   +0x1BC byte: may be shown, +0x1BD byte: a weapon has something to show. +0x1BE, +0x1BF padding.
//
// Off the flat HUD: the pointer at +0x168 leads to that padding, which holds 0. The game then fades the whole
// sight out, as it does for one outside the screen. Given back by leading the pointer to +0x1BC again.
#include "hud_sight_hide.hpp"

namespace ac6::multilock {
namespace rva {
    constexpr uint32_t EntryVtable = 0x39589A8;
    constexpr uint32_t Construct   = 0x0E75591;  // lea rdx,[rdi+0x1b0] ; mov [rdi+0x158],rdx
    constexpr uint32_t ToShown     = 0x0E755AD;  // lea rax,[rdi+0x1bc] ; mov [rdi+0x168],rax
    constexpr uint32_t ToWeapons   = 0x0E755BB;  // lea rax,[rdi+0x1bd] ; mov [rdi+0x170],rax
    constexpr uint32_t ReadShown   = 0x0FCFA7B;  // the display: mov rax,[rbx+0x168] ; lea rcx,[rdi+8]
    constexpr uint32_t Key         = 0x0CE2975;  // mov rax,[rdi+0x10] ; mov [rbp+0x38],rax
}
namespace off {
    constexpr std::array<uint32_t, 4> Weapon{0x30, 0x78, 0xC0, 0x108};
    constexpr uint32_t Weapon_Locks = 0x08, Weapon_Next = 0x0C, Weapon_ToHas = 0x10, Weapon_Has = 0x3C;
    constexpr uint32_t ToScreen = 0x158, ToShown = 0x168, ToWeapons = 0x170;
    constexpr uint32_t Screen = 0x1B0, Shown = 0x1BC, Weapons = 0x1BD, Spare = 0x1BE;
}
constexpr std::array<mem::Signature, 5> kSignatures{{
    {rva::Construct, 14, {0x48, 0x8D, 0x97, 0xB0, 0x01, 0x00, 0x00, 0x48, 0x89, 0x97, 0x58, 0x01, 0x00, 0x00}},
    {rva::ToShown, 14, {0x48, 0x8D, 0x87, 0xBC, 0x01, 0x00, 0x00, 0x48, 0x89, 0x87, 0x68, 0x01, 0x00, 0x00}},
    {rva::ToWeapons, 14, {0x48, 0x8D, 0x87, 0xBD, 0x01, 0x00, 0x00, 0x48, 0x89, 0x87, 0x70, 0x01, 0x00, 0x00}},
    {rva::ReadShown, 11, {0x48, 0x8B, 0x83, 0x68, 0x01, 0x00, 0x00, 0x48, 0x8D, 0x4F, 0x08}},
    {rva::Key, 8, {0x48, 0x8B, 0x47, 0x10, 0x48, 0x89, 0x45, 0x38}},
}};
// Reads code bytes: call it once and keep the answer.
[[nodiscard]] inline bool supported(const mem::Memory& m) noexcept {
    if (!hudlist::supported(m)) return false;
    for (const auto& s : kSignatures)
        if (!mem::matches(m, s)) return false;
    return true;
}

struct Lock {
    uint64_t key{};     // the enemy's lock point object
    uintptr_t entry{};  // identity only, never dereference later
    mem::Vec3 point{};
    int locks{};        // of all weapons together
    float next{};       // how far the next one has come, 0..1: the furthest of the weapons
};
constexpr size_t kMost = 8;  // enemies: more than the add-on draws gauges for

namespace detail {
[[nodiscard]] inline bool entry(const mem::Memory& m, uintptr_t at) noexcept {
    using lockhud::detail::holds;
    if (!holds(m, at, m.base() + rva::EntryVtable) || !holds(m, at + off::ToScreen, at + off::Screen) || !holds(m, at + off::ToWeapons, at + off::Weapons)) return false;
    for (const auto w : off::Weapon)
        if (!holds(m, at + w + off::Weapon_ToHas, at + w + off::Weapon_Has)) return false;
    return true;
}
}

// The enemies with a lock, or with one on its way. All or nothing, as hudlist::read(); what does not look as this
// build makes it is left out, and so stays on the flat HUD.
[[nodiscard]] inline size_t read(const mem::Memory& m, std::span<Lock, kMost> out) noexcept {
    size_t used = 0;
    const bool whole = hudlist::walk(m, hudlist::Kind::multiLock, [&](uint64_t key, uintptr_t at) {
        if (used == out.size() || !key || !detail::entry(m, at)) return true;
        const auto l = hudlist::layout(hudlist::Kind::multiLock);
        Lock one{key, at};
        float p[4]{};
        uint8_t valid{};
        if (!mem::get(m, at + l.world, p) || !mem::get(m, at + uint32_t(l.valid), valid)) return false;
        if (valid != 1 || p[3] != 1.f || !targets::plausiblePoint(p)) return true;
        one.point = {p[0], p[1], p[2]};
        for (const auto w : off::Weapon) {
            int locks{};
            float next{};
            if (!mem::get(m, at + w + off::Weapon_Locks, locks) || !mem::get(m, at + w + off::Weapon_Next, next)) return false;
            if (locks < 0 || locks > 99 || !(next >= 0.f)) return true;  // not what this build holds
            one.locks += locks;
            one.next = std::max(one.next, std::min(next, 1.f));
        }
        if (one.locks > 0 || one.next > 0) out[used++] = one;
        return true;
    });
    return whole ? used : 0;
}

// Takes the entries of `drawn` out of the flat HUD and gives every other one back. Game thread, every
// frame. Returns how many are off now; `before`, what it said last, when the list cannot be walked this time.
[[nodiscard]] inline size_t hide(const mem::Memory& m, std::span<const uintptr_t> drawn, size_t before) noexcept {
    size_t gone = 0;
    const bool whole = hudlist::walk(m, hudlist::Kind::multiLock, [&](uint64_t, uintptr_t at) {
        if (!detail::entry(m, at)) return true;
        const bool away = std::find(drawn.begin(), drawn.end(), at) != drawn.end();
        if (lockhud::detail::lead(m, at + off::ToShown, at + off::Shown, at + off::Spare, uint8_t{0}, away) == lockhud::State::hidden) ++gone;
        return true;
    });
    return whole ? gone : hudlist::data(m) ? std::max(gone, before) : 0;  // no HUD data: they went with it
}
}  // namespace ac6::multilock
