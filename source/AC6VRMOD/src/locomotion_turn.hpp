#pragma once
#include "locomotion_heading.hpp"
#include "locomotion_unlocked.hpp"

namespace ac6::locomotion {
// Offline, one simulation update. A zero stick is not evidence of rest.
// A boost button cannot distinguish steerable travel from a committed dash.
struct MotorState {
    actor_identity::Revision revision{};
    RootBasis root{}; // Actual machine heading before turning, not its target.
    Mode mode{};
    DrivePhase phase{};
    SteeringRule rule{};
};
struct AcceptedMove {
    actor_identity::Control owner{};
    std::optional<Movement> value; // Missing is never converted into a centred stick.
    bool mappingConfirmed{};
};
struct SolvedSight {
    actor_identity::Revision revision{};
    actor_identity::Id source{};
    Vec worldRay{}; // Final, unit simulation FCS direction, never a marker or camera.
    AssistSetting assist{};
    std::optional<Plane> poleYaw; // Only if the game explicitly supplies it.
};

// A returned plan describes the command already updated here. The caller
// retains speed, vertical motion and turn limits. Never add the move twice.
[[nodiscard]] inline std::optional<HeadingPlan> steerUnlocked(
        ResolveV1 resolver,actor_identity::Revision current,actor_identity::Snapshot roster,
        const AcceptedMove& move,const SolvedSight& sight,const MotorState& motor,
        bool enabled,bool authority,Command& native){
    if(!enabled || !authority || !resolver || !move.value || !move.mappingConfirmed ||
       move.owner.revision!=current || move.owner.controller!=roster.local.controller ||
       move.owner.actor!=roster.local.actor || sight.revision!=current ||
       sight.source!=move.owner.actor || motor.revision!=current ||
       motor.root.translation!=TranslationBasis::world || motor.root.stamp!=native.stamp)
        return {};
    const auto root=detail::unitRoot(motor.root);
    if(!root) return {};

    const auto ray=sight.worldRay;
    if(!(std::abs(dot(ray,ray)-1.f)<1.e-4f)) return {};
    Plane yaw{ray.x,ray.z};
    if(std::hypot(ray.x,ray.z)<1.e-4f){
        if(!sight.poleYaw ||
           !(std::abs(std::hypot(sight.poleYaw->x,sight.poleYaw->z)-1.f)<1.e-4f)) return {};
        yaw=*sight.poleYaw;
    }
    const ResolvedControls controls{current,move.owner.controller,*move.value,
        {{current.generation,current.update,sight.source},yaw.x,yaw.z},
        motor.rule,sight.assist,move.mappingConfirmed,motor.phase};
    auto candidate=native;
    if(faceUnlocked(resolver,current,roster,controls,motor.mode,enabled,authority,candidate)
       !=FacingResult::independent) return {};
    auto plan=detail::headingFor(candidate,motor.root,*root);
    if(!plan) return {};
    native.front=candidate.front;
    native.facing=candidate.facing;
    return plan;
}
} // namespace ac6::locomotion
