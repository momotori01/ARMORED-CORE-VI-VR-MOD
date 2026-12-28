#pragma once
#include <reshade.hpp>
#include "core_actors.hpp"
#include "core_shader_info.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

// Passive AC TEST measurements only. A geometry match is never an owner,
// visibility, shadow, reflection or skip decision. No GPU commands or maps.
namespace ac6::corevisibility {
namespace api=reshade::api;
inline bool enabled{};
inline bool requested(){
    auto on=[](const wchar_t* key){
        wchar_t buf[4]{};
        return GetEnvironmentVariableW(key,buf,4)==1 && buf[0]==L'1';
    };
    return on(L"AC6VR_AC_TEST") && on(L"AC6VR_AC_TEST_OPERATION") && on(L"AC6VR_TEST_CORE_PASSES");
}
struct Shape {unsigned model{},part{},lod{};};
inline Shape shape(uint64_t vb,unsigned stride,unsigned first,unsigned count){
    const int i=coreactors::match(vb,stride,first,count);
    if(i>=0) return {coreactors::levels[i].model,unsigned(stride==36),unsigned(i)};
    if(stride==36 && vb==1669632 && first==834704 && count==60) return {8070,2,0};
    if(stride==36 && vb==1688256 && first==835144 && count==6576) return {8070,3,0};
    if(stride==36 && vb==990288 && first==495136 && count==6) return {1010,2,4};
    return {};
}
struct Surface {uint64_t key{};unsigned w{},h{},fmt{};};
inline Surface surface(api::device* dev,api::resource_view view){
    if(!view.handle) return {};
    auto r=dev->get_resource_from_view(view);
    if(!r.handle) return {};
    const auto d=dev->get_resource_desc(r);
    if(d.type!=api::resource_type::texture_2d) return {};
    return {r.handle,d.texture.width,d.texture.height,unsigned(d.texture.format)};
}
struct Targets {
    unsigned stamp{},count{};
    Surface color{},depth{};
    bool known{};
};
struct View {unsigned stamp{};float x{},y{},width{},height{};};
inline View viewport(unsigned stamp,unsigned first,unsigned count,const api::viewport* p){
    if(!stamp || first || count!=1 || !p || !(p->width>0 && p->height>0) ||
       !std::isfinite(p->width) || !std::isfinite(p->height) ||
       !std::isfinite(p->x) || !std::isfinite(p->y)) return {};
    return {stamp,p->x,p->y,p->width,p->height};
}
inline const char* tag(const std::string& label){
    if(label.empty() || label=="?") return "unknown";
    if(!label.starts_with("P[ACParts]_") && !label.starts_with("P[ACParts][AMSN]_")) return "other";
    // Keep the observed DptA variant distinct. The label does not imply
    // visibility, alpha coverage, owner, or a depth-writing decision.
    if(label.find("_DptA_")!=label.npos || label.find("_DptA.")!=label.npos) return "DptA";
    if(label.find("_Dpt_")!=label.npos || label.find("_Dpt.")!=label.npos) return "Dpt";
    if(label.find("_Gbuf_")!=label.npos || label.find("_Gbuf.")!=label.npos) return "Gbuf";
    if(label.find("_Velo_")!=label.npos || label.find("_Velo.")!=label.npos) return "Velo";
    return "ACParts";
}
struct Observation {
    unsigned stamp{},draw{};
    Shape hint{};
    uint64_t ticket{};
    Targets targets{};
    View view{};
    const char *vs="unknown",*ps="unknown";
    bool partial=true,suppressed=false;
};
struct Events {
    std::array<Observation,32> rows{};
    unsigned used{};
    bool lost{};
};
struct List {
    Targets targets{};
    View view{};
    bool bundle{};
    std::unique_ptr<Events> events;
    void reset(){
        targets={};view={};bundle=false;
        if(events){events->used=0;events->lost=false;}
    }
    void capture(unsigned stamp,unsigned draw,Shape hint,uint64_t ticket,const corevs::Record& info) noexcept {
        if(!stamp || !draw || !hint.model) return;
        if(!events){
            events.reset(new(std::nothrow) Events);
            if(!events) {bundle=true;return;}
        }
        if(events->used==events->rows.size()){events->lost=true;return;}
        auto& r=events->rows[events->used++];
        r={stamp,draw,hint,ticket};
        if(targets.stamp==stamp) r.targets=targets;
        if(view.stamp==stamp) r.view=view;
        if(info){
            r.vs=tag(info->vs);r.ps=tag(info->ps);
            r.partial=info->truncated || info->skinTruncated || std::string_view(info->status)!="dxc";
        }
    }
};
struct Row {Observation obs{};unsigned list{},generation{};bool linked{};};
struct Batch {
    std::array<Row,96> rows{};
    unsigned used{};
    bool lost{};
    void reset(){used=0;lost=false;}
    void add(const Observation& r,unsigned list,unsigned generation,unsigned model,uint64_t live){
        if(used==rows.size()){lost=true;return;}
        rows[used++]={r,list,generation,bool(generation && live && live==r.ticket && model==r.hint.model)};
    }
    // Ephemeral equality labels for the first color/depth resource within
    // this sample. Neither a persistent ID nor a texture subresource identity.
    std::string encode(unsigned sample,unsigned frame,bool truncated,bool first) const {
        std::string result;
        if(first) result="sample\tframe\tlist\tdraw\tgeneration\tmodelHint\tpart\tlevelIndex\tuploadLinked\townerKnown\tvs\tps\tpartial\ttargetKnown\trtCount\trt0\trtW\trtH\trtFmt\tdepth\tdepthW\tdepthH\tdepthFmt\tviewKnown\tvx\tvy\tvw\tvh\tincomplete\tsuppressed\n";
        std::array<uint64_t,192> keys{};
        unsigned n=0;
        auto label=[&](uint64_t key){
            if(!key) return 0u;
            for(unsigned k=0;k<n;++k) if(keys[k]==key) return k+1;
            keys[n]=key;return ++n;
        };
        for(unsigned i=0;i<used;++i){
            const auto& r=rows[i];const auto& a=r.obs;const auto& t=a.targets;
            const auto& c=t.color;const auto& d=t.depth;const auto& v=a.view;
            const bool gap=truncated || lost || a.stamp!=frame;
            char line[512]{};
            const int len=std::snprintf(line,sizeof(line),
                "%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t0\t%s\t%s\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%.8g\t%.8g\t%.8g\t%.8g\t%u\t%u\n",
                sample,frame,r.list,a.draw,r.generation,a.hint.model,a.hint.part,a.hint.lod,
                unsigned(r.linked && !gap),a.vs,a.ps,unsigned(a.partial),unsigned(t.known && t.stamp==frame),
                t.count,label(c.key),c.w,c.h,c.fmt,label(d.key),d.w,d.h,d.fmt,unsigned(v.stamp==frame),
                v.x,v.y,v.width,v.height,unsigned(gap),unsigned(a.suppressed));
            if(len<=0 || size_t(len)>=sizeof(line)) return {};
            result.append(line,size_t(len));
        }
        return result;
    }
};
inline Batch batch;
} // namespace ac6::corevisibility
