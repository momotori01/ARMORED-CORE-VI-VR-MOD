#pragma once
#include "actor_timing.hpp"
#include <iomanip>
#include <optional>

// Snapshot the first DptA instance during submission. Nothing is published
// to the camera. Later passes, pairing and Present must not edit this record.
namespace ac6::depthclock {
struct Offer {
    uint64_t frame{},generation{},ticket{};
    int64_t ready{};
    std::optional<Camera> world;
    template<class Trace>
    void observe(const Trace& t,uint64_t k,uint64_t gen,uint64_t id,
                 const std::optional<Camera>& w,bool valid)noexcept{
        if(t.count!=1 || frame)return;
        frame=k;generation=gen;ticket=id;
        if(valid && k && gen && id && t.bind>0 && t.bind<=t.begin && t.begin<=t.end &&
           t.end<=t.submit.qpc && t.submit.serial && w && w->usable() &&
           dot(w->position,w->position)<=1.e12f)world=w;
        ready=actortiming::now();
    }
};
template<class Trace>
inline void saveOffer(const std::wstring& folder,const Trace& t)noexcept{
    static std::ofstream out;
    static unsigned rows{},pending{};
    static bool failed{};
    if(failed)return;
    try{
        auto& v=t.offer;
        if(!v.frame || rows>=2048){
            if(pending){out.flush();pending=0;}
            return;
        }
        if(!rows++){
            out.open(std::filesystem::path(folder)/L"depth-offer.tsv",std::ios::binary);
            out<<"coreFrame\tgeneration\tticket\tbindQpc\tbeginQpc\tendQpc\tsubmitQpc\tsubmission"
                 "\treadyQpc\tavailable\tpx\tpy\tpz\trx\try\trz\tux\tuy\tuz\tfx\tfy\tfz\n"
               <<std::setprecision(9);
        }
        out<<v.frame<<'\t'<<v.generation<<'\t'<<v.ticket<<'\t'<<t.bind<<'\t'<<t.begin
           <<'\t'<<t.end<<'\t'<<t.submit.qpc<<'\t'<<t.submit.serial<<'\t'<<v.ready
           <<'\t'<<unsigned(v.world.has_value());
        if(v.world)for(auto x:{v.world->position,v.world->right,v.world->up,v.world->forward})
            out<<'\t'<<x.x<<'\t'<<x.y<<'\t'<<x.z;
        else out<<"\t\t\t\t\t\t\t\t\t\t\t\t";
        out<<'\n';
        if(++pending==8){out.flush();pending=0;}
        failed=!out;
    }catch(...){failed=true;}
}
} // namespace ac6::depthclock
