#pragma once
#include "core_visibility.hpp"

namespace ac6::exterior {
// A packed BD resource, never a radius round the camera. Its other streams
// belong to the same core. HD, AM, LG and WP uploads remain independent.
struct Binding {
    unsigned frame{},model{},generation{};
    uint64_t ticket{},bytes{};
};
inline bool stockStream(unsigned model,uint64_t offset,unsigned stride,unsigned first,
                        unsigned count,uint64_t bytes) noexcept {
    if(!count || count%3 || offset>=bytes || 2ull*(uint64_t(first)+count)>offset) return false;
    struct Stream { unsigned id,size,at,step,start,length; };
    static constexpr Stream streams[]={
#define AC6_STREAM(id,size,at,step,start,length) {id,size,at,step,start,length},
#include "stock_core_streams.inc"
#undef AC6_STREAM
    };
    for(const auto& r:streams)
        if(model==r.id && bytes==r.size && offset==r.at && stride==r.step &&
           first==r.start && count==r.length) return true;
    return false;
}
enum class Pass { keep, depth, surface, velocity };
inline Pass select(const Binding& seat,const Binding& mesh,const corevisibility::List& list,
                   const corevs::Record& shader,uint64_t offset,unsigned stride,unsigned first,
                   unsigned count) noexcept {
    if(!seat.frame || !seat.generation || !seat.ticket || !seat.bytes ||
       seat.frame!=mesh.frame || seat.model!=mesh.model || seat.generation!=mesh.generation ||
       seat.ticket!=mesh.ticket || seat.bytes!=mesh.bytes || list.bundle ||
       !stockStream(seat.model,offset,stride,first,count,seat.bytes)) return Pass::keep;
    const auto& t=list.targets;
    const auto& v=list.view;
    if(!t.known || t.stamp!=seat.frame || v.stamp!=seat.frame ||
       !t.color.key || !t.depth.key || t.color.key==t.depth.key ||
       !t.color.w || !t.color.h || t.color.w!=t.depth.w || t.color.h!=t.depth.h ||
       v.x!=0 || v.y!=0 || v.width!=float(t.color.w) || v.height!=float(t.color.h) ||
       t.depth.fmt!=19 || !shader || shader->truncated || shader->skinTruncated ||
       std::string_view(shader->status)!="dxc") return Pass::keep;
    const std::string_view vs=corevisibility::tag(shader->vs),ps=corevisibility::tag(shader->ps);
    if(t.count==5 && t.color.fmt==24){
        if(vs=="Dpt" && (ps=="unknown" || ps=="Dpt")) return Pass::depth;
        if(vs=="DptA" && ps=="DptA") return Pass::depth;
        if(vs=="Gbuf" && ps=="Gbuf") return Pass::surface;
    }
    if(t.count==1 && t.color.fmt==34 && vs=="Velo" && ps=="Velo") return Pass::velocity;
    return Pass::keep;
}
}
