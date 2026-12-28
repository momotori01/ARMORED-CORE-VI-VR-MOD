#pragma once
#include "hud_geometry.hpp"
#include "garage_spark_census.hpp"
#include <atomic>
#include <cstdio>
#include <memory>

// Garage-only observations. No replay, classification of gauges, GPU reads,
// screen-space claims, or persistent handles.
namespace ac6::garagedraw {
namespace geo=passes::hudgeo;
struct XY {float x,y;};
struct Bounds {float left,top,right,bottom;};
inline void extend(Bounds& b,XY p){
    b.left=std::min(b.left,p.x);b.right=std::max(b.right,p.x);
    b.top=std::min(b.top,p.y);b.bottom=std::max(b.bottom,p.y);
}
// Exact, axis-aligned pairs of triangles only. Reject two copies of a
// triangle and pairs sharing an outer edge instead of a diagonal.
inline bool rectangle(const XY* a,Bounds& b){
    b={a->x,a->y,a->x,a->y};
    for(unsigned i=1;i<6;++i) extend(b,a[i]);
    if(b.left==b.right || b.top==b.bottom)return false;
    unsigned mask[2]{};
    for(unsigned i=0;i<6;++i){
        if((a[i].x!=b.left && a[i].x!=b.right) ||
           (a[i].y!=b.top && a[i].y!=b.bottom))return false;
        auto bit=1u<<((a[i].x==b.right?1:0)+(a[i].y==b.bottom?2:0));
        if(mask[i/3]&bit)return false;
        mask[i/3]|=bit;
    }
    auto shared=mask[0]&mask[1];
    return shared==6 || shared==9;
}
// Observed draw layouts, not selection IDs. Never sample arbitrary CBs.
inline bool candidate(bool indexed,unsigned stride,unsigned count){
    if(!indexed)return stride==12 && count==6;
    return (stride==16 && count==30) || (stride==8 && count==6) ||
           (stride==12 && count==30) || (stride==20 && (count==48 || count==54)) ||
           (stride==24 && (count==366 || count==432));
}
struct Projection {
    unsigned offset{};
    float x{},y{},sx{},sy{};
};
struct Evidence {
    geo::Memory vb{},ib{};
    geo::Range vertices{},indices{};
    bool selected{},seen{},duplicate{};
    unsigned sampled{},count{};
    std::array<Projection,24> estimates{};
    // Test the hypothesis that two consecutive float4 rows transform
    // (x,y,0,1) to NDC on the 1920x1080 viewport. No raw CB bytes retained.
    void observe(const unsigned char* data,unsigned bytes,unsigned stride){
        if(seen){duplicate=true;sampled=count=0;return;}
        seen=true;
        if(!data || bytes<32 || bytes>1536 || bytes%16)return;
        sampled=bytes;
        const unsigned first=stride>=20?32u:0u;
        for(unsigned off=first;off+32<=bytes && count<estimates.size();off+=stride>=20?64:32){
            float m[8]{};
            std::memcpy(m,data+off,sizeof m);
            if(!std::all_of(m,m+8,[](float v){return std::isfinite(v) && std::abs(v)<=8.f;}) ||
               m[1]!=0 || m[4]!=0 || std::abs(m[0])<1e-10f || std::abs(m[5])<1e-10f)continue;
            estimates[count++]={off,(1+m[3])*960.f,(1-m[7])*540.f,960.f*m[0],-540.f*m[5]};
        }
    }
};
struct Shape {
    const char* status="unmeasured";
    unsigned xy{},attributes{},quads{};
    geo::Summary constants{};
    Evidence evidence{};
    Bounds all{};
    std::array<Bounds,64> box{};
};
inline unsigned hashBytes(unsigned h,const unsigned char* data,unsigned size){
    for(unsigned i=0;i<size;++i)h=(h^data[i])*16777619u;
    return h;
}
template<class Reader>
void measure(Reader& read,geo::Buffer vb,geo::Buffer ib,bool indexed,unsigned first,
             unsigned count,int base,unsigned instances,unsigned firstInstance,Shape& out){
    out={};
    if(instances!=1 || firstInstance){out.status="instance";return;}
    if(!vb.id || vb.offset%4 || (vb.stride!=8 && vb.stride!=12 && vb.stride!=16 &&
       vb.stride!=20 && vb.stride!=24) || !count || count>geo::maxIndices || count%3){
        out.status="layout";return;
    }
    auto vm=read.info(vb.id);
    auto& e=out.evidence;
    e.selected=candidate(indexed,vb.stride,count);
    e.vb=vm;
    if(!vm.upload && !e.selected){out.status="vertex-heap";return;}
    auto vertices=[&](const unsigned char* indices){
        auto vertex=[&](unsigned n)->int64_t{
            if(!indices)return int64_t(first)+n;
            uint32_t v=0;
            std::memcpy(&v,indices+size_t(n)*ib.stride,ib.stride);
            return int64_t(v)+base;
        };
        unsigned low=UINT32_MAX,high=0;
        for(unsigned j=0;j<count;++j){
            auto v=vertex(j);
            if(v<0 || v>UINT32_MAX){out.status="index";return;}
            low=std::min(low,unsigned(v));high=std::max(high,unsigned(v));
        }
        geo::Range span;
        if(high-low>=geo::maxVertexBytes/vb.stride ||
           !geo::range(vb,vm.capacity,low,high-low+1,span)){out.status="vertex-range";return;}
        e.vertices=span;
        if(!vm.upload){out.status="vertex-heap";return;}
        if(!read.read(vb.id,span,[&](const unsigned char* bytes){
            XY pair[6]{};
            unsigned h=2166136261u,attr=h;
            for(unsigned n=0;n<count;++n){
                auto index=vertex(n);
                if(index<low || index>high){out.status="unstable-index";return;}
                const auto* p=bytes+size_t(index-low)*vb.stride;
                XY xy{};
                std::memcpy(&xy,p,sizeof xy);
                if(!std::isfinite(xy.x) || !std::isfinite(xy.y)){out.status="nonfinite";return;}
                if(!n) out.all={xy.x,xy.y,xy.x,xy.y};
                extend(out.all,xy);
                h=hashBytes(h,p,8);
                attr=hashBytes(attr,p+8,vb.stride-8);
                pair[n%6]=xy;
                Bounds b{};
                if(n%6==5 && rectangle(pair,b)){
                    if(out.quads<out.box.size())out.box[out.quads]=b;
                    ++out.quads;
                }
            }
            out.xy=h;out.attributes=attr;out.status="input";
        })) out.status="vertex-read";
    };
    if(!indexed){vertices(nullptr);return;}
    if(!ib.id || (ib.stride!=2 && ib.stride!=4) || ib.offset%ib.stride){out.status="format";return;}
    auto im=read.info(ib.id);
    e.ib=im;
    geo::Range indices{};
    if(!geo::range(ib,im.capacity,first,count,indices)){out.status="index-range";return;}
    e.indices=indices;
    if(!im.upload){out.status=vm.upload?"index-heap":"vertex-heap";return;}
    if(!read.read(ib.id,indices,vertices))out.status="index-read";
}

// One bounded store for a single high-bit epoch. Only a slot number rides
// with the recorded draw. Concurrent callbacks hold the retired epoch alive.
struct Window {
    SparkCensus sparks; // Merged under hudtrace::guard, read after take + drain.
    SparkCensus other; // Commands on any non-display queue, unrelated until proven.
    unsigned epoch{},image{};
    std::atomic<unsigned> next{},bytes{};
    std::array<Shape,geo::maxDraws> shapes{};
    Window(unsigned e,unsigned n):epoch(e),image(n){}
    unsigned claim(){
        auto index=next.fetch_add(1);
        return index<shapes.size()?index+1:0;
    }
    void writeVertex(FILE* f,unsigned slot,unsigned list,unsigned ordinal,unsigned first,unsigned count,
                     unsigned stride) const {
        if(!slot || slot>shapes.size())return;
        auto& s=shapes[slot-1];
        auto& e=s.evidence;
        if(!e.selected)return;
        std::fprintf(f,"%u\t%u\t%u\t%u\t%u\t%s\t%llu\t%llu\t%llu\t%llu\t%llu\t%llu\t%u\t",
            list,ordinal,first,count,stride,s.status,(unsigned long long)e.vb.capacity,
            (unsigned long long)e.vertices.begin,(unsigned long long)e.vertices.end,
            (unsigned long long)e.ib.capacity,(unsigned long long)e.indices.begin,
            (unsigned long long)e.indices.end,e.sampled);
        for(unsigned i=0;i<e.count;++i){
            const auto& p=e.estimates[i];
            std::fprintf(f,"%s%u,%.9g,%.9g,%.9g,%.9g",i?";":"",p.offset,p.x,p.y,p.sx,p.sy);
        }
        std::fputc('\n',f);
    }
    void write(FILE* f,unsigned slot) const {
        if(!slot || slot>shapes.size()){std::fputs("\t\t\t\t\t\t\t",f);return;}
        auto& r=shapes[slot-1];
        std::fputc('\t',f);
        if(r.constants.partial)std::fputs("partial;",f);
        for(unsigned i=0;i<r.constants.count;++i){
            const auto& c=r.constants.constants[i];
            std::fprintf(f,"%s%u:b%u.%u=%s:%u:%x",i?";":"",c.root,c.reg,c.space,c.status,c.bytes,c.mask);
            for(unsigned k=0;k<(c.bytes+15)/16;++k)std::fprintf(f,":%08x",c.changes[k]);
        }
        std::fprintf(f,"\t%s",r.status);
        if(std::strcmp(r.status,"input")){std::fputs("\t\t\t\t\t",f);return;}
        std::fprintf(f,"\t%08x\t%08x\t%.9g,%.9g,%.9g,%.9g\t%u\t",r.xy,r.attributes,
                     r.all.left,r.all.top,r.all.right,r.all.bottom,r.quads);
        for(size_t i=0;i<r.quads && i<r.box.size();++i){
            auto& b=r.box[i];
            std::fprintf(f,"%s%.9g,%.9g,%.9g,%.9g",i?";":"",b.left,b.top,b.right,b.bottom);
        }
    }
};
inline std::atomic<std::shared_ptr<Window>> active{};
inline std::shared_ptr<Window> take(unsigned epoch){
    auto p=active.load();
    return p && p->epoch==epoch && active.compare_exchange_strong(p,nullptr)?p:nullptr;
}
} // namespace ac6::garagedraw
