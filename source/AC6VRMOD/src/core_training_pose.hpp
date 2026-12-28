#pragma once
#include "core_identity.hpp"
#include "rig_anchor.hpp"

// AC TEST flat review only. The b4 instance is NOT an actor identity, a
// Spine1 animation matrix or a simulation ticket. Never submit it to BodyFeed.
namespace ac6::corepose {
// b4 already maps the measured local coordinates directly to world units.
static_assert(Limits{}.unitsPerMetre==1.f,"Recalibrate the rigid AC TEST projection before changing scale");
struct Candidate {
    uint64_t frame{};
    unsigned model{};
    Camera spine{}; // world position of the bind spine, rigid instance axes
    Vec eye{},neck{},head{},left{},right{};
    rig::Joints bind{}; // untransformed, same-run seating coordinates
    static constexpr bool ownerKnown=false, articulated=false;
};

// Only the numeric resource generation assigned at submission survives.
// No command list, shader memory, or saved garage pose is a fallback.
class Uploads {
    struct Entry {uint64_t dst{};unsigned model{};};
    std::array<Entry,64> entries{};
public:
    void forget(uint64_t dst) noexcept {
        for(auto& e:entries) if(e.dst==dst) e={};
    }
    void observe(uint64_t dst,unsigned model) noexcept {
        if(!dst) return;
        forget(dst);
        if(rig::stock(model)) for(auto& e:entries) if(!e.dst){e={dst,model};break;}
    }
    unsigned find(uint64_t dst)const noexcept {
        for(const auto& e:entries) if(e.dst==dst) return e.model;
        return 0;
    }
};

// One submission interval. A single skin G-buffer pass must supply b4.
// Other material passes may corroborate it but cannot select an instance.
class Frame {
    CoreIdentity layout;
    uint64_t tick{},source{};
    std::optional<Camera> world;
    bool invalid{},gbuffer{};
    static bool same(Vec a,Vec b) noexcept {
        return a.x==b.x && a.y==b.y && a.z==b.z;
    }
public:
    void begin(uint64_t next) noexcept {
        layout.reset();
        tick=next;
        source=0;
        invalid=gbuffer=false;
        world.reset();
    }
    void reject() noexcept { invalid=true; }
    void invalidate(uint64_t dst) noexcept {if(source && dst==source) reject();}
    unsigned model() const noexcept {
        return !invalid && tick && gbuffer && world && source && layout.buffer()==source
            ? layout.model() : 0;
    }
    uint64_t buffer() const noexcept {return source;}
    void observe(uint64_t stamp, uint64_t vb,uint64_t offset,unsigned stride,
                 unsigned first,unsigned count,unsigned instances,unsigned start,
                 bool skin,const std::optional<Camera>& pose) noexcept {
        // Caller has already checked shared VB/IB, zero base/IB offset and uint16 indices.
        if(invalid || !tick || !vb || !count) return;
        if(first){
            if(stamp==tick && instances==1 && !start) layout.observe(vb,offset,stride,vb,0,2,first,count,0);
            return;
        }
        if(stride!=44) return;
        bool lead=false;
#define AC6_LAYOUT(id,at,next,indices) if(offset==at && count==indices) lead=true;
#include "stock_layouts.inc"
#undef AC6_LAYOUT
        if(!lead) return;
        if(tick!=stamp || start || instances!=1 || (source && source!=vb)){
            reject();return;
        }
        source=vb;
        layout.observe(vb,offset,stride,vb,0,2,first,count,0);
        if(skin){
            if(gbuffer || !pose){reject();return;}
            gbuffer=true;
        }
        if(!pose) return;
        if(!pose->usable() || dot(pose->position,pose->position)>1.e12f ||
           (world && (!same(world->position,pose->position) || !same(world->right,pose->right) ||
                      !same(world->up,pose->up) || !same(world->forward,pose->forward)))){
            reject();return;
        }
        world=pose;
    }
    std::optional<Candidate> finish(uint64_t frame,unsigned uploaded,unsigned bindModel,
                                    const std::optional<rig::Joints>& joints) noexcept {
        const auto id=model();
        invalid=true; // Consume on success, rejection, timeout or skipped Present.
        if(!id || tick!=frame || uploaded!=id || bindModel!=id || !joints) return {};
        auto rest=rig::place(id,*joints);
        if(!rest) return {};
        Camera basis{scale(world->right,-1),world->up,scale(world->forward,-1),world->position};
        auto point=[&](Vec p){
            return plus(basis.position,basis.fromXR({p.x,p.y,-p.z}));
        };
        auto spine=basis;
        spine.position=point(rest->spine);
        return Candidate{frame,id,spine,point(rest->eye),point(rest->neck),point(rest->head),
                         point(rest->left),point(rest->right),*joints};
    }
};
} // namespace ac6::corepose
