#pragma once
#include "locomotion.hpp"
#include "manual_steam.hpp"

namespace ac6::locomotion {
// No polling. Only use the same update's consumed left action with the
// confirmed movement mapping. A Present-time trace cannot identify a player.
inline std::optional<Movement> steamMovement(Step source,menu::steam::Status status,
                                             const menu::steam::Sample& consumed,
                                             float radialDeadzone) noexcept {
    const auto& axis=consumed.sticks[0];
    constexpr int joystickMove=6;
    if(status!=menu::steam::Ok || axis.active!=1 || axis.mode!=joystickMove) return {};
    return stickMovement(source,axis.x,axis.y,radialDeadzone);
}
} // namespace ac6::locomotion
