#pragma once
// A picture from the time in which a mission's world is taken down is not drawn a second time for the right eye.
//
// The right eye is the frame's own commands once more (replay_stereo.cpp). When a mission is left, lost or closed with the game, the
// game takes the world apart and releases what the mission was made of, in a few long frames. The commands of such a frame must not
// run again: on 2026-12-24 05:45 and 05:49 the graphics card did not come out of the second run, Windows built the display driver
// anew, and the game ended (docs/performance.md, "the end of a mission").
//
// The replay asks for this (GameERWorldDying), but the answer was only "is the seat's picture shown", and that follows several frames
// later. What hid it: these frames mostly take 62 to 91 ms, and a frame of more than 60 ms loses its right eye anyway (SignalWatchdog).
// The faster the frames, the less that helps.
//
// 42k asked "is the player's AC still there". That is too late: the game begins 0.06 to 0.26 s earlier, and two or three right eyes were
// drawn in between at nearly every end. On 2026-12-25 06:50 the last of them did not come back. The game says itself when it begins:
// the step that runs the map goes from 17 (MoveMap) to 18 (Cleanup) and 19 (Finish). In the exe there is one way there, 0x141272122,
// taken by every end (the menu, a restart, a checkpoint, the AC lost, the mission won, the game closed), and no way back: the step
// ends, and the next map begins with a new one at 0.
//
// No setting: nobody would want it off. Nothing to see: the picture goes flat a moment later, as before.
#include "ac6_mem.hpp"

namespace ac6::worldends {

// mock: the garage's own test pictures, without a headset. known: the game's memory can be read. loading: there was no AC of the player when
// the last picture went out. there: there is one now, asked right before the right eye - the frame in which it goes counts too.
// down: the map's step is at its end (Watch).
[[nodiscard]] constexpr bool leaves(bool mock, bool known, bool loading, bool there, bool down) noexcept {
    return !mock && known && (loading || !there || down);
}

// The way from the exe's static to the step that runs the map. Every step must have the table of its class.
struct Step { uint32_t table, next; };
inline constexpr uint32_t kMain = 0x4E2C610;
inline constexpr Step kWay[]{
    {0x3B27F20, 0x138},   // CSSystemStep
    {0x3B191E8, 0x980},   // CSSoundStep
    {0x3A536B8, 0x108},   // GameRootStep
    {0x3A62D80, 0x2D0},   // TitleStep
    {0x3A56450, 0x0E0},   // InGameStep
};
inline constexpr uint32_t kMapTable = 0x3A5CFA0;   // MoveMapStep
inline constexpr uint32_t kState = 0x48;           // the state it is in, and behind it the one it goes to
inline constexpr int kPlay = 17, kCleanup = 18, kFinish = 19;

// unknown: not read, or not what is expected. none: no map, or its step has finished. lives: on its way up, or in play.
enum class Map { unknown, none, lives, goes };
struct Look { Map map{Map::unknown}; int32_t now{-1}, next{-1}; };

[[nodiscard]] constexpr Map judge(int32_t now, int32_t next) noexcept {
    const auto end = [](int32_t s) { return s == kCleanup || s == kFinish; };
    const auto up = [](int32_t s) { return s >= 0 && s <= kPlay; };
    if (end(now) || end(next)) return Map::goes;       // the next one changes first, the game begins at its next update
    if (now == -1 && next == -1) return Map::none;
    return up(now) && up(next) ? Map::lives : Map::unknown;
}

[[nodiscard]] inline Look look(const mem::Memory& m) noexcept {
    const auto is = [&](uintptr_t step, uint32_t table) {
        uintptr_t v{};
        return mem::plausible(step) && mem::get(m, step, v) && v == m.base() + table;
    };
    uintptr_t at = m.base() + kMain, step{};
    for (const auto& s : kWay) {
        if (!mem::get(m, at, step) || !is(step, s.table)) return {};
        at = step + s.next;
    }
    if (!mem::get(m, at, step)) return {};
    if (!step) return {Map::none};
    struct { int32_t now, next; } state{};
    if (!is(step, kMapTable) || !mem::get(m, step + kState, state)) return {};
    return {judge(state.now, state.next), state.now, state.next};
}

// Only a step that is clearly at 18 or 19 begins it. It lasts while that step finishes and while there is no map at all. A new map ends it,
// and so does anything that cannot be read: then the older question stands alone, as before.
class Watch {
    bool down_{};
public:
    Look last;
    [[nodiscard]] bool down() const noexcept { return down_; }
    bool ask(const mem::Memory& m) noexcept {
        last = look(m);
        if (last.map != Map::none) down_ = last.map == Map::goes;
        return down_;
    }
};

} // namespace ac6::worldends
