#pragma once
#include "actor_identity.hpp"
#include "coop_lobby.hpp"

namespace ac6::armtrace {
// A local, post-remap sample from the same simulation update. A manifest,
// packet number, lobby member ID or Present-time recording cannot supply it.
class WeaponRoute {
    using Id=CoopLobby::Id;
    Id self{},actor{},session{},plan{};
    XrTime time{};
public:
    enum class Key { Unknown, LT, RT, LB, RB, Other };
    struct Mapping {
        actor_identity::Revision stamp{};
        Id pilot{},controller{},machine{},session{},plan{};
        unsigned slot=~0u;
        Key leftArm{},rightArm{},leftShoulder{},rightShoulder{};
        bool consumedXInput{},exclusive{};
    };
    static WeaponRoute confirm(actor_identity::Revision current,actor_identity::Snapshot roster,
                               const Mapping& accepted){
        namespace ai=actor_identity;
        if(accepted.stamp!=current || !accepted.consumedXInput || !accepted.exclusive ||
           accepted.slot!=0 || !ai::valid(accepted.pilot) || !accepted.session || !accepted.plan ||
           accepted.controller!=roster.local.controller || accepted.machine!=roster.local.actor ||
           accepted.leftArm!=Key::LT || accepted.rightArm!=Key::RT ||
           accepted.leftShoulder!=Key::LB || accepted.rightShoulder!=Key::RB) return {};
        roster.pose=nullptr;
        if(!ai::resolve(current,roster)) return {};
        WeaponRoute route;
        route.self=accepted.pilot;
        route.actor=accepted.machine;
        route.session=accepted.session;
        route.plan=accepted.plan;
        route.time=current.ticket;
        return route;
    }
    bool matches(const CoopLobby::Roster& flight,Id pilot,Id machine,XrTime when) const {
        return time>0 && time==when && self==pilot && actor==machine &&
               session==flight.sessionId && plan==flight.sortie;
    }
};
} // namespace ac6::armtrace
