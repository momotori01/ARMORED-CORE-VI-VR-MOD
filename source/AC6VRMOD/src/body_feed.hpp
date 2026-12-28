#pragma once
#include "rig_anchor.hpp"

namespace ac6 {
// Synchronous input from a local simulation producer. Positions are world
// units. Basis rows are world-space unit vectors, right/up/forward. The
// spine origin is NOT the mesh origin or the current camera position.
struct TorsoFrame {
    uint64_t tick,localActor,actor;
    uint32_t model;
    float units;
    Camera spine;
    Vec neck,head,left,right;
};
static_assert(sizeof(TorsoFrame)==128);

// Preserve source metadata until both shoulders and the torso are joined.
// tick is the XR ticket. update and generation belong to the simulation.
struct TorsoStamp {
    uint64_t generation,update,tick,actor;
    uint32_t model;
    bool operator==(const TorsoStamp&)const=default;
};
struct TorsoConfirmation {
    TorsoStamp local,torso,left,right;
    uint64_t bindGeneration;
    uint32_t bindModel,unique; // exactly one local mission actor and one measured bind
    rig::Joints bind;
    Vec leftPoint,rightPoint;
};
struct MountSource {
    unsigned model{};
    uint64_t actor{},generation{};
    bool operator==(const MountSource&)const=default;
};

class BodyFeed {
    XrTime time{};
    uint64_t owner{};
    std::optional<BodySample> sample;
    std::optional<TorsoConfirmation> confirmed;
    bool conflict{},sealed{};
public:
    void open(XrTime next){ *this={};time=next; }
    XrTime ticket()const{return sealed || conflict?0:time;}
    MountSource source(unsigned model)const{
        if(!model || !sealed || conflict || !sample) return {model};
        return {model,owner,confirmed?confirmed->local.generation:0};
    }
    bool confirm(const TorsoConfirmation& c){
        const auto& k=c.local;
        if(!ticket() || k.tick!=uint64_t(time)) return false;
        if(confirmed || owner || c.unique!=1 || !k.generation || !k.update || !k.actor ||
           k!=c.torso || k!=c.left || k!=c.right || c.bindGeneration!=k.generation ||
           c.bindModel!=k.model || !rig::place(k.model,c.bind)){
            conflict=true;
            return false;
        }
        confirmed=c;
        return true;
    }
    bool submitConfirmed(const TorsoFrame& p,const rig::Joints& bind){
        if(!confirmed || !ticket() || p.tick!=uint64_t(time) || p.actor!=confirmed->local.actor)
            return false;
        const auto& c=*confirmed;
        // Same-run float32 data only. Near-identical rigs are not interchangeable.
        auto same=[](Vec a,Vec b){return a.x==b.x && a.y==b.y && a.z==b.z;};
        if(p.localActor!=p.actor || p.model!=c.local.model || p.units!=Limits{}.unitsPerMetre ||
           !same(p.left,c.leftPoint) || !same(p.right,c.rightPoint) ||
           !same(bind.root,c.bind.root) || !same(bind.spine,c.bind.spine) ||
           !same(bind.neck,c.bind.neck) || !same(bind.head,c.bind.head) ||
           !same(bind.left,c.bind.left) || !same(bind.right,c.bind.right)){
            conflict=true;
            return false;
        }
        auto rest=rig::place(p.model,bind);
        return rest && submit(p,*rest);
    }
    // Geometry-only entry for offline fixtures. The camera uses submitConfirmed.
    bool submit(const TorsoFrame& p,const CoreFit& rest){
        if(!time || sealed || conflict || p.tick!=uint64_t(time) ||
           !p.localActor || p.actor!=p.localActor) return false;
        if(owner || p.model!=rest.id || !rest.valid() ||
           !p.spine.usable() || !(p.units>0 && std::isfinite(p.units))){
            conflict=true;
            return false;
        }
        auto relative=[&](Vec w){
            Vec q=scale(minus(w,p.spine.position),1/p.units);
            return plus(rest.spine,{dot(q,p.spine.right),dot(q,p.spine.up),dot(q,p.spine.forward)});
        };
        CoreFit live=rest;
        live.neck=relative(p.neck);live.head=relative(p.head);
        live.left=relative(p.left);live.right=relative(p.right);
        auto displaced=[](Vec a,Vec b,float tolerance){
            auto d=minus(a,b);return !finite(d) || dot(d,d)>tolerance*tolerance;
        };
        if(!live.valid() || !live.cover().valid() || displaced(live.neck,rest.neck,.45f) ||
           displaced(live.head,rest.head,.95f) || displaced(live.left,rest.left,1.2f) ||
           displaced(live.right,rest.right,1.2f)){
            conflict=true;
            return false;
        }
        owner=p.actor;
        sample=BodySample{time,p.model,p.spine,live,p.units};
        auto cover=rest.cover();
        sample->armModes=unsigned(cover.leftScan) | (unsigned(cover.rightScan)<<1);
        return true;
    }
    std::optional<BodySample> seal(){
        sealed=true;
        if(conflict) return {};
        return sample;
    }
};
} // namespace ac6
