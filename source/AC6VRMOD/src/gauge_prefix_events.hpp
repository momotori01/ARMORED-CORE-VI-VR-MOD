#pragma once
#include <array>
#include <cstdint>
// Passive, same-command-list observations only. An event precedes execution,
// so it cannot prove the GPU contents or permit readback, replay or suppression.
namespace ac6::passes::hudtrace {
struct PrefixOrder {
    struct Event { uint64_t surface{},view{};unsigned position{};bool full{},transparent{}; };
    std::array<Event,8> requests{};
    unsigned sequence{},used{},overflow{},binding{},binds{};
    uint64_t current{},view{};
    struct Evidence {
        unsigned list{},candidates{},clearCount{},full{},zero{},sameView{},beforeBind{},afterBind{},
                 binds{},pass{},badHistory{},overflow{};
    } evidence;
    uint64_t target{};
    void bind(uint64_t rt,uint64_t rtv){
        current=rt;view=rtv;binding=++sequence;
        ++binds;
    }
    void clear(uint64_t rt,uint64_t rtv,bool full,bool zero){
        if(!rt || !rtv)return;
        if(used==requests.size()){overflow=1;return;}
        requests[used++]={rt,rtv,++sequence,full,zero};
    }
    void first(uint64_t rt,bool activePass,bool bad){
        if(!rt || target)return;
        target=rt;
        evidence.binds=binds;evidence.pass=activePass;evidence.overflow=overflow;
        evidence.badHistory=bad || !binding || current!=rt || !view;
        for(unsigned i=0;i<used;++i){
            const auto& v=requests[i];
            if(v.surface!=rt)continue;
            ++evidence.clearCount;
            evidence.full+=v.full;
            evidence.zero+=v.transparent && v.full;
            evidence.sameView+=v.view==view;
            if(binding && current==rt){
                evidence.beforeBind+=v.position<binding;
                evidence.afterBind+=v.position>binding;
            }
        }
    }
    void append(Evidence& result,unsigned list)const{
        if(!target || !list)return;
        if(result.candidates){++result.candidates;return;}
        result=evidence;result.list=list;result.candidates=1;
    }
};
}
