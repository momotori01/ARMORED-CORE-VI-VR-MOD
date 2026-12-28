#pragma once
#include "body_feed.hpp"

namespace ac6::body_adapter {
// Producer contract, not a source of evidence. Only a simulation producer
// can attest these facts; neither a draw ID nor an overlay owns the local AC.
enum class Identity { unknown, synthetic, uniqueLocalMissionActor };
enum class Evidence { unknown, hypothesis, verified };
struct Bind {
    TorsoStamp stamp{};
    rig::Joints joints{};
    rig::Palette palette{};
    Evidence measured{};
};
struct Skin {
    TorsoStamp stamp{};
    // The resolved FLVER palette slot is distinct from the GPU b5 index.
    // BD8070 FLVER: 3,8,67,68,71,104. A b5 row (e.g. 11 or 13) is no
    // evidence of a shoulder mapping. The producer must prove the mapping.
    int flverSlot=-1;
    Evidence slotProof{},worldProof{};
    // Already decoded bind (rig::Joints convention) to world, units=1.
    // Translation is the image of the mesh origin, not the joint pivot.
    std::optional<Camera> world;
};
struct Input {
    TorsoStamp local{};
    Identity owner{};
    Bind bind{};
    Skin spine{},left{},right{};
};
struct Packet {
    TorsoFrame frame;
    TorsoConfirmation confirmation;
};

inline std::optional<Packet> prepare(const Input& in,XrTime ticket){
    const auto& key=in.local;
    const auto& bind=in.bind;
    const auto& table=bind.palette;
    if(ticket<=0 || uint64_t(ticket)!=key.tick || !key.generation || !key.actor || !key.update ||
       in.owner!=Identity::uniqueLocalMissionActor || !rig::stock(key.model) ||
       bind.stamp!=key || bind.measured!=Evidence::verified) return {};
    auto checked=[&](const Skin& s,unsigned joint){
        return s.stamp==key && s.slotProof==Evidence::verified && s.worldProof==Evidence::verified &&
               s.world && s.world->usable() && s.flverSlot>=0 && unsigned(s.flverSlot)<table.size &&
               table.slot[joint]==s.flverSlot && !table.depth[joint];
    };
    // Joints/Palette order: root, spine, neck, head, left, right.
    if(!checked(in.spine,1) || !checked(in.left,4) || !checked(in.right,5) ||
       in.spine.flverSlot==in.left.flverSlot || in.spine.flverSlot==in.right.flverSlot ||
       in.left.flverSlot==in.right.flverSlot)
        return {};
    const auto& j=bind.joints;
    const auto fit=rig::place(key.model,j);
    if(!fit) return {};
    constexpr float units=Limits{}.unitsPerMetre;
    auto body=BodySample::bindPose(ticket,key.model,*in.spine.world,*fit,units);
    if(!body) return {};
    auto apply=[](const Skin& s,Vec p){
        return plus(s.world->position,s.world->fromXR(scale({p.x,p.y,-p.z},units)));
    };
    // Head and neck are rigid landmarks for the torso cover, not animated
    // head bones. Independent shoulder transforms affect only cover geometry.
    auto neck=apply(in.spine,j.neck),head=apply(in.spine,j.head);
    auto left=apply(in.left,j.left),right=apply(in.right,j.right);
    if(!finite(neck) || !finite(head) || !finite(left) || !finite(right)) return {};
    return Packet{
        {key.tick,key.actor,in.spine.stamp.actor,key.model,units,body->torso,neck,head,left,right},
        {key,in.spine.stamp,in.left.stamp,in.right.stamp,bind.stamp.generation,
         bind.stamp.model,1,j,left,right}
    };
}

// For a future producer under the owning camera lock between request and write.
// Never open, seal, infer or cache a ticket here.
inline bool submit(BodyFeed& feed,const Input& in){
    const auto p=prepare(in,feed.ticket());
    return p && feed.confirm(p->confirmation) && feed.submitConfirmed(p->frame,p->confirmation.bind);
}
}
