#pragma once
#include "core_visibility.hpp"
#include <algorithm>
#include <cstring>

// AC TEST only. Observations never alter drawing or drive the camera.
// No raw vertices, indices, resource handles or material data leave the callback.
namespace ac6::partshape {
inline bool enabled{};
inline bool requested(){
    wchar_t v[4]{};
    return corevisibility::enabled &&
        GetEnvironmentVariableW(L"AC6VR_TEST_PART_SHAPES",v,4)==1 && v[0]==L'1';
}
struct Layout {unsigned size,offset,first,count,limit;};
// The end of each packed range is bounded by the following index block.
// 81808 has no observed full upload. Its draw capacity is measured only.
inline constexpr Layout layouts[]={
    {1819392,152128,0,42309,914128},{1819392,1064192,457064,41583,1814752},
    {2153728,416144,0,115632,2152304},{1753344,303728,0,82758,1665312},
    {0,81808,0,22698,0}
};
inline bool match(uint64_t offset,unsigned stride,unsigned first,unsigned count){
    if(stride==44) for(auto l:layouts)
        if(l.offset==offset && first==l.first && count==l.count) return true;
    return false;
}
struct Box {
    unsigned n{};
    float lo[3]{},hi[3]{};
    void add(const float* p){
        for(unsigned j=0;j<3;++j){
            if(!n || lo[j]>p[j]) lo[j]=p[j];
            if(!n || hi[j]<p[j]) hi[j]=p[j];
        }
        ++n;
    }
};
// Bind-space measurements only. Band 0 is below 4 m, 65 starts at 12 m.
// The middle 64 bands have a 0.125 m pitch. No source ordering is retained.
inline constexpr unsigned bandCount=66;
inline unsigned heightBand(float y){
    return y<4.f?0u:y>=12.f?65u:1u+unsigned((y-4.f)*8.f);
}
struct Band {
    Box vertices{};
    float minAbsX{};
    unsigned centerGroups{};
    uint64_t depthMask{};
    // Raw bind X, not screen sides. Preserve the original centre measurement.
    unsigned negGroups{},posGroups{};
    uint64_t negMask{},posMask{};
    void vertex(const float* v){
        const float x=std::abs(v[0]);
        if(!vertices.n || x<minAbsX) minAbsX=x;
        vertices.add(v);
    }
};
// Bits cover [-2,2) in 1/16 m cells. A set bit only means that the
// bounding box of an index triplet could enter the central 25 cm strip.
// No triangle intersection, skin transform, pixel test or ownership claim.
inline uint64_t depthMask(float nearZ,float farZ){
    if(farZ<-2.f || nearZ>=2.f || farZ<nearZ) return 0;
    auto cell=[](float z){return z<=-2.f?0u:z>=2.f?63u:unsigned((double(z)+2.)*16.);};
    return (~uint64_t(0)<<cell(nearZ)) & (~uint64_t(0)>>(63-cell(farZ)));
}
using Bands=std::array<Band,bandCount>;
inline void centerRange(Bands& bands,const Box& group){
    if(group.n!=3 || group.lo[0]>.25f || group.hi[0]<-.25f) return;
    // Closed edges include boundary contact in both adjacent strips.
    // A single triplet can span strips or bands without vertices in them.
    const bool center=group.lo[0]<=.125f && group.hi[0]>=-.125f;
    const bool negative=group.lo[0]<=-.125f;
    const bool positive=group.hi[0]>=.125f;
    const unsigned last=heightBand(group.hi[1]);
    const auto mask=depthMask(group.lo[2],group.hi[2]);
    for(unsigned i=heightBand(group.lo[1]);i<=last;++i){
        auto& row=bands[i];
        if(center){++row.centerGroups;row.depthMask|=mask;}
        if(negative){++row.negGroups;row.negMask|=mask;}
        if(positive){++row.posGroups;row.posMask|=mask;}
    }
}
struct Slice {
    unsigned offset{};
    const char* status="missing";
    Box all{};
    std::array<Box,64> lanes{};
    Bands bands{};
};
struct Summary {Slice slice[2];};
using Ref=std::shared_ptr<const Summary>;
inline void measure(Slice& s,const unsigned char* p,size_t bytes,Layout l){
    s={};s.offset=l.offset;s.status="range";
    if(!p || !l.size || l.size!=bytes || l.limit>bytes || l.limit<=l.offset ||
       l.first>l.offset/2 || !l.count || l.count>l.offset/2-l.first) return;
    const auto n=(l.limit-l.offset)/44;
    if(n<32 || n>65535) return;
    unsigned largest=0;
    bool wideLane=false;
    Box triplet{};
    for(unsigned i=0;i<l.count;++i){
        uint16_t k;
        std::memcpy(&k,p+2*(i+l.first),2);
        if(k>=n){s.status="index";return;}
        largest=std::max<unsigned>(largest,k);
        auto b=p+l.offset+44*k;
        float v[3];std::memcpy(v,b,12);
        for(float x:v) if(!(std::abs(x)<30.f)){s.status="position";return;}
        unsigned sum=0;
        for(unsigned j=0;j<4;++j) if(b[24+j]){
            // An unverified palette cannot vouch for any lane. Still validate
            // every index, XYZ and weight sum and retain the overall box only.
            if(b[20+j]>=s.lanes.size()) wideLane=true;
            else s.lanes[b[20+j]].add(v);
            sum+=b[24+j];
        }
        if(sum<251 || sum>259){s.status="weights";return;}
        s.all.add(v);
        s.bands[heightBand(v[1])].vertex(v);
        triplet.add(v);
        if(triplet.n==3){centerRange(s.bands,triplet);triplet={};}
    }
    if(wideLane) s.lanes={};
    s.status=largest<n/3?"span":wideLane?"position-only":"candidate";
}
inline Ref inspect(const unsigned char* p,size_t bytes) noexcept {
    if(!p || !bytes) return {};
    try{
        std::shared_ptr<Summary> result;
        unsigned m=0;
        for(auto l:layouts) if(l.size && l.size==bytes){
            if(!result) result=std::make_shared<Summary>();
            if(m>=2) return {};
            measure(result->slice[m++],p,bytes,l);
        }
        return result;
    }catch(...){return {};}
}
inline std::string encodeBoxes(const Summary& summary,unsigned frame,unsigned submit,
                               unsigned copy,unsigned generation,bool first){
    if(!frame || !submit || !copy || !generation) return {};
    std::string text;
    if(first) text="uploadFrame\tsubmit\tcopy\tgeneration\toffset\tstatus\tlane\trefs\tloX\tloY\tloZ\thiX\thiY\thiZ\n";
    for(auto& s:summary.slice) if(s.offset){
        const bool ok=std::string_view(s.status)=="candidate";
        const bool coordinates=ok || std::string_view(s.status)=="position-only";
        for(int i=-1;i<64;++i){
            const auto& b=i<0?s.all:s.lanes[i];
            if(i>=0 && (!ok || !b.n)) continue;
            char buf[256];
            int n=std::snprintf(buf,sizeof(buf),"%u\t%u\t%u\t%u\t%u\t%s\t%d\t",
                frame,submit,copy,generation,s.offset,s.status,i);
            if(n<=0 || n>=int(sizeof(buf))) return {};
            text.append(buf,n);
            if(!coordinates){text+="\t\t\t\t\t\t\n";continue;}
            n=std::snprintf(buf,sizeof(buf),"%u\t%.8g\t%.8g\t%.8g\t%.8g\t%.8g\t%.8g\n",
                b.n,b.lo[0],b.lo[1],b.lo[2],b.hi[0],b.hi[1],b.hi[2]);
            if(n<=0 || n>=int(sizeof(buf))) return {};
            text.append(buf,n);
        }
    }
    return text;
}
inline std::string encodeBands(const Summary& summary,unsigned frame,unsigned submit,
                               unsigned copy,unsigned generation,bool first){
    if(!frame || !submit || !copy || !generation) return {};
    std::string text;
    if(first) text="uploadFrame\tsubmit\tcopy\tgeneration\toffset\tstatus\tband\trefs\tloX\tloY\tloZ\thiX\thiY\thiZ\tminAbsX\tcenterGroups\tcenterZMask"
                   "\tnegXGroups\tnegXZMask\tposXGroups\tposXZMask\n";
    for(const auto& s:summary.slice) if(s.offset){
        const auto status=std::string_view(s.status);
        const bool ok=status=="candidate" || status=="position-only";
        for(int i=ok?0:-1;i<int(bandCount);++i){
            char buf[320]{};
            int n=std::snprintf(buf,sizeof(buf),"%u\t%u\t%u\t%u\t%u\t%s\t%d\t",
                frame,submit,copy,generation,s.offset,s.status,i);
            if(n<=0 || n>=int(sizeof(buf))) return {};
            text.append(buf,n);
            // A failed slice never publishes even partially valid dimensions.
            if(!ok){text.append(13,'\t');text+='\n';break;}
            const auto& row=s.bands[i];
            const auto& v=row.vertices;
            if(v.n){
                n=std::snprintf(buf,sizeof(buf),"%u\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t",
                    v.n,v.lo[0],v.lo[1],v.lo[2],v.hi[0],v.hi[1],v.hi[2],row.minAbsX);
                if(n<=0 || n>=int(sizeof(buf))) return {};
                text.append(buf,n);
            }else{text+='0';text.append(8,'\t');}
            n=std::snprintf(buf,sizeof(buf),"%u\t%016llx\t%u\t%016llx\t%u\t%016llx\n",
                            row.centerGroups,static_cast<unsigned long long>(row.depthMask),
                            row.negGroups,static_cast<unsigned long long>(row.negMask),
                            row.posGroups,static_cast<unsigned long long>(row.posMask));
            if(n<=0 || n>=int(sizeof(buf))) return {};
            text.append(buf,n);
        }
    }
    return text;
}
struct Pass {
    unsigned stamp{},draw{},offset{},list{},generation{};
    uint64_t capacity{};
    const char *vs="unknown",*ps="unknown";
    bool partial=true;
    corevisibility::Targets targets{};
    corevisibility::View view{};
};
template<size_t N> struct Records {
    std::array<Pass,N> rows{};
    unsigned used{};
    bool lost{};
    void reset(){used=0;lost=false;}
    void add(Pass p){
        if(!p.stamp || !p.draw || !p.offset || used==N){lost=true;return;}
        rows[used++]=p;
    }
};
struct List:Records<32>{
    void capture(unsigned stamp,unsigned draw,unsigned offset,uint64_t capacity,
                 const corevisibility::List& state,const corevs::Record& info){
        Pass p{stamp,draw,offset,0,0,capacity};
        if(state.targets.stamp==stamp) p.targets=state.targets;
        if(state.view.stamp==stamp) p.view=state.view;
        if(info){
            p.vs=corevisibility::tag(info->vs);p.ps=corevisibility::tag(info->ps);
            p.partial=info->truncated || info->skinTruncated || std::string_view(info->status)!="dxc";
        }
        add(p);
    }
};
struct Batch:Records<64>{
    void submit(Pass p,unsigned stamp,unsigned list,unsigned generation,uint64_t offset){
        if(!list || !generation || p.stamp!=stamp || p.offset!=offset){lost=true;return;}
        p.list=list;p.generation=generation;add(p);
    }
    std::string encode(unsigned sample,unsigned frame,bool gap,bool first)const{
        std::string text;
        if(first) text="sample\tframe\tlist\tdraw\tgeneration\toffset\tcapacity\tvs\tps\tpartial\ttargetKnown\trtCount\trtW\trtH\tdepthW\tdepthH\tviewKnown\tvw\tvh\tincomplete\townerKnown\tsuppressed\n";
        for(unsigned i=0;i<used;++i){
            const auto& p=rows[i];
            const auto& t=p.targets;
            char buf[384];
            int n=std::snprintf(buf,sizeof(buf),"%u\t%u\t%u\t%u\t%u\t%u\t%llu\t%s\t%s\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%.8g\t%.8g\t%u\t0\t0\n",
                sample,frame,p.list,p.draw,p.generation,p.offset,(unsigned long long)p.capacity,p.vs,p.ps,
                unsigned(p.partial),unsigned(t.known && t.stamp==frame),t.count,t.color.w,t.color.h,t.depth.w,t.depth.h,
                unsigned(p.view.stamp==frame),p.view.width,p.view.height,unsigned(gap || lost || p.stamp!=frame));
            if(n<=0 || n>=int(sizeof(buf))) return {};
            text.append(buf,n);
        }
        return text;
    }
};
inline Batch batch;
}
