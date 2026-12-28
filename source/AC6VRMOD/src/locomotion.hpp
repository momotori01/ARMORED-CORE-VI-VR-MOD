#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <type_traits>

// Apply to the locally controlled character's command after the game's own
// movement deadzone and aim update, before motor/turn/animation integration.
// No view, HMD, target, button, or camera state enters this interface.
namespace ac6::locomotion {
struct Step {
    std::uint64_t generation{},update{},actor{};
    bool operator==(const Step&) const=default;
    bool valid()const{return generation && update && actor;}
};
enum class Mode : std::uint32_t {
    unknown,walking,boosting,airborne,menu,paused,cinema,scripted,staggered,dead
};
struct Local {
    Step stamp{};
    std::uint32_t owners{};
    Mode mode{};
    std::uint32_t enabled{},playerAuthority{};
};
struct Movement {
    Step stamp{};
    float right{},forward{}; // signed, resolved player axes, not velocities
};
// For consumed, unprocessed axes only. A pre-resolved movement input goes
// directly to separate() so the deadzone is never applied twice.
inline std::optional<Movement> stickMovement(Step source,float right,float forward,
                                             float radialDeadzone) noexcept {
    if(!source.valid() || !(radialDeadzone>=0 && radialDeadzone<1) ||
       !(std::abs(right)<=1.f && std::abs(forward)<=1.f)) return {};
    const float len=std::hypot(right,forward);
    if(len<=radialDeadzone) return Movement{source,0,0};
    const float gain=(std::min(1.f,len)-radialDeadzone)/((1.f-radialDeadzone)*len);
    return Movement{source,right*gain,forward*gain};
}
struct Aim {
    Step stamp{};
    // Game's final horizontal sight direction (+X right, +Z forward).
    // Supply resolved yaw even at a pitch pole, or leave absent.
    float x{},z{};
};
struct Plane {
    float x{},z{};
    bool operator==(const Plane&)const=default;
};
enum class Facing : std::uint32_t { native,independent };
struct Command {
    Step stamp{};
    Plane travel{},front{}; // world-space unit-disc input, unit heading
    Facing facing{};
    bool operator==(const Command&)const=default;
};
static_assert(sizeof(Local)==40 && sizeof(Movement)==32 && sizeof(Aim)==32 && sizeof(Command)==48);
static_assert(std::is_trivially_copyable_v<Local> && std::is_trivially_copyable_v<Movement> &&
              std::is_trivially_copyable_v<Aim> && std::is_trivially_copyable_v<Command>);
enum class Result : std::uint32_t { applied,inactive,unknownOwner,stale,invalidMove,missingAim,alreadyApplied };
// The simulation supplies its current player and command stamps independently.
// Do not derive a simulation step from an XR frame, packet number or Present.
using ResolveV1=Result (*)(const Local*,const Movement*,const Aim*,Command*) noexcept;
[[nodiscard]] inline Result separate(const Local& local,const Movement& move,
                                     const Aim& aim,Command& motor) noexcept {
    if(local.enabled!=1 || local.playerAuthority!=1 ||
       (local.mode!=Mode::walking && local.mode!=Mode::boosting && local.mode!=Mode::airborne))
        return Result::inactive;
    if(local.owners!=1 || !local.stamp.valid()) return Result::unknownOwner;
    if(local.stamp!=move.stamp || local.stamp!=aim.stamp || local.stamp!=motor.stamp)
        return Result::stale;
    if(motor.facing!=Facing::native) return Result::alreadyApplied;
    if(!(std::abs(move.right)<=1.f && std::abs(move.forward)<=1.f)) return Result::invalidMove;
    const float len=std::hypot(aim.x,aim.z);
    if(!std::isfinite(len) || len<1e-4f) return Result::missingAim;
    const Plane f{aim.x/len,aim.z/len};
    const float magnitude=std::hypot(move.right,move.forward);
    const float gain=magnitude>1.f ? 1.f/magnitude : 1.f;
    const float side=move.right*gain, advance=move.forward*gain;
    // Right in this basis is (f.z, -f.x). No facing-from-travel rule,
    // including on reverse, stopping, or when switching the aim source.
    const Plane travel{side*f.z+advance*f.x,advance*f.z-side*f.x};
    motor={local.stamp,travel,f,Facing::independent};
    return Result::applied;
}
inline Result resolve(const Local* local,const Movement* move,const Aim* aim,Command* motor) noexcept {
    if(!local || !move || !aim || !motor) return Result::inactive;
    return separate(*local,*move,*aim,*motor);
}
} // namespace ac6::locomotion
