#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace ac6::corebounds {
// Observed packed streams in the offline garage. These are identifiers for
// candidate geometry, not part numbers or dimensions. Never default by size.
struct Layout { unsigned vb,next,indices; };
constexpr Layout observed[]={
#define AC6_LAYOUT(id,vb,next,indices) {vb,next,indices},
#include "stock_layouts.inc"
#undef AC6_LAYOUT
};
struct Band {
    float left{},right{},back{},front{};
    unsigned count{};
};
struct Bounds {
    unsigned count{},vb{};
    float lo[3]{},hi[3]{};
    std::array<Band,24> bands{};
};
inline constexpr unsigned stride=44;
// Accept only a complete, tightly matching position stream. Re-check against
// the submitted draw before interpreting a result. Nothing retains vertex data.
inline Bounds measure(const unsigned char* p,size_t bytes,Layout layout){
    if(!p || bytes<layout.next || layout.vb>=layout.next ||
       layout.indices<3 || layout.indices>layout.vb/2) return {};
    const unsigned n=(layout.next-layout.vb)/stride;
    if(n<32 || n>65535) return {};
    unsigned largest=0;
    for(unsigned i=0;i<layout.indices;++i){
        uint16_t index;
        std::memcpy(&index,p+2*i,2);
        if(index>=n) return {};
        largest=std::max(largest,unsigned(index));
    }
    if(largest<n/3) return {};
    Bounds b{n,layout.vb};
    for(unsigned i=0;i<n;++i){
        float xyz[3];
        std::memcpy(xyz,p+layout.vb+stride*i,sizeof(xyz));
        for(int j=0;j<3;++j){
            if(!(std::abs(xyz[j])<30.f)) return {};
            if(i==0 || b.lo[j]>xyz[j]) b.lo[j]=xyz[j];
            if(i==0 || b.hi[j]<xyz[j]) b.hi[j]=xyz[j];
        }
    }
    for(int j=0;j<3;++j)
        if(b.hi[j]-b.lo[j]<.10f || b.hi[j]-b.lo[j]>15.f) return {};
    for(unsigned i=0;i<n;++i){
        float v[3];
        std::memcpy(v,p+layout.vb+stride*i,sizeof(v));
        auto k=size_t((v[1]-b.lo[1])/(b.hi[1]-b.lo[1])*float(b.bands.size()));
        auto& s=b.bands[std::min(k,b.bands.size()-1)];
        if(!s.count || s.left>v[0]) s.left=v[0];
        if(!s.count || s.right<v[0]) s.right=v[0];
        if(!s.count || s.back>v[2]) s.back=v[2];
        if(!s.count || s.front<v[2]) s.front=v[2];
        ++s.count;
    }
    return b;
}
// Previously unseen packed stream. In garage bind space the hull is several
// metres above ground. Require the later draw to confirm BOTH boundaries.
inline Bounds discover(const unsigned char* p,size_t bytes){
    if(!p || bytes<(512u<<10) || bytes>(4u<<20)) return {};
    auto plausible=[&](size_t pos){
        float xyz[3];
        std::memcpy(xyz,p+pos,sizeof(xyz));
        return xyz[1]>3.f && xyz[1]<17.f && std::abs(xyz[0])<8.f && std::abs(xyz[2])<9.f;
    };
    // Only try aligned starts. Skip false positives within the same run.
    unsigned attempts=0;
    for(unsigned vb=32768;vb<=bytes/2 && attempts<8;vb+=16){
        if(!plausible(vb) || plausible(vb-stride)) continue;
        unsigned end=vb;
        while(end+stride<=bytes && plausible(end)) end+=stride;
        if(end-vb<4096*stride || end-vb>65535*stride) continue;
        ++attempts;
        auto b=measure(p,bytes,{vb,end,vb/2});
        if(b.count && b.lo[0]<-.65f && b.hi[0]>.65f) return b;
    }
    return {};
}
} // namespace ac6::corebounds
