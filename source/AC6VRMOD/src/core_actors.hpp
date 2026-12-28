#pragma once
#include "core_skin_audit.hpp"
#include "actor_timing.hpp"
#include "b8_availability.hpp"
#include "depth_clock.hpp"
#include <array>
#include <memory>

// AC TEST operation/manual only. Separate per-Present b4 evidence, never an
// owner decision, widget anchor, player Candidate or replacement camera.
namespace ac6::coreactors {
struct Level {
    unsigned model,mainOffset,first,count,otherOffset,otherFirst,otherCount;
    const char* name;
};
// Observed geometry pairs, identical to tools/ac_test_actors.py.
inline constexpr Level levels[]={
    {8070,303728,0,82758,1665808,832656,240,"full"},
    {1010,100880,0,26646,723920,335520,16032,"full"},
    {1010,100880,26648,17847,723920,351552,7785,"medium"},
    {1010,100880,44496,5940,723920,359344,2616,"low"}
};
inline int match(uint64_t offset,unsigned stride,unsigned first,unsigned count){
    for(unsigned i=0;i<std::size(levels);++i){
        auto& l=levels[i];
        if(stride==44 && offset==l.mainOffset && first==l.first && count==l.count) return int(i);
        if(stride==36 && offset==l.otherOffset && first==l.otherFirst && count==l.otherCount) return int(i);
    }
    return -1;
}
// Lower detail levels have their own index streams. Never substitute full LOD
// references. A shifted view keeps the original vertex addresses unchanged.
using LodLanes=std::array<corebones::Lanes,2>;
inline LodLanes lodLanes(const unsigned char* bytes,size_t length,corebounds::Layout layout){
    LodLanes out{};
    if(!bytes || layout.vb!=levels[1].mainOffset || layout.indices!=levels[1].count ||
       layout.next!=671040 || length!=990464) return out;
    for(unsigned i=0;i<out.size();++i){
        auto& level=levels[i+2];
        const unsigned at=level.first*2;
        if(at<layout.vb && 2*level.count<=layout.vb-at)
            out[i]=corebones::referenced(bytes+at,length-at,{layout.vb-at,layout.next-at,level.count});
    }
    return out;
}
struct Pass {
    uint64_t ticket{};
    unsigned frame{},model{};
    bool gbuffer{};
    std::optional<Camera> world;
    std::shared_ptr<const corecompare::Result> hypothesis;
    actortiming::Reads timing;
    b8window::Probe window;
    bool depthClock{};
    bool recordedDraft{};
};
inline bool trainerSpine(const rig::Palette& p,uint64_t positive,const corebones::Source& source){
    constexpr rig::Palette observed{224,true,{8,13,111,112,118,153},{}};
    if(p!=observed || source.model!=1010 || !source.ticket || positive!=corecompare::trainerMask) return false;
    uint64_t refs=0;
    for(auto lane:source.lanes) refs|=lane;
    return !(refs&~positive) && (refs&(1ull<<13));
}
struct Entry {
    uint64_t generation{},ticket{};
    unsigned main{},other{},gbuffer{},valid{};
    bool stale{},ambiguous{};
    std::optional<Camera> world;
    const char* reason="not-drawn";
    std::shared_ptr<const corecompare::Result> hypothesis;
    actortiming::Reads timing;
    actortiming::Submission submission;
    b8window::Group window;
    depthclock::Trace depth;
    bool recordedDraft{};
    const corecompare::Result* checked() const {
        if(!world || gbuffer!=1 || !hypothesis || !hypothesis->tested || !ticket) return nullptr;
        auto& p=hypothesis->pose;
        return p.ticket==ticket && p.world && coreskin::same(*world,*p.world)?hypothesis.get():nullptr;
    }
};
struct Frame {
    std::array<Entry,4> rows{};
    bool rejected{};
    template<class Draw> void observe(const Draw& draw,uint64_t frame,uint64_t generation=0,
                                      actortiming::Submission submission={}){
        auto& v=draw.vb[0];
        int index=match(v.offset,v.step,draw.first,draw.count);
        if(index<0) return;
        auto& e=rows[index];
        auto& p=draw.actor;
        if(!generation) generation=v.buffer;
        if(!v.buffer || v.buffer!=draw.ib.buffer || draw.ib.offset || draw.ib.step!=2 ||
           draw.instances!=1 || draw.start || draw.base || (e.generation && e.generation!=generation))
            rejected=true;
        e.generation=generation;
        if(!p || !p->ticket || p->frame!=frame || p->model!=levels[index].model ||
           (e.ticket && e.ticket!=p->ticket)) e.stale=true;
        else e.ticket=p->ticket;
        if(v.step==36){++e.other;return;}
        ++e.main;
        if(!p) return;
        if(!index && p->window.screen)e.window.add(p->window,p->gbuffer);
        if(!index && !p->gbuffer && p->depthClock)e.depth.observe(p->timing,submission);
        if(p->gbuffer){
            if(++e.gbuffer>1) e.ambiguous=true;
            e.hypothesis=p->hypothesis;
            e.timing=p->timing;
            e.submission=submission;
            e.recordedDraft=p->recordedDraft;
        }
        if(!p->world){
            if(p->gbuffer) e.stale=true;
            return;
        }
        ++e.valid;
        if(!p->world->usable() || (e.world && !coreskin::same(*e.world,*p->world))) e.ambiguous=true;
        e.world=p->world;
    }
    template<class Current> bool finish(Current current){
        bool pair=false;
        uint64_t second=0;
        std::optional<Camera> pose;
        for(unsigned i=0;i<rows.size();++i){
            auto& e=rows[i];
            if(!e.main && !e.other) continue;
            if(i && e.generation){
                if(second && second!=e.generation) rejected=true;
                second=e.generation;
            }
            if(!e.main || !e.other) e.reason="incomplete-pair";
            else if(e.stale || !current(e.generation,e.ticket,levels[i].model)) e.reason="stale-or-unmatched";
            else if(e.ambiguous) e.reason="conflicting-passes";
            else if(!e.world) e.reason="no-b4";
            else{
                e.reason="b4";
                if(i){
                    if(pose && !coreskin::same(*pose,*e.world)) rejected=true;
                    pose=e.world;pair=true;
                }
                continue;
            }
            e.world.reset();
        }
        if(second && rows[0].generation==second) rejected=true;
        if(rejected) for(auto& e:rows){e.world.reset();e.reason="ambiguous-draw";}
        return !rejected && pair && rows[0].world.has_value();
    }
};
} // namespace ac6::coreactors
