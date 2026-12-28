#pragma once
// What the HUD shows only now and then, out of the game's memory: the window of the desktop cockpit keeps such a part at the
// game's own place and size while it is there (desktop::pins), and leaves the place to the circle and the targets otherwise.
// Read only. From the code of 1.09.0.0 (docs/ac6_memory_map.md); where something does not fit, the part counts as not there
// and goes with the circle like the rest: smaller, but whole.
#include "ac6_mem.hpp"
#include <algorithm>
#include <array>
#include <cstdint>

namespace ac6::desktop {
namespace rva {
    constexpr uint32_t Talk  = 0x4F348C8;   // the manager of everything that is said (static)
    constexpr uint32_t FeMan = 0x4E15708;   // CSFeMan* (static)
}
namespace off {
    // Three kinds speak, each with a part of its own (Say_*), and all of them can have captions:
    constexpr uint32_t Talk_Mission = 0x5350;   // what the mission's scripts have said over the radio; its +0 says it
    constexpr uint32_t Talk_Battle  = 0x5280;   // what is said by itself in a fight: says it
    constexpr uint32_t Talk_Last    = 0x51F0;   // int32: who spoke last, -1 nobody in particular. The talk scripts' own speakers are many and
    constexpr uint32_t Talk_Shown   = 0x51D8;   // byte: with captions. They write it in every frame while they speak, and clear it; the two above leave it
    constexpr uint32_t Say_Who      = 0x00;     // int32, as in Talk_Last
    constexpr uint32_t Say_Text     = 0x34;     // int32: the caption in sight, 0 none
    constexpr uint32_t Say_Shown    = 0x2F;     // byte: with captions
    constexpr uint32_t Fe_Data      = 0x3620;   // the HUD's data
    constexpr uint32_t Data_Seconds = 0x760;    // int32: what is left of the mission's time, -1 without a limit
    constexpr uint32_t Fe_Bosses    = 0x3A30, Fe_BossStep = 0x20;   // three gauges: int32 name, -1 none
}
constexpr std::array<mem::Signature, 6> kHudSites{{
    {0x17BC527, 12, {0x48, 0x8B, 0x8B, 0x50, 0x53, 0x00, 0x00, 0x48, 0x85, 0xC9, 0x74, 0x09}},        // mov rcx,[rbx+5350h]
    {0x1781B4A, 14, {0x83, 0x7B, 0x34, 0x00, 0x48, 0x8D, 0x53, 0x34, 0x7E, 0x0C, 0x44, 0x8B, 0x43, 0x38}},   // cmp dword [rbx+34h],0
    {0x1781BAB, 10, {0x48, 0x8B, 0x05, 0x16, 0x2D, 0x7B, 0x03, 0x48, 0x85, 0xC0}},                    // mov rax,[Talk]
    {0x0CFFB72, 11, {0x41, 0xC7, 0x86, 0x60, 0x07, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF}},              // mov dword [r14+760h],-1
    {0x17BC479, 7, {0x48, 0x8D, 0x8B, 0x78, 0x52, 0x00, 0x00}},                                       // lea rcx,[rbx+5278h]: its +8 speaks in a fight
    {0x17818B9, 16, {0x8B, 0x47, 0x10, 0x89, 0x83, 0xF0, 0x51, 0x00, 0x00, 0x40, 0x88, 0xAB, 0xD8, 0x51, 0x00, 0x00}},   // mov [rbx+51F0h],eax ; mov [rbx+51D8h],bpl
}};
[[nodiscard]] inline bool hudKnown(const mem::Memory& m) noexcept {
    return m.base() && std::all_of(kHudSites.begin(), kHudSites.end(), [&](const auto& s) { return mem::matches(m, s); });
}

struct OnHud {
    bool speech{}, time{}, boss{};
    bool operator==(const OnHud&) const = default;
};
// Present thread, a racy snapshot: some twenty reads.
[[nodiscard]] inline OnHud onHud(const mem::Memory& m) noexcept {
    OnHud now;
    const auto talk = mem::ptr(m, m.base() + rva::Talk), radio = talk ? mem::ptr(m, talk + off::Talk_Mission) : 0,
               says = radio ? mem::ptr(m, radio) : 0, fight = talk ? mem::ptr(m, talk + off::Talk_Battle) : 0;
    const auto last = talk ? mem::getOr<int32_t>(m, talk + off::Talk_Last, -1) : -1;
    bool script = last != -1 && mem::getOr<uint8_t>(m, talk + off::Talk_Shown, 0) == 1;
    for (const auto s : {says, fight}) {
        if (!s) continue;
        now.speech |= mem::getOr<int32_t>(m, s + off::Say_Text, 0) > 0 && mem::getOr<uint8_t>(m, s + off::Say_Shown, 0) == 1;
        script &= mem::getOr<int32_t>(m, s + off::Say_Who, -1) != last;   // the mark of one of these two stays after its last word
    }
    now.speech |= script;
    const auto fe = mem::ptr(m, m.base() + rva::FeMan), data = fe ? mem::ptr(m, fe + off::Fe_Data) : 0;
    now.time = data && mem::getOr<int32_t>(m, data + off::Data_Seconds, -1) >= 0;
    for (uint32_t i = 0; fe && i < 3; ++i) now.boss |= mem::getOr<int32_t>(m, fe + off::Fe_Bosses + i * off::Fe_BossStep, -1) != -1;
    return now;
}
// A part goes from the picture a moment after its data: the game fades it out, and between two sentences there is no text.
class Lingers {
    std::array<uint64_t, 3> until{};
public:
    [[nodiscard]] OnHud at(const OnHud& now, uint64_t ms) noexcept {
        const auto stays = [&](size_t i, bool on) { if (on) until[i] = ms + 500; return on || ms < until[i]; };
        return {stays(0, now.speech), stays(1, now.time), stays(2, now.boss)};
    }
};
}  // namespace ac6::desktop
