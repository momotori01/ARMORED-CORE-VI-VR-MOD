#pragma once
#include "core_bounds.hpp"
#include "rig_anchor.hpp"
#include <atomic>
#include <memory>
#include <vector>
#include <tuple>

// Offline garage measurement only. Bind space, right/up/forward in metres.
// Do not preserve source ordering, topology, UVs, materials or skin weights.
namespace ac6::corepoints {
using corebounds::Layout;
constexpr unsigned models[]={
#define AC6_LAYOUT(id,vb,next,indices) id,
#include "stock_layouts.inc"
#undef AC6_LAYOUT
};
constexpr auto count=std::size(models);
static_assert(count==std::size(corebounds::observed));
constexpr auto index(unsigned id){
    for(size_t i=0;i<count;++i) if(models[i]==id) return i;
    return count;
}
constexpr size_t maxLive=16u<<20,maxFiles=12u<<20;
inline std::atomic<size_t> live{};
struct Cloud {
    unsigned model{},vertices{};
    size_t bytes{};
    std::vector<Vec> points;
    Cloud()=default;
    Cloud(const Cloud&)=delete;
    ~Cloud(){live-=bytes;}
};
using Ref=std::shared_ptr<const Cloud>;
inline Ref sample(const unsigned char* data,size_t length,Layout l,const corebounds::Bounds& b) noexcept {
    unsigned id=0;
    for(size_t i=0;i<count;++i){
        auto v=corebounds::observed[i];
        if(l.vb==v.vb && l.next==v.next && l.indices==v.indices) id=models[i];
    }
    if(!id || !data || length<l.next || b.vb!=l.vb ||
       b.count!=(l.next-l.vb)/corebounds::stride || b.count>65535) return {};
    try {
        auto cloud=std::make_shared<Cloud>();
        const size_t bytes=sizeof(Cloud)+b.count*sizeof(Vec);
        if(live.fetch_add(bytes)>maxLive-bytes){
            live-=bytes;
            return {};
        }
        cloud->bytes=bytes;
        cloud->model=id;
        cloud->vertices=b.count;
        auto& points=cloud->points;
        points.reserve(b.count);
        std::array<uint64_t,1024> used{};
        for(unsigned k=0;k<l.indices;++k){
            uint16_t vertex;
            std::memcpy(&vertex,data+2*k,2);
            if(vertex>=b.count) return {};
            const uint64_t mask=uint64_t(1)<<(vertex%64);
            if(used[vertex/64]&mask) continue;
            used[vertex/64]|=mask;
            float p[3];
            std::memcpy(p,data+l.vb+vertex*corebounds::stride,sizeof(p));
            for(unsigned a=0;a<3;++a)
                if(!std::isfinite(p[a]) || p[a]<b.lo[a] || p[a]>b.hi[a]) return {};
            points.push_back({-p[0],p[1],-p[2]});
        }
        auto key=[](const Vec& p){return std::tie(p.x,p.y,p.z);};
        std::sort(points.begin(),points.end(),[&](const auto& a,const auto& b){return key(a)<key(b);});
        points.erase(std::unique(points.begin(),points.end(),[&](const auto& a,const auto& b){
            return key(a)==key(b);
        }),points.end());
        return points.size()>=32?cloud:Ref{};
    }catch(...){return {};}
}

// Match only a previously submitted full transfer. Buffer numbers are
// generation-specific; a later upload to the same destination supersedes it.
struct Pending {
    struct Slot {unsigned dst{},frame{};Ref cloud;bool done{};};
    std::array<Slot,count> records{};
    std::array<bool,count> shellSaved{};
    size_t written{};
    void observe(unsigned dst,unsigned frame,Ref c){
        for(auto& slot:records) if(slot.dst==dst && !slot.done) slot={};
        if(!dst || !c || index(c->model)==count) return;
        auto& slot=records[index(c->model)];
        if(!slot.done) slot={dst,frame,std::move(c)};
    }
    // ACS1 is geometry only. It cannot serve as a joint source or replace
    // a later ACP1 observation. The 12 MiB budget covers both sets together.
    template<class Save>
    bool publishShell(unsigned model,unsigned dst,unsigned sample,unsigned frame,Save save){
        const auto i=index(model);
        if(i==count || !dst || !sample || shellSaved[i]) return false;
        const auto& r=records[i];
        if(!r.cloud || r.done || r.dst!=dst || r.frame>=frame || r.cloud->model!=model) return false;
        const auto l=corebounds::observed[i];
        const auto& p=r.cloud->points;
        if(r.cloud->vertices!=(l.next-l.vb)/corebounds::stride ||
           p.size()<32 || p.size()>r.cloud->vertices) return false;
        const uint32_t header[]={0x31534341,model,dst,sample,frame,l.vb,l.next,
                                 l.indices,r.cloud->vertices,unsigned(p.size())};
        static_assert(sizeof(header)==40 && sizeof(Vec)==12 && std::is_trivially_copyable_v<Vec>);
        const auto bytes=sizeof(header)+p.size()*sizeof(Vec);
        if(bytes>maxFiles-written) return false;
        std::vector<char> output(bytes);
        std::memcpy(output.data(),header,sizeof(header));
        std::memcpy(output.data()+sizeof(header),p.data(),p.size()*sizeof(Vec));
        if(!save(output.data(),bytes)) return false;
        written+=bytes;
        shellSaved[i]=true;
        return true;
    }
    // Little-endian ACP1, nine u32s, six XYZ joints and sorted unique XYZ points.
    template<class Save>
    bool publish(unsigned model,unsigned dst,unsigned sample,unsigned frame,
                 const rig::Joints& j,Save save){
        const auto i=index(model);
        if(i==count || !sample || !dst || !rig::place(model,j)) return false;
        auto& r=records[i];
        if(!r.cloud || r.done || r.dst!=dst || r.frame>=frame) return false;
        const auto layout=corebounds::observed[i];
        const auto& points=r.cloud->points;
        const uint32_t header[]={0x31504341,model,dst,sample,frame,layout.vb,layout.next,
                                 layout.indices,r.cloud->vertices,unsigned(points.size())};
        static_assert(sizeof(Vec)==12 && std::is_trivially_copyable_v<Vec>);
        const Vec joints[]={j.root,j.spine,j.neck,j.head,j.left,j.right};
        const auto bytes=sizeof(header)+sizeof(joints)+sizeof(Vec)*points.size();
        if(bytes>maxFiles-written) return false;
        std::vector<char> output(bytes);
        auto p=output.data();
        std::memcpy(p,header,sizeof(header));
        std::memcpy(p+sizeof(header),joints,sizeof(joints));
        std::memcpy(p+sizeof(header)+sizeof(joints),points.data(),points.size()*sizeof(Vec));
        if(!save(output.data(),bytes)) return false;
        written+=bytes;
        r.cloud.reset();
        r.done=true;
        return true;
    }
};
}
