#pragma once
// The pilot's own scan (AC6 1.09.0.0), read only: how long it still shows what it has found, how far it reaches, and whether the pilot
// has asked for it or AUTO SCAN of the cabin. For the names over the friends' ACs (BACKLOG 188, marker_native.hpp).
//
// CSChrScanModule, slot +0x1F8 of a character's modules, from the code (docs/marker_world.md):
//   +0x10  byte   kind of the head's scanner: 0 finds in every frame while it shows, 1 once, at the start
//   +0x14  float  seconds that it still shows, counted down once +0x18 is over
//   +0x18  float  seconds from the press until it shows
//   +0x1C  int    how wide it is, degrees from side to side, level
//   +0x20  float  how far it reaches, metres
// The press fills them from the part of the head (exe+0x8E9D30), every frame counts them down (exe+0x8EA000). An enemy is found within
// +0x20 of the AC, in any direction up or down, and within half of +0x1C of where the AC faces (exe+0x8E9BA0). The same is asked here
// for the friends, whom the game itself does not mark.
#include "ac6_mem.hpp"
#include "friend_tags.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace ac6::scan {
namespace rva {
    constexpr uint32_t Vtable = 0x38258D0;
}
namespace off {
    constexpr uint32_t Mod_Scan = 0x1F8, Mod_Owner = 0x08;
    constexpr uint32_t Kind = 0x10, Left = 0x14, Wait = 0x18, Cone = 0x1C, Range = 0x20;
}
constexpr std::array<mem::Signature, 4> kSites{{
    {0x08EA018, 16, {0x0F, 0xB6, 0x41, 0x10, 0x48, 0x8B, 0xD9, 0x84, 0xC0, 0x75, 0x6E, 0xF3, 0x0F, 0x10, 0x41, 0x18}},  // movzx eax,[rcx+10h] .. movss xmm0,[rcx+18h]
    {0x074B388, 14, {0x48, 0x8B, 0x83, 0x20, 0x03, 0x00, 0x00, 0x48, 0x8B, 0x88, 0xF8, 0x01, 0x00, 0x00}},              // mov rax,[rbx+320h] ; mov rcx,[rax+1F8h]
    {0x08E9DCF, 16, {0x0F, 0xB6, 0x81, 0x40, 0x03, 0x00, 0x00, 0x88, 0x47, 0x10, 0x8B, 0x81, 0x3C, 0x03, 0x00, 0x00}},  // [rdi+10h] from the part ; then [rdi+14h]
    {0x08E9DE2, 16, {0x0F, 0xB7, 0x81, 0x36, 0x03, 0x00, 0x00, 0x89, 0x47, 0x1C, 0x8B, 0x81, 0x38, 0x03, 0x00, 0x00}},  // [rdi+1Ch] ; then [rdi+20h]
}};
[[nodiscard]] inline bool supported(const mem::Memory& m) noexcept {
    return m.base() && std::all_of(kSites.begin(), kSites.end(), [&](const auto& s) { return mem::matches(m, s); });
}
struct Reading {
    uintptr_t module{};
    uint8_t kind{};
    float left{}, wait{}, range{};
    int cone{};
    [[nodiscard]] bool shows() const noexcept { return wait <= 0 && left > 0; }
};
[[nodiscard]] inline std::optional<Reading> read(const mem::Memory& m, uintptr_t chr) noexcept {
    Reading r;
    r.module = mem::module(m, chr, off::Mod_Scan);
    uintptr_t table{};
    if (!r.module || !mem::get(m, r.module, table) || table != m.base() + rva::Vtable || mem::ptr(m, r.module + off::Mod_Owner) != chr) return {};
    if (!mem::get(m, r.module + off::Kind, r.kind) || !mem::get(m, r.module + off::Left, r.left) || !mem::get(m, r.module + off::Wait, r.wait) ||
        !mem::get(m, r.module + off::Cone, r.cone) || !mem::get(m, r.module + off::Range, r.range)) return {};
    if (r.kind > 1 || !std::isfinite(r.left + r.wait + r.range) || r.left > 600 || r.wait > 600 || r.range < 0 || r.range > 100000 || r.cone < 0 || r.cone > 360) return {};
    return r;
}
// The game's own rule. `own`: the AC that scans, its feet and the way it faces.
[[nodiscard]] inline bool reaches(const Reading& r, const mem::Pose& own, const mem::Vec3& at) noexcept {
    const float x = at.x - own.position.x, y = at.y - own.position.y, z = at.z - own.position.z, level = std::hypot(x, z);
    if (!(r.range > 0) || !(x * x + y * y + z * z <= r.range * r.range)) return false;
    // The model's back is +Z.
    const auto& q = own.orientation;
    const float fx = -2 * (q.x * q.z + q.w * q.y), fz = -(1 - 2 * (q.x * q.x + q.y * q.y)), n = std::hypot(fx, fz);
    if (r.cone >= 360 || !(level > .01f) || !(n > .01f)) return true;
    return (x * fx + z * fz) / (level * n) > std::cos(float(r.cone) * .5f * .0174532925f);
}

// Game thread, once a frame: how strongly the name over each friend's AC is seen now, 0 to 1. Only after a scan of the pilot's own: AUTO SCAN
// scans again whenever it can, and the names would never go.
class Echo {
    uintptr_t of{};
    float wait{}, left{};
    bool mine{};
    std::optional<int64_t> since;           // when it began to show
    std::array<bool, friendtags::kMost> found{};
public:
    using Each = std::array<float, friendtags::kMost>;
    static constexpr int64_t kPressed = 1000;           // ms. AUTO presses every half second for as long as it is on: a scan that begins this soon after is its own
    static constexpr float kComes = 150, kGoes = .5f;   // ms to its full strength; the last seconds, in which it goes
    // `pressed`: when AUTO has pressed last, nothing for never. `near_`: whom the scan reaches now (reaches()).
    [[nodiscard]] Each step(const std::optional<Reading>& r, int64_t now, std::optional<int64_t> pressed, const std::array<bool, friendtags::kMost>& near_) noexcept {
        Each out{};
        if (!r) { *this = {}; return out; }
        begun_ = r->module == of && (r->wait > wait + .02f || r->left > left + .02f);
        if (r->module != of || begun_) {
            mine = begun_ && !(pressed && now - *pressed < kPressed);
            since.reset();
            found = {};
        }
        of = r->module; wait = r->wait; left = r->left;
        if (!mine || !r->shows()) { if (since) since.reset(), mine = false; return out; }
        const bool first = !since;
        if (first) since = now;
        const float k = std::clamp(float(now - *since) / kComes, 0.f, 1.f) * std::clamp(r->left / kGoes, 0.f, 1.f);
        for (size_t i = 0; i < out.size(); ++i) {
            if (near_[i] && (first || r->kind == 0)) found[i] = true;
            if (found[i]) out[i] = std::max(k, .02f);
        }
        return out;
    }
    [[nodiscard]] bool begun() const noexcept { return begun_; }      // with the last step(), for the log
    [[nodiscard]] bool own() const noexcept { return mine; }
private:
    bool begun_{};
};
}  // namespace ac6::scan
