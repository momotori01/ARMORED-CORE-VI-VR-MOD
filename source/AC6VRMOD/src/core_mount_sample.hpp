#pragma once
#include "training_mount_trial.hpp"
#include "core_actors.hpp"

namespace ac6::trainingview {
// Consume only a frame whose finish() matched both live upload records.
inline MountFrame checkedMount(const coreactors::Frame& captured,const corepose::Candidate& candidate,
                               uint64_t generation,bool paired){
    const auto& r=captured.rows;
    const auto& self=r[0];
    const auto& trainer=r[2];
    const auto& shadow=r[3];
    auto valid=[](const coreactors::Entry& e,unsigned passes,unsigned gbuffer){
        return !e.stale && !e.ambiguous && e.main==passes && e.other==passes &&
            e.valid==passes && e.gbuffer==gbuffer && e.world && e.world->usable();
    };
    if(!paired || captured.rejected || !candidate.frame || candidate.model!=8070 ||
       !generation || self.generation!=generation || !valid(self,4,1) ||
       r[1].main || r[1].other || !valid(trainer,2,1) ||
       !(valid(shadow,1,0) || valid(shadow,2,0)) ||
       trainer.generation!=shadow.generation || trainer.ticket!=shadow.ticket ||
       !coreskin::same(*trainer.world,*shadow.world) ||
       !closeTo(trainer.world->position,{0,0,-164.488f},.05f)) return {};
    const auto* mesh=self.checked();
    const auto* other=trainer.checked();
    auto known=[](const char* state){
        return state && (std::string_view(state)=="same-references" ||
                         std::string_view(state)=="other-unresolved");
    };
    if(!mesh || !other || !known(mesh->state) || !known(other->state) ||
       mesh->tested!=26 || mesh->pose.matches!=15 || other->pose.matches!=8 ||
       other->pose.slots[3].index!=13 || !other->pose.slots[3].state ||
       std::string_view(other->pose.slots[3].state)!="rigid" ||
       !other->pose.slots[3].pose.usable()) return {};
    const auto b=training_mount::basis(*self.world);
    if(!closeTo(training_mount::point(b,candidate.bind.spine),candidate.spine.position,.0001f) ||
       !closeTo(b.forward,candidate.spine.forward,.0001f) || !closeTo(b.up,candidate.spine.up,.0001f))return {};
    training_mount::Draw draw{};
    draw.key={candidate.frame,generation,self.ticket,8070};
    draw.paired=true;
    draw.b4=*self.world;
    draw.sameReferences=std::string_view(mesh->state)=="same-references";
    for(unsigned i=0;i<4;++i){
        const auto& slot=mesh->pose.slots[i];
        if(!slot.state || std::string_view(slot.state)!="rigid" || !slot.pose.usable() ||
           slot.index!=corebones::wanted[i]) return {};
        draw.skin[i]={corebones::wanted[i],slot.index,slot.pose};
    }
    MountFrame result{draw.key,trainer.generation,trainer.ticket,Evidence::unresolved,{}};
    if(draw.sameReferences){
        result.measured=training_mount::inspect(draw.key,candidate.bind,draw);
        if(!result.measured) return {};
        result.evidence=Evidence::same;
    }
    return result;
}
} // namespace ac6::trainingview
