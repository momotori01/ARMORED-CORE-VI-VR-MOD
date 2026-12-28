#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>

// CPU-only checks. Coordinate space is the input stream, before the vertex
// shader. A shared quad may produce many different screen positions.
namespace ac6::passes::hudgeo {
using U64=uint64_t;
struct Buffer {U64 id{},offset{};unsigned stride{};};
struct Memory {U64 capacity{};unsigned heap{};bool upload{};};
struct Range {U64 begin{},end{};};
struct Result {
    Memory vb{},ib{};
    Range vertices{},indices{};
    unsigned low{},high{},samples{};
    float left{},top{},right{},bottom{};
    const char* status="missing";
    // AC TEST only. At most two axis-aligned local-origin hypotheses in the
    // existing 64-byte upload sample. Neither a bounding box nor an object ID.
    struct Origin {unsigned offset{}; float x{},y{},sx{},sy{};};
    std::array<Origin,2> origins{};
    unsigned originCount{};
};
constexpr unsigned maxDraws=192, maxIndices=8192, maxVertexBytes=128*1024, maxCB=6;
struct Constant {
    unsigned root{},reg{},space{},bytes{},mask{};
    U64 offset{},buffer{};
    std::array<unsigned,4> changes{};
    const char* status="unknown";
};
struct Summary {
    Result geometry;
    std::array<Constant,maxCB> constants{};
    // Diagnostic metadata only, set on a rejected b0. Do not read a partial range.
    U64 b0Capacity{},b0Bound{},b0Effective{};
    unsigned b0Declared{};
    unsigned count{};
    bool partial{};
};
inline bool range(Buffer b,U64 capacity,unsigned first,unsigned count,Range& out){
    if(!b.id || !b.stride || !count || b.offset>capacity) return false;
    U64 available=(capacity-b.offset)/b.stride;
    if(first>=available || count>available-first) return false;
    out={b.offset+U64(first)*b.stride,b.offset+(U64(first)+count)*b.stride};
    return true;
}
// Non-cryptographic change indicators. Neither raw constants nor shader code are stored.
inline void digest(Constant& c,const unsigned char* data,unsigned bytes){
    c.bytes=std::min(64u,bytes);
    for(unsigned i=0;i<c.bytes;++i){
        auto& v=c.changes[i/16];
        if(i%16==0) v=2166136261u;
        v=(v^data[i])*16777619u;
    }
    c.status="observed";
}
template<class Reader>
inline Result measure(Reader& reader,Buffer vb,Buffer ib,bool indexed,unsigned first,unsigned count,int base){
    Result out{};
    auto fail=[&](const char* s){out.status=s;out.samples=0;return out;};
    if(!vb.id || (vb.stride!=8 && vb.stride!=12 && vb.stride!=16 && vb.stride!=20) ||
       vb.offset%4 || !count || count>maxIndices) return fail("unsupported");
    out.vb=reader.info(vb.id);
    auto vertices=[&](const unsigned char* idx){
        auto index=[&](unsigned i)->int64_t{
            if(!idx) return int64_t(first)+i;
            uint32_t v=0;
            std::memcpy(&v,idx+size_t(i)*ib.stride,ib.stride);
            return int64_t(v)+base;
        };
        unsigned lo=UINT32_MAX,hi=0;
        for(unsigned i=0;i<count;++i){
            auto v=index(i);
            if(v<0 || v>UINT32_MAX){out.status="index-invalid";return;}
            lo=std::min(lo,unsigned(v));hi=std::max(hi,unsigned(v));
        }
        if(hi-lo>=maxVertexBytes/vb.stride){out.status="span-limit";return;}
        if(!range(vb,out.vb.capacity,lo,hi-lo+1,out.vertices)){out.status="vb-range";return;}
        out.low=lo;out.high=hi;
        if(!out.vb.upload){out.status="vb-not-upload";return;}
        if(!reader.read(vb.id,out.vertices,[&](const unsigned char* bytes){
            for(unsigned i=0;i<count;++i){
                // CPU-visible uploads may be updated. Recheck the index before use.
                auto v=index(i);
                if(v<lo || v>hi){out.status="index-changed";out.samples=0;return;}
                float xy[2];
                std::memcpy(xy,bytes+size_t(v-lo)*vb.stride,sizeof(xy));
                if(!std::isfinite(xy[0]) || !std::isfinite(xy[1])){
                    out.status="nonfinite";out.samples=0;return;
                }
                if(!i){out.left=out.right=xy[0];out.top=out.bottom=xy[1];}
                out.left=std::min(out.left,xy[0]);out.right=std::max(out.right,xy[0]);
                out.top=std::min(out.top,xy[1]);out.bottom=std::max(out.bottom,xy[1]);
            }
            out.samples=count;out.status="input-xy";
        })) out.status="vb-map";
    };
    if(!indexed) vertices(nullptr);
    else{
        if(!ib.id || (ib.stride!=2 && ib.stride!=4) || ib.offset%ib.stride) return fail("ib-format");
        out.ib=reader.info(ib.id);
        if(!range(ib,out.ib.capacity,first,count,out.indices)) return fail("ib-range");
        if(!out.ib.upload) return fail("ib-not-upload");
        if(!reader.read(ib.id,out.indices,vertices)) return fail("ib-map");
    }
    return out;
}
} // namespace ac6::passes::hudgeo
