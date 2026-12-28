#pragma once
#include "body_adapter.hpp"
#include "marker_frame.hpp"
#include <span>

namespace ac6::actor_identity {
using Id=std::uint64_t;
struct Revision {
    std::uint64_t generation{},update{};
    XrTime ticket{};
    bool operator==(const Revision&) const=default;
};
constexpr bool valid(Id id) {return id && id!=UINT64_MAX;}

// Input contract for an in-process offline mission provider. All actor IDs
// must include the instance lifetime (or be unique throughout the epoch).
// The provider must read the complete current mission roster and the local
// player binding from independent simulation records under the same snapshot.
// A render serial, resource generation, account ID or model cannot substitute.
struct Control {
    Revision revision;
    Id controller{},actor{};
};
enum class Relation { unknown, friendly, hostile };
struct Actor {
    Revision revision;
    Id instance{},controller{}; // No player controller required for AI.
    unsigned model{};
    Id relativeTo{}; // Which actor the simulation evaluated hostility against.
    Relation relation{};
};
enum class State { unknown, released, locked };
struct Selection {
    Revision revision;
    Id source{},target{};
    State state{};
};
struct Pose {
    body_adapter::Bind bind;
    body_adapter::Skin spine,left,right;
};
struct Snapshot {
    Control local;
    std::span<const Actor> actors;
    Selection fcs;
    const Pose* pose{};
};
struct Result {
    TorsoStamp local;
    State lock{};
    std::optional<Id> enemy;
    std::optional<body_adapter::Packet> torso;

    // For a MarkerKey from the original widget producer. Do not turn an
    // actor pivot into a widget anchor, or require every HP bar to be locked.
    bool acceptsLock(const auto& key) const {
        return lock==State::locked && enemy && key.target==*enemy &&
               valid(key.element) && key.kind==MarkerKind::enemyLock &&
               key.stamp.time>0 && Id(key.stamp.time)==local.tick &&
               key.stamp.generation==local.generation && key.stamp.update==local.update;
    }
};

// current is the live simulation revision and open XR ticket, obtained
// independently at consumption. No caching, publication or view writes here.
inline std::optional<Result> resolve(Revision current,const Snapshot& s){
    const auto& c=s.local;
    if(current.ticket<=0 || !valid(current.generation) || !valid(current.update) ||
       c.revision!=current || !valid(c.controller) || !valid(c.actor)) return {};
    const Actor* self=nullptr;
    const Actor* selected=nullptr;
    std::size_t hits=0;
    for(const auto& a:s.actors){
        if(a.revision!=current || !valid(a.instance)) return {};
        if(a.instance==c.actor || a.controller==c.controller){
            if(self || a.instance!=c.actor || a.controller!=c.controller) return {};
            self=&a;
        }
        if(a.instance==s.fcs.target){selected=&a;++hits;}
    }
    if(!self) return {};
    Result out{};
    out.local={current.generation,current.update,Id(current.ticket),c.actor,self->model};
    const auto& f=s.fcs;
    if(f.revision==current && f.source==c.actor){
        if(f.state==State::released && !f.target) out.lock=State::released;
        if(f.state==State::locked && valid(f.target) && hits==1 && selected && selected!=self &&
           selected->relativeTo==c.actor && selected->relation==Relation::hostile){
            out.lock=State::locked;
            out.enemy=f.target;
        }
    }
    if(const auto* p=s.pose){
        const body_adapter::Input in{out.local,body_adapter::Identity::uniqueLocalMissionActor,
                                    p->bind,p->spine,p->left,p->right};
        auto packet=body_adapter::prepare(in,current.ticket);
        if(packet){
            // Include the live cover/arm displacement checks of the real
            // receiver before exposing even a diagnostic position.
            BodyFeed check;
            check.open(current.ticket);
            if(check.confirm(packet->confirmation) &&
               check.submitConfirmed(packet->frame,packet->confirmation.bind) && check.seal())
                out.torso=*packet;
        }
    }
    return out;
}
}
