#pragma once
#include "seat_view_evidence.hpp"
#include <cstring>
#include <string_view>

// Paired AC TEST G-buffer diagnostics only. No resource, matrix payload,
// owner decision, targeting input, additional GPU work or cross-frame cache.
namespace ac6::actorscene {
struct Match {
    unsigned mask{};
    bool sameBytes{};
    const char* status{};
};
inline bool complete(const sceneaudit::Report& a) noexcept {
    return a.stage==sceneaudit::sampled && a.extended==2 && a.finite==7 &&
        a.orientation==1 && (a.rigid&1) && (a.viewInverse&1) && (a.projectionInverse&1) &&
        a.clipSign==1 && a.focalY>0 && a.pose.usable();
}
template<class Row>
inline Match compare(const Row& p,const Row& t) noexcept {
    if(p.model!=8070 || t.model!=1010 || !p.paired || !t.paired || !p.valid() || !t.valid() ||
       p.frame!=t.frame || p.sample!=t.sample || p.generation==t.generation || p.ticket==t.ticket ||
       std::string_view(p.lod)!="full")return {0,false,"actor"};
    const auto lod=std::string_view(t.lod);
    if(lod!="full" && lod!="medium" && lod!="low")return {0,false,"lod"};
    const auto ordered=[](const Row& r){
        const auto& a=r.reads.scene;
        return a.bind>0 && a.bind<=a.begin && r.reads.b4End<=a.begin &&
               a.begin<=a.end && a.end<=r.submit.qpc;
    };
    const auto& a=p.reads.scene.audit;const auto& b=t.reads.scene.audit;
    if(!complete(a) || !complete(b))return {0,false,"incomplete"};
    if(!ordered(p) || !ordered(t) ||
       (p.submit.serial==t.submit.serial && p.submit.qpc!=t.submit.qpc))return {0,false,"clock"};
    const auto& x=a.constants;const auto& y=b.constants;
    unsigned mask=(x.prefix.view==y.prefix.view ? 1u:0u) |
                  (x.inverseView==y.inverseView ? 2u:0u) |
                  (x.projection==y.projection ? 4u:0u) |
                  (x.prefix.inverseProjection==y.prefix.inverseProjection ? 8u:0u) |
                  (x.viewProjection==y.viewProjection ? 16u:0u) |
                  (x.prefix.inverseViewProjection==y.prefix.inverseViewProjection ? 32u:0u);
    return {mask,mask==63 && std::memcmp(&x,&y,sizeof(x))==0,mask==63?"same":"different"};
}

// Called only after the original timing rows were saved on Present. Deliberately
// leave the 8070 camera evidence and seat trigger untouched on any failure.
template<class Row>
inline void save(const std::wstring& dir,const Row* rows,size_t count) noexcept {
    if(!viewproof::enabled.load(std::memory_order_relaxed) || !rows || count!=2 || dir.empty())return;
    const auto& p=rows[0];const auto& t=rows[1];
    if(p.model!=8070 || t.model!=1010 || !p.paired || !t.paired || !t.lod)return;
    static std::ofstream out;
    static unsigned lines{};
    static bool failed{};
    if(failed || lines>=4096)return;
    try{
        if(!lines++){
            out.open(std::filesystem::path(dir)/L"actor-b8.tsv",std::ios::binary);
            out<<"sample\tcoreFrame\tlod\tplayerGeneration\tplayerTicket\tplayerSubmission"
                  "\tplayerBind\tplayerBegin\tplayerEnd\tplayerStage\tplayerExtended"
                  "\ttrainerGeneration\ttrainerTicket\ttrainerSubmission"
                  "\ttrainerBind\ttrainerBegin\ttrainerEnd\ttrainerStage\ttrainerExtended"
                  "\tequalMask\tsameBytes\tstatus\n";
        }
        const auto result=compare(p,t);
        out<<p.sample<<'\t'<<p.frame<<'\t'<<t.lod;
        for(const auto* r:{&p,&t}){
            const auto& b=r->reads.scene;
            out<<'\t'<<r->generation<<'\t'<<r->ticket<<'\t'<<r->submit.serial
               <<'\t'<<b.bind<<'\t'<<b.begin<<'\t'<<b.end
               <<'\t'<<b.audit.stage<<'\t'<<b.audit.extended;
        }
        out<<'\t'<<result.mask<<'\t'<<unsigned(result.sameBytes)<<'\t'<<result.status<<'\n';
        out.flush();
        failed=!out;
    }catch(...){failed=true;}
}
} // namespace ac6::actorscene
