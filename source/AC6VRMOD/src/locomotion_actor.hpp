#pragma once
#include "actor_identity.hpp"
#include "locomotion.hpp"

namespace ac6::locomotion {
// Supply a simulation snapshot, the independently current update, and the
// movement, solved horizontal sight and command actually consumed in it.
// Reuse the roster check without requesting torso reconstruction. Neither
// an enemy position nor a lock transition can become the facing direction.
[[nodiscard]] inline Result resolveActor(ResolveV1 resolver,actor_identity::Revision current,
        actor_identity::Snapshot roster,Mode mode,bool enabled,bool authority,
        const Movement& movement,const Aim& sight,Command& command){
    if(!resolver || !enabled || !authority) return Result::inactive;
    roster.pose=nullptr;
    const auto self=actor_identity::resolve(current,roster);
    if(!self) return Result::unknownOwner;
    const auto& key=self->local;
    const Local local{{key.generation,key.update,key.actor},1,mode,1,1};
    return resolver(&local,&movement,&sight,&command);
}
} // namespace ac6::locomotion
