#pragma once
#include "bind_rig.hpp"
#include "core_fit.hpp"
#include <algorithm>
#include <string_view>

namespace ac6::rig {
// Match the binder's model entry, not names inherited from another rig.
// Only the selectable full-size cores have a verified draw signature.
inline bool stock(unsigned id) noexcept {
    switch(id){
#define AC6_LAYOUT(id,vb,next,indices) case id:return true;
#include "stock_layouts.inc"
#undef AC6_LAYOUT
    default:return false;
    }
}
inline unsigned modelNumber(std::span<const unsigned char> data,Issue* issue=nullptr) noexcept {
    if(issue) *issue={"no-model-entry"};
    auto fail=[&](const char* reason){
        if(issue) *issue={reason};
        return 0u;
    };
    using detail::load;
    if(data.size()<100 || std::memcmp(data.data(),"BND4",4) || load<uint64_t>(data,32)!=36)
        return fail("binder-header");
    const auto n=load<uint32_t>(data,12);
    if(!n || n>64 || 64+36*n>data.size()) return fail("binder-count");
    unsigned model=0;
    for(unsigned i=0;i<n;++i){
        size_t at=72+36*i;
        if(load<uint32_t>(data,at+20)!=200) continue;
        if(model) return fail("multiple-models");
        const size_t end=load<uint32_t>(data,at+16);
        size_t name=load<uint32_t>(data,at+24);
        if(name<64+36*n || name%2 || end>data.size() || end<=name) return fail("filename-bounds");
        std::array<char,18> leaf{};
        unsigned len=0;
        bool terminated=false;
        for(unsigned j=0;j<512 && name+2<=end;++j,name+=2){
            auto c=load<uint16_t>(data,name);
            if(!c){terminated=true;break;}
            if(c=='/' || c=='\\'){len=0;continue;}
            if(len<leaf.size()) leaf[len]=c>127?'?':char(c>='A' && c<='Z'?c+32:c);
            ++len;
        }
        if(!terminated || len!=15 || std::memcmp(leaf.data(),"bd_m_",5) ||
           std::memcmp(leaf.data()+9,".flver",6)) return fail("filename-pattern");
        for(unsigned k=5;k<9;++k){
            if(leaf[k]<'0'||leaf[k]>'9') return fail("filename-digits");
            model=model*10+unsigned(leaf[k]-'0');
        }
        if(!model) return fail("filename-zero");
    }
    if(issue && model) *issue={};
    return model;
}
// Some retail binders omit the canonical filename. Match all three
// independently recorded geometry fields, never just a vertex count.
inline unsigned geometryNumber(detail::Bytes f,Issue* issue=nullptr) noexcept {
    if(issue) *issue={};
    auto fail=[&](const char* reason){
        if(issue) issue->reason=reason;
        return 0u;
    };
    if(f.size()<128 || std::memcmp(f.data(),"FLVER\0L\0\x1b\0\x02\0",12)) return fail("version");
    auto word=[&](size_t off)->size_t{return detail::load<uint32_t>(f,off);};
    const auto header=word(12),bytes=word(16),meshes=word(32),faces=word(80);
    if(bytes>(128u<<20) || meshes<2 || meshes>2048 || word(36)!=meshes ||
       !faces || faces>65536) return fail("table-count");
    size_t first=128+word(20)*64+word(24)*32+word(28)*128+48*meshes;
    size_t vb=first+32*faces;
    if(vb+32*meshes>header || vb+32*meshes>f.size()) return fail("table-bounds");
    const auto offset=word(vb+28),indices=word(first+8);
    // A two-field resemblance is only a diagnostic hint, never authority
    // to accept the header, resolve the model or place a seat.
    if(issue){
#define AC6_LAYOUT(id,at,end,n) if(offset==at && indices==n) issue->detail=id;
#include "stock_layouts.inc"
#undef AC6_LAYOUT
    }
    if(header>f.size()) return fail("short-header");
    if(word(first+12)!=0 || indices*2>offset) return fail("first-index");
    if(word(vb+8)!=44 || word(vb+40)!=36) return fail("stream-strides");
    auto next=bytes;
    for(size_t i=0;i<faces;++i){
        size_t start=word(first+32*i+12);
        if(start>offset && start<next) next=start;
    }
    if(next==bytes) return fail("second-index");
    if(offset+word(vb+12)*44>next || next-offset-word(vb+12)*44>=16) return fail("vertex-length");
#define AC6_LAYOUT(id,at,end,n) if(offset==at && next==end && indices==n) return id;
#include "stock_layouts.inc"
#undef AC6_LAYOUT
    return fail("layout-mismatch");
}
// BD3010 has a low, forward neck. Match the complete measured bind shape
// relative to BD_Root (1 mm per joint), not just a short neck on any rig.
inline bool nachtBind(const Joints& j) noexcept {
    auto matches=[&](Vec p,Vec expected){
        const auto d=minus(minus(p,j.root),expected);
        return dot(d,d)<=1.e-6f;
    };
    return matches(j.spine,{0,.7965f,-.0007f}) &&
           matches(j.neck,{0,1.6055f,.7329f}) &&
           matches(j.head,{0,1.7983f,.8077f}) &&
           matches(j.left,{-1.5316f,1.9147f,-.2926f}) &&
           matches(j.right,{1.5316f,1.9147f,-.2926f});
}
// The eye above and ahead of BD_Root, in metres: where the full-size cabin
// sticks out of this core's measured shell the least while the neck and the
// shoulders stay out of the front view, and the chin of a long head part
// (LOADER 4) stays above the monitor's upper frame, 40 degrees, as far as the
// core allows it. Method, numbers and pictures:
// docs/core_seats.md, tools/core_seats.py.
struct Berth { unsigned id; float up,ahead; };
// 3010: the low forward neck decides. The cabin sits as high as collarClear()
// lets it, with both sticks in the wider section behind the sloping nose.
inline constexpr Berth berths[]{
    {1010,1.23f, .05f},{1011,1.23f, .05f},{1080,1.14f,-.17f},{1400,1.29f,-.01f},
    {2010,1.20f,-.21f},{4010,1.05f,-.10f},{5010,1.14f, .04f},{6010,1.16f,-.19f},
    {7010,1.43f,-.22f},{8010,1.30f, .00f},{8020,1.46f,-.12f},{8030,1.36f,-.21f},
    {8031,1.32f,-.26f},{8040,2.05f, .25f},{8060,1.06f,-.27f},
    {3010, .96f,-.25f},
};
// For a core that was never measured (another number, a later update): the
// one rule that fits the measured seventeen best. It holds for each of them
// when that core is left out of the search.
inline constexpr Berth commonBerth{0,1.20f,-.20f};
// The highest eye that keeps the whole head cover, scan included, above the
// front view (26.6 degrees up, tests/rig_diagnostics.cpp).
inline float collarClear(const Joints& j,float eyeZ) noexcept {
    return j.neck.y-.5005f*(j.neck.z-eyeZ+1.24f*CoreCover::collarRadius);
}
inline Vec berthEye(const Berth& b,const Joints& j) noexcept {
    const float z=j.root.z+b.ahead;
    return {0,std::min({j.root.y+b.up,j.neck.y-.565f,collarClear(j,z)}),z};
}
inline bool upright(const Joints& j,float lowestNeck) noexcept {
    for(Vec p:{j.root,j.spine,j.neck,j.head,j.left,j.right})
        if(!finite(p) || dot(p,p)>400) return false;
    return std::abs(j.root.x)<=.15f && std::abs(j.spine.x)<=.15f &&
           std::abs(j.neck.x)<=.35f && std::abs(j.head.x)<=.5f &&
           j.head.y>=j.neck.y-.05f && dot(minus(j.head,j.neck),minus(j.head,j.neck))<=2.25f &&
           j.neck.y>=j.root.y+lowestNeck && j.neck.y<=j.root.y+4.5f &&
           j.spine.y>=j.root.y-.05f && j.spine.y<j.neck.y;
}
inline std::optional<CoreFit> seated(unsigned id,Vec eye,const Joints& j) noexcept {
    CoreFit fit{id,eye,j.spine,j.neck,j.head,j.left,j.right};
    if(!fit.valid() || !fit.cover().valid()) return {};
    return fit;
}
// Only the eye is fitted. Never move any joint to accommodate the seat.
// The head and the shoulders are independent of the outer armour envelope.
// This one is strict: it is also the check that a measured rig belongs to the
// core it was recorded for. The game's own skeleton goes through seat().
inline std::optional<CoreFit> place(unsigned id,const Joints& j) noexcept {
    if(!stock(id)) return {};
    const bool nacht=id==3010 && nachtBind(j);
    if(!upright(j,nacht?1.6f:1.61f)) return {};
    Vec eye=berthEye(commonBerth,j);
    for(const auto& b:berths) if(b.id==id) eye=berthEye(b,j);
    if(id==8070){
        // The narrow lower shell on 8070 cannot contain the whole
        // monitor skirt. Seat the full-size pedals and sticks higher and aft.
        eye.y=std::min(j.root.y+1.42f,j.neck.y-.56f);
        eye.z=std::clamp(j.neck.z+.04f,j.root.z-.25f,j.root.z+1.25f);
    }
    return seated(id,eye,j);
}
// The seat for whatever core the player has, from the skeleton the game itself
// loaded. The cockpit must never vanish because a core is unknown or its bones
// were changed, so everything that still looks like an AC gets the common rule.
inline std::optional<CoreFit> seat(unsigned id,const Joints& j) noexcept {
    if(auto fit=place(id,j)) return fit;
    if(!upright(j,.9f)) return {};
    return seated(id,berthEye(commonBerth,j),j);
}
} // namespace ac6::rig
