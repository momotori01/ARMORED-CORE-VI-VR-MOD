#pragma once
#include "actor_timing.hpp"
#include "depth_offer.hpp"
#include "core_shader_info.hpp"
#include <string_view>

// CPU timing on an existing AC TEST B4 read. The exact material label is
// a filter only. A submission callback does not prove a completed frame.
namespace ac6::depthclock {
inline bool material(const corevs::Info* s)noexcept{
    return s && !s->truncated && !s->skinTruncated && std::string_view(s->status)=="dxc" &&
        s->vs=="P[ACParts]_ColorMaterial_Repair_Damage_DptA_Skin@[cl].vpo.pdb" &&
        s->ps=="P[ACParts]_ColorMaterial_Repair_Damage_0_DptA.ppo.pdb";
}
struct Trace {
    unsigned count{};
    int64_t bind{},begin{},end{};
    actortiming::Submission submit{};
    Offer offer{};
    void observe(const actortiming::Reads& r,actortiming::Submission s)noexcept{
        if(++count!=1)return;
        bind=r.b4Bind;begin=r.b4Begin;end=r.b4End;submit=s;
    }
    template<class Entry>bool valid(const Entry& e,bool stock)const noexcept{
        // Frame::observe validated exact world equality across all main passes.
        return stock && count==1 && e.main==4 && e.other==4 && e.valid==4 && e.gbuffer==1 &&
            !e.stale && !e.ambiguous && e.generation && e.ticket && e.world && e.checked() &&
            e.checked()->pose.matches==15 && bind>0 && bind<=begin && begin<=end &&
            end<=submit.qpc && submit.serial && e.submission.serial &&
            submit.serial!=e.submission.serial && e.timing.b4End<=e.submission.qpc;
    }
};
template<class Entry>void save(const std::wstring& folder,uint64_t frame,const Entry& e,bool stock,
                                bool paired)noexcept{
    saveOffer(folder,e.depth);
    static std::ofstream stream;
    static unsigned rows{},pending{};
    static bool failed{};
    if(failed)return;
    try{
        const auto& t=e.depth;
        if(!t.count || rows>=2048){
            if(pending){stream.flush();pending=0;}
            return;
        }
        if(!rows++){
            stream.open(std::filesystem::path(folder)/L"depth-b4.tsv",std::ios::binary);
            stream<<"coreFrame\tgeneration\tticket\tpaired\tcount\tbindQpc\tbeginQpc\tendQpc"
                    "\tsubmitQpc\tsubmission\tgbufSubmission\tvalid\n";
        }
        stream<<frame<<'\t'<<e.generation<<'\t'<<e.ticket<<'\t'<<unsigned(paired)<<'\t'<<t.count
              <<'\t'<<t.bind<<'\t'<<t.begin<<'\t'<<t.end<<'\t'<<t.submit.qpc<<'\t'
              <<t.submit.serial<<'\t'<<e.submission.serial<<'\t'<<unsigned(t.valid(e,stock))<<'\n';
        if(++pending==8){stream.flush();pending=0;}
        failed=!stream;
    }catch(...){failed=true;}
}
} // namespace ac6::depthclock
