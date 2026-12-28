#pragma once
#include "actor_timing.hpp"
#include "core_world_pose.hpp"
#include <array>
#include <memory>
#include <string_view>

// Passive AC TEST only. Dpt/Gbuf are CPU reads, not generation, execution
// or fences. Paired upload slices may still be overwritten between samples.
namespace ac6::b8window {
namespace api=reshade::api;
template<class List> bool mainPass(const List& list,unsigned frame){
    const auto& t=list.targets;const auto& v=list.view;
    return frame && !list.bundle && t.stamp==frame && v.stamp==frame && t.known &&
        t.count==5 && t.color.key && t.depth.key && t.color.w && t.color.h &&
        t.color.w==t.depth.w && t.color.h==t.depth.h && !v.x && !v.y &&
        v.width==float(t.color.w) && v.height==float(t.color.h);
}
inline const corevs::Buffer* depthBlock(const corevs::Info& s){
    if(s.truncated || s.skinTruncated || std::string_view(s.status)!="dxc" ||
       !s.vs.starts_with("P[ACParts]_") ||
       (s.vs.find("_Dpt_Skin@")==s.vs.npos && s.vs.find("_DptA_Skin@")==s.vs.npos))return nullptr;
    const corevs::Buffer* result=nullptr;
    for(auto& b:s.buffers){
        if(b.reg!=8 || b.space)continue;
        if(result || b.name!="cbSceneParam" || b.size!=2048)return nullptr;
        for(auto& f:b.fields){
            if(f.offset>b.size || f.size>b.size-f.offset)return nullptr;
            if(f.name!="FC_MatrixInvView"){
                if(f.offset<384 && f.offset+f.size>320)return nullptr;
                continue;
            }
            if(result || f.offset!=320 || f.size!=64 || f.elements || f.type!=D3D_SVT_FLOAT ||
               f.kind!=D3D_SVC_MATRIX_COLUMNS || f.rows!=4 || f.cols!=4)return nullptr;
            result=&b;
        }
        if(!result)return nullptr;
    }
    return result;
}
// Weak provenance only. No resource, descriptor handle or raw bytes retained.
struct Slot {
    std::weak_ptr<int> life;
    uint64_t offset{},capacity{};
    bool same(const Slot& b)const{
        return capacity && capacity==b.capacity && offset==b.offset &&
            !life.expired() && !b.life.expired() &&
            !life.owner_before(b.life) && !b.life.owner_before(life);
    }
};
struct Probe {
    bool screen{},depth{},valid{};
    Slot slot;
    int64_t bind{},begin{},end{};
    Camera pose{};
    void decode(const std::array<float,16>& raw){
        auto axis=[&](unsigned i){return Vec{raw[i],raw[i+4],raw[i+8]};};
        pose={axis(0),axis(1),axis(2),axis(3)};
        valid=!raw[12] && !raw[13] && !raw[14] && raw[15]==1.f &&
            pose.usable() && dot(pose.position,pose.position)<=1.e12f;
    }
    template<class Snapshot,class Ranges,class Binds>
    void sample(api::device* dev,const Snapshot& s,const Ranges& ranges,const Binds& bound,
                unsigned frame,bool gbuffer){
        if(!screen || !dev || !s.shader || s.incomplete || slot.life.expired())return;
        const auto block=gbuffer?coreworld::sceneBlock(*s.shader):depthBlock(*s.shader);
        if(!block)return;
        bind=actortiming::bound(s,bound,frame,8);
        if(bind<=0)return;
        for(size_t i=0;i<s.slots.size();++i){
            auto& v=s.slots[i];
            if(!(s.active&(1ull<<i)) || v.reg!=8 || v.space)continue;
            auto& r=ranges[i];
            if(!v.table || !r.buffer.handle || r.size!=2048 || r.offset%256 ||
               r.offset>v.capacity || v.capacity-r.offset<2048 ||
               v.heap!=unsigned(api::memory_heap::upload))return;
            slot.capacity=v.capacity;slot.offset=r.offset;
            if(gbuffer)return; // reuse existing Gbuf read exclusively
            depth=true;
            std::array<float,16> raw{};
            begin=actortiming::now();
            const bool ok=coreworld::copyField(dev,s,ranges,block,320,sizeof(raw),raw.data());
            end=actortiming::now();
            if(ok)decode(raw);
            return;
        }
    }
};
struct Group {
    Probe d;
    Slot g;
    unsigned depth{},gbuffer{};
    void add(const Probe& p,bool isGbuf){
        if(!p.screen)return;
        if(isGbuf){g=p.slot;++gbuffer;}
        else if(p.depth){d=p;++depth;}
    }
    bool equal(const Camera& c)const{
        auto eq=[](Vec a,Vec b){return a.x==b.x && a.y==b.y && a.z==b.z;};
        return d.valid && c.usable() && eq(d.pose.right,c.right) && eq(d.pose.up,c.up) &&
            eq(d.pose.forward,c.forward) && eq(d.pose.position,c.position);
    }
    template<class Entry> const char* classify(const Entry& e,bool stock)const{
        if(!stock || !e.ticket || !e.generation || !e.submission.serial ||
           e.stale || e.ambiguous || e.main!=4 || e.other!=4 || e.gbuffer!=1 ||
           e.valid!=4 || !e.world || !e.checked() || e.checked()->pose.matches!=15)return "actor";
        auto& s=e.timing.scene;auto& a=s.audit;
        if(depth!=1 || gbuffer!=1 || !d.valid || !g.capacity ||
           d.slot.life.expired() || g.life.expired())return "pass";
        if(a.stage!=sceneaudit::sampled || a.orientation!=1 || !(a.viewInverse&1) ||
           !(a.projectionInverse&1))return "scene";
        if(!(0<d.bind && d.bind<=d.begin && d.begin<=d.end && d.end<s.begin &&
             0<s.bind && s.bind<=s.begin && s.begin<=s.end && s.end<=e.submission.qpc))return "order";
        if(!equal(a.pose))return "different";
        return d.slot.same(g)?"slice":"pose";
    }
};
// 'solo' describes only this draw. Do not assign ownership or infer a missing
// opponent. An incomplete or stale second actor is NOT a solo observation.
template<class Frame> bool onlyPlayer(const Frame& f)noexcept{
    if(f.rejected || !f.rows[0].world)return false;
    for(size_t i=1;i<f.rows.size();++i)
        if(f.rows[i].main || f.rows[i].other || f.rows[i].generation)return false;
    return true;
}
template<class Entry>
inline void save(const std::wstring& folder,uint64_t frame,const Entry& e,bool stock,bool solo=false)noexcept{
    auto& w=e.window;
    if(!w.depth && !w.gbuffer)return;
    static std::ofstream stream;
    static bool failed{};
    static unsigned lines{};
    if(failed || lines>=4096)return;
    try{
        if(!lines++) {
            stream.open(std::filesystem::path(folder)/L"b8-window.tsv",std::ios::binary);
            stream<<"coreFrame\tgeneration\tticket\tsubmission\tdptBind\tdptBegin\tdptEnd"
                    "\tgbufBind\tgbufBegin\tgbufEnd\tstatus\n";
        }
        auto& s=e.timing.scene;
        stream<<frame<<'\t'<<e.generation<<'\t'<<e.ticket<<'\t'<<e.submission.serial
              <<'\t'<<w.d.bind<<'\t'<<w.d.begin<<'\t'<<w.d.end<<'\t'<<s.bind<<'\t'
              <<s.begin<<'\t'<<s.end<<'\t'<<(solo?"solo-":"")<<w.classify(e,stock)<<'\n';
        stream.flush();
        failed=!stream;
    }catch(...){failed=true;}
}
} // namespace ac6::b8window
