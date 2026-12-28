#pragma once
#include "core_visibility.hpp"
#include "stereo.hpp"
#include <optional>

// AC TEST only. Offsets are geometry signatures, not AC part or owner IDs.
// The shared VS/PS is deliberately sampled on both sets of models.
namespace ac6::partlinks {
struct Signature {unsigned offset,first,count;};
inline constexpr Signature checks[]={
    {81808,0,22698},{416144,0,115632},{152128,0,42309},{1064192,457064,41583},
    {43024,11952,7182},{164288,45568,27300},{95552,26752,15816},{709520,334128,15477}
};
inline bool member(uint64_t offset,unsigned stride,unsigned first,unsigned count){
    if(stride==44) for(auto s:checks)
        if(offset==s.offset && first==s.first && count==s.count) return true;
    return false;
}
inline bool known(const corevs::Record& info){
    return info && !info->truncated && !info->skinTruncated && info->instanceWorld &&
        std::string_view(info->status)=="dxc" && info->vs==corevs::targetVS &&
        info->ps=="P[ACParts]_ColorMaterial_Repair_Damage_0_Gbuf.ppo.pdb";
}
struct Measurement {
    unsigned stamp{},draw{},offset{};
    std::optional<Camera> pose;
};
struct List {
    std::array<Measurement,8> records{};
    unsigned used{};
    bool lost{};
    void reset(){used=0;lost=false;}
    Measurement* next(unsigned stamp,unsigned draw,unsigned offset){
        if(!stamp || !draw) return nullptr;
        if(used==records.size()){lost=true;return nullptr;}
        auto& m=records[used++];
        m={stamp,draw,offset,{}};
        return &m;
    }
};
struct Entry {Measurement sample;unsigned list{},generation{};};
struct Batch {
    std::array<Entry,32> rows{};
    unsigned used{};
    bool lost{};
    void reset(){used=0;lost=false;}
    void add(const Measurement& m,unsigned list,unsigned generation,unsigned stamp){
        if(!stamp || stamp!=m.stamp || !generation || used==rows.size()){lost=true;return;}
        rows[used++]={m,list,generation};
    }
    std::string encode(unsigned sample,unsigned frame,bool truncated,bool header)const{
        std::string s;
        if(header) s="sample\tframe\tlist\tdraw\tgeneration\toffset\tincomplete\townerKnown\tsuppressed\tvalidB4\tpx\tpy\tpz\trx\try\trz\tux\tuy\tuz\tfx\tfy\tfz\n";
        for(unsigned i=0;i<used;++i){
            auto& e=rows[i];auto& m=e.sample;
            bool bad=truncated || lost || m.stamp!=frame;
            bool valid=!bad && m.pose && m.pose->usable();
            char buf[480]{};
            int n=std::snprintf(buf,sizeof(buf),"%u\t%u\t%u\t%u\t%u\t%u\t%u\t0\t0\t%u",
                sample,frame,e.list,m.draw,e.generation,m.offset,unsigned(bad),unsigned(valid));
            if(n<=0 || size_t(n)>=sizeof(buf)) return {};
            s.append(buf,size_t(n));
            if(valid){
                const auto& c=*m.pose;
                for(auto v:{c.position,c.right,c.up,c.forward}){
                    n=std::snprintf(buf,sizeof(buf),"\t%.9g\t%.9g\t%.9g",v.x,v.y,v.z);
                    if(n<=0 || size_t(n)>=sizeof(buf)) return {};
                    s.append(buf,size_t(n));
                }
            }else s.append(12,'\t');
            s+='\n';
        }
        return s;
    }
};
inline Batch batch;
}
