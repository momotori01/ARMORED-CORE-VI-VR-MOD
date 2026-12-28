#pragma once
#include "locomotion_actor.hpp"

namespace ac6::locomotion {
// Offline adapter at the native, world-space motor-command boundary.
// All values must come from the current simulation update. A Steam action
// name or a controller profile is not confirmation of the user's mapping.
enum class SteeringRule { unknown, faceTravel, faceSight, scripted };
enum class AssistSetting { unknown, off, on };
enum class DrivePhase { unknown, stopped, directed, coasting, committed };
struct ResolvedControls {
    actor_identity::Revision revision{};
    actor_identity::Id controller{};
    Movement movement{}; // Accepted native movement after mapping and deadzone.
    Aim sight{};         // Final game aim, independent of render or headset pose.
    SteeringRule steering{};
    AssistSetting assist{};
    bool mappingConfirmed{};
    // Lower-level comparisons without a motor sample remain assist-off only.
    std::optional<DrivePhase> phase{};
};
enum class FacingResult { unchanged, independent };

// Requires a fresh native command each update. The caller retains all other
// motor fields, including turn-rate, acceleration, animation and collisions.
// If the engine uses a different translation basis or left-axis mapping,
// leave the entire command alone. Never try to correct it with another input.
[[nodiscard]] inline FacingResult faceUnlocked(
        ResolveV1 resolver, actor_identity::Revision current, actor_identity::Snapshot roster,
        const ResolvedControls& controls, Mode mode, bool enabled, bool authority,
        Command& native){
    namespace ai=actor_identity;
    constexpr auto skip=FacingResult::unchanged;
    if(!enabled || !authority || !resolver || !controls.mappingConfirmed ||
       controls.revision!=current || controls.controller!=roster.local.controller ||
       controls.steering!=SteeringRule::faceTravel ||
       (controls.assist!=AssistSetting::off && controls.assist!=AssistSetting::on) ||
       native.facing!=Facing::native || native.stamp!=controls.movement.stamp ||
       native.stamp!=controls.sight.stamp) return skip;
    roster.pose=nullptr;
    const auto self=ai::resolve(current,roster);
    if(!self || self->lock!=ai::State::released ||
       native.stamp!=Step{current.generation,current.update,self->local.actor}) return skip;
    if(mode!=Mode::walking && mode!=Mode::boosting && mode!=Mode::airborne) return skip;
    // Check the supplied target, not the machine's current orientation.
    // A different target while moving may be an intervening native action.
    const float speed=std::hypot(native.travel.x,native.travel.z);
    const float facing=std::hypot(native.front.x,native.front.z);
    if(!(speed<=1.00001f && std::isfinite(facing))) return skip;
    // An enabled assist can have no selection. Require the explicit release
    // above and a steerable motor update. Never alter assist or infer a target.
    if(!controls.phase){
        if(controls.assist!=AssistSetting::off) return skip;
    }else if(*controls.phase==DrivePhase::stopped){
        if(mode!=Mode::walking || controls.movement.right!=0 || controls.movement.forward!=0 ||
           native.travel!=Plane{} || facing<1.e-4f) return skip;
    }else if(*controls.phase!=DrivePhase::directed ||
             !(std::hypot(controls.movement.right,controls.movement.forward)>1.e-5f) ||
             !(speed>1.e-5f)) return skip;
    if(speed>1.e-5f && (!(facing>1.e-5f) ||
       !(std::hypot(native.travel.x/speed-native.front.x/facing,
                    native.travel.z/speed-native.front.z/facing)<=1.e-4f))) return skip;
    const Local local{native.stamp,1,mode,1,1};
    Command proposed=native;
    if(resolver(&local,&controls.movement,&controls.sight,&proposed)!=Result::applied ||
       proposed.stamp!=native.stamp || proposed.facing!=Facing::independent) return skip;
    const auto norm=std::hypot(controls.sight.x,controls.sight.z);
    if(!(norm>=1.e-4f && std::isfinite(norm)) ||
       !(std::hypot(proposed.front.x-controls.sight.x/norm,
                    proposed.front.z-controls.sight.z/norm)<=1.e-5f) ||
       !(std::hypot(proposed.travel.x-native.travel.x,
                    proposed.travel.z-native.travel.z)<=1.e-5f)) return skip;
    // Preserve even sub-threshold differences in the game's own command.
    native.front=proposed.front;
    native.facing=Facing::independent;
    return FacingResult::independent;
}
} // namespace ac6::locomotion
