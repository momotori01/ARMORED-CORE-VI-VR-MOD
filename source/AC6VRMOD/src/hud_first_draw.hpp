#pragma once
// The first draw into the picture of the game's interface (hud.cpp, [HUD] FirstDraw = 1).
//
// hud.cpp comes from ELDEN RING, whose interface is drawn over the finished frame: the first draw into that target is
// the frame, and it stays. AC6 draws its interface into a picture of its own and puts the two together later, so there
// the first draw is a part of the interface, the frame of the ACS gauge. It stayed in both eyes' pictures: an empty
// grey bar in three parts, straight ahead of the head and low, left of the middle in one eye and right of it in the other.
//
// 398 recorded frames of the AC TEST (2026-12-22 and 23): 51,219 draws into the interface's picture, all indexed or of
// 6 vertices, the first always the same indexed one. What covers a whole picture is a draw of 3 or 4 vertices, with no
// exception, and so is the one that puts frame and interface together. The title and the menus may still have that one
// first in the target, so the shape decides, not the target.
#include "hud_stage.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ac6::hudfirst {

// `n`: the draw's place in the target this frame, from 1. `keep`: how many may be the frame's own. `kind`: 0 for a plain
// draw, 1 for an indexed one, 2 for an indirect one (hud.cpp's DrawCall).
inline bool framesOwn(int n, int keep, int kind, uint32_t vertices) {
    return n <= keep && kind == 0 && vertices <= 4;
}

// The frame of the ACS gauge must not come up on the instrument panel, which draws an outline of its own there, fitted to
// this one (src/cockpit.cpp). 42h knew it by its 228 indices, the number of every record; but all records are of a game at
// 1920x1080, and at 2560x1440 the white frame lay over the panel's outline (2026-12-24). So nothing is asked of the draw:
// the first one of the interface goes to the panel like any other, and before the next one on the same list the part of
// the picture that the panel shows as the ACS track is wiped. Until then only the first draw can have left anything in it
// (406 records of 406: the second draw follows on the same list, with nothing between them). Whatever else comes first one
// day keeps all of itself but that strip.
struct Band { int32_t left{}, top{}, right{}, bottom{}; };   // pixels; right and bottom are the first ones outside
inline Band acsTrack(uint32_t w, uint32_t h) {
    const HudStage s = HudStage::of(w, h);
    const float kx = s.width / 1920, ky = s.height / 1080;
    // The strip cockpit.cpp cuts out for the track, and a pixel more: it is read with a filter.
    const auto low = [](float v) { return (std::max)(0, int32_t(std::floor(v + .01f)) - 1); };
    const auto high = [](float v, uint32_t end) { return (std::min)(int32_t(end), int32_t(std::ceil(v - .01f)) + 1); };
    return {low(s.left + 742 * kx), low(s.top + 890 * ky), high(s.left + 1179 * kx, w), high(s.top + 908 * ky, h)};
}

// For the log: what the first draw is, when that is news. Called under hud.cpp's lock.
struct Told {
    uint32_t count{}, w{}, h{};
    int kind{-1}, left{8};   // lines
    bool news(int k, uint32_t c, uint32_t width, uint32_t height) {
        if (left <= 0 || (k == kind && c == count && width == w && height == h)) return false;
        kind = k, count = c, w = width, h = height, --left;
        return true;
    }
};
inline Told told;

} // namespace ac6::hudfirst
