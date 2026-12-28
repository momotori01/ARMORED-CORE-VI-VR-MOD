#pragma once
#include "locomotion_actor.hpp"

namespace ac6::locomotion {
// Offline adapter for a motor whose translation basis has been established.
// A root basis must be the one actually used to convert movement this update
// (after native steering if steering precedes translation). Never use an eye,
// a predicted heading, a render matrix or the previous command for this.
enum class TranslationBasis { unknown, world, machine };
struct RootBasis {
    Step stamp{};
    Plane front{};
    TranslationBasis translation{};
};
struct HeadingPlan {
    Step stamp{};
    TranslationBasis translation{};
    Plane move{};        // world X/Z or machine right/forward, per translation
    Plane worldFront{};  // native steering's target, always in world space
    std::optional<float> yawError; // radians. At 180 degrees the turn side is ambiguous.
};

namespace detail {
inline std::optional<Plane> unitRoot(const RootBasis& root){
    if(root.translation!=TranslationBasis::world && root.translation!=TranslationBasis::machine)
        return {};
    const float norm=std::hypot(root.front.x,root.front.z);
    if(!std::isfinite(norm) || norm<1.e-4f)
        return {};
    return Plane{root.front.x/norm,root.front.z/norm};
}
// Share the signed steering error without invoking the resolver a second time.
inline std::optional<HeadingPlan> headingFor(const Command& c,const RootBasis& root,Plane f){
    if(c.stamp!=root.stamp || c.facing!=Facing::independent ||
       !(std::abs(std::hypot(c.front.x,c.front.z)-1.f)<1.e-4f) ||
       !(std::hypot(c.travel.x,c.travel.z)<=1.0001f)) return {};
    auto local=[&](Plane v){return Plane{v.x*f.z-v.z*f.x,v.x*f.x+v.z*f.z};};
    const auto target=local(c.front);
    HeadingPlan plan{root.stamp,root.translation,
                     root.translation==TranslationBasis::world?c.travel:local(c.travel),c.front,{}};
    if(target.z>=0 || std::abs(target.x)>1.e-5f)
        plan.yawError=std::atan2(target.x,target.z);
    return plan;
}
} // namespace detail

// No gameplay writes. This returns one candidate for a confirmed controller.
// Never apply move twice or use yawError as a stick or an angular velocity.
[[nodiscard]] inline std::optional<HeadingPlan> planHeading(
        ResolveV1 resolver,actor_identity::Revision current,actor_identity::Snapshot roster,
        Mode mode,bool enabled,bool authority,const Movement& move,const Aim& sight,
        const RootBasis& root){
    const auto f=detail::unitRoot(root);
    if(!f || root.stamp!=move.stamp || root.stamp!=sight.stamp) return {};
    Command c{root.stamp};
    if(resolveActor(resolver,current,roster,mode,enabled,authority,move,sight,c)!=Result::applied)
        return {};
    return detail::headingFor(c,root,*f);
}
} // namespace ac6::locomotion
