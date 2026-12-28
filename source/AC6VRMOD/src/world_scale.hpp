#pragma once
#include <windows.h>
#include <cwchar>

// The world outside is shown larger than it is (BACKLOG 119): the terrain, the enemies, the friends, the own arms and legs. The cabin, the
// pilot and his hands keep their size.
//   Nothing is drawn larger. The two eyes stand closer together in the world and move less in it, by this number, about the resting eye
//   of the seat (Seat::locate, Limits::world). That is the same picture, to the pixel, as a world that is so much larger about that eye:
//   a direction stays, a distance grows. The game's own metres stay what they are: aim, ranges, the way of the seat after the torso.
//   What is in metres of the cabin and belongs to the AC has to follow: the covers over the roots of its parts (CoreCover::shown), the
//   band that takes parts away (part_fade_pass.hpp) and the frame of a cutscene (cinema.hpp). Marks and rings go through the eyes.
// The flat screen has no such eyes and stays as it was.
namespace ac6::worldscale {
inline constexpr float kShown = 1.15f;
// For trials: AC6VR_WORLD_SCALE=<percent, 50..200>.
[[nodiscard]] inline float shown() noexcept {
    static const float n = []{
        wchar_t s[8]{};
        const auto length = GetEnvironmentVariableW(L"AC6VR_WORLD_SCALE", s, 8);
        const auto percent = length && length < 8 ? wcstoul(s, nullptr, 10) : 0;
        return percent >= 50 && percent <= 200 ? float(percent)*.01f : kShown;
    }();
    return n;
}
}  // namespace ac6::worldscale
