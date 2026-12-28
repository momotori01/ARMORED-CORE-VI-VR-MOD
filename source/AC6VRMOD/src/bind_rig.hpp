#pragma once
#include "stereo.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>

namespace ac6::rig {
struct Joints { Vec root,spine,neck,head,left,right; };
struct Palette {
    unsigned size{};
    bool fromBase{};
    std::array<int,6> slot{-1,-1,-1,-1,-1,-1};
    std::array<unsigned,6> depth{};
    bool operator==(const Palette&) const =default;
};
namespace detail {
using Bytes=std::span<const unsigned char>;
// All callers validate the containing record first. No alignment assumption.
template<class T> inline T load(Bytes f,size_t pos) noexcept {
    static_assert(std::endian::native==std::endian::little);
    T v;
    std::memcpy(&v,f.data()+pos,sizeof(v));
    return v;
}
inline Bytes model(Bytes bytes) noexcept {
    if(bytes.size()<64 || bytes.size()>(128u<<20)) return {};
    if(std::memcmp(bytes.data(),"BND4",4)!=0) return bytes;
    const auto count=load<uint32_t>(bytes,12);
    if(load<uint64_t>(bytes,32)!=36 || count>(bytes.size()-64)/36) return {};
    Bytes found{};
    for(size_t i=0;i<count;++i){
        const size_t at=72+36*i;
        if(load<uint32_t>(bytes,at+20)!=200) continue;
        const auto size=load<uint64_t>(bytes,at+8);
        const auto pos=load<uint32_t>(bytes,at+16);
        if(!found.empty() || load<uint64_t>(bytes,at)!=size || size<128 ||
           pos<64+36*count || pos>bytes.size() || size>bytes.size()-pos) return {};
        found=bytes.subspan(pos,size_t(size));
    }
    return found;
}

// Apply a single local transform to a descendant's point. Equivalent to
// read_core.py's T * Ry * Rz * Rx * S with column vectors.
struct Point {
    double x{},y{},z{};
    static void turn(double& a,double& b,double radians) noexcept {
        const double s=std::sin(radians),c=std::cos(radians),original=a;
        a=c*a-s*b; b=s*original+c*b;
    }
    bool apply(Bytes f,size_t at) noexcept {
        const auto t=load<Vec>(f,at),r=load<Vec>(f,at+16),s=load<Vec>(f,at+32);
        if(!finite(t) || !finite(r) || !finite(s)) return false;
        x*=s.x; y*=s.y; z*=s.z;
        turn(y,z,r.x);
        turn(x,y,r.z);
        turn(z,x,r.y);
        x+=t.x; y+=t.y; z+=t.z;
        return std::abs(x)<1e6 && std::abs(y)<1e6 && std::abs(z)<1e6;
    }
};
} // namespace detail

// Labels are fixed literals. No pointers into the asset are retained.
struct Issue { const char* reason="ok"; unsigned detail{}; };
// A streamed block with all metadata may omit the vertex payload. Files
// require the full payload by default. No name or pointer escapes.
inline std::optional<Joints> read(std::span<const unsigned char> bytes,bool headerOnly=false,
                                  Palette* palette=nullptr,Issue* issue=nullptr) noexcept {
    if(issue) *issue={};
    auto fail=[&](const char* reason,unsigned detail=0)->std::optional<Joints>{
        if(issue) *issue={reason,detail};
        return {};
    };
    if(palette) *palette={};
    using detail::load;
    static_assert(sizeof(Vec)==12 && sizeof(size_t)>=8);
    const auto f=detail::model(bytes);
    if(f.size()<128) return fail("short-model");
    if(std::memcmp(f.data(),"FLVER\0L\0\x1b\0\x02\0",12)!=0) return fail("version");
    auto word=[&](size_t pos)->size_t{return load<uint32_t>(f,pos);};
    const size_t end=word(12),size=word(16),count=word(28),meshes=word(32);
    constexpr size_t maxNodes=8192;
    if(end>f.size()) return fail("short-header",unsigned(end));
    if(!size || (!headerOnly && size>f.size()-end)) return fail("payload");
    if(count<6 || count>maxNodes) return fail("node-count",unsigned(count));
    if(!meshes || meshes>2048 || word(36)!=meshes) return fail("mesh-count",unsigned(meshes));
    // Products are evaluated in 64 bits, including invalid uint32 counts.
    const size_t nodes=128+word(20)*64+word(24)*32;
    const size_t sk=nodes+128*count+48*meshes+32*word(80)+32*meshes+
                    16*word(84)+32*word(88);
    if(sk+32>end) return fail("skeleton-bounds");
    if(load<uint16_t>(f,sk+2)!=count) return fail("row-count",load<uint16_t>(f,sk+2));
    const size_t extended=word(sk+8);
    if(extended<sk+32 || extended+16*count>end) return fail("row-bounds");
    auto node=[&](size_t i){return nodes+128*i;};
    auto disabled=[&](size_t i){return (word(node(i)+60)&1)!=0;};
    // Extended rows need not be in node order. Build the inverse once,
    // rejecting duplicate rows and ambiguous names rather than guessing.
    std::array<int16_t,maxNodes> rows;
    std::fill_n(rows.begin(),count,int16_t(-1));
    constexpr std::u16string_view names[]={u"BD_Root",u"Spine1",u"Neck",u"Head",
                                           u"L_ArmJoint",u"R_ArmJoint"};
    int indices[]={-1,-1,-1,-1,-1,-1};
    for(size_t i=0;i<count;++i){
        const auto row=extended+i*16;
        const auto index=word(row+8);
        const int parent=load<int16_t>(f,row),direct=load<int16_t>(f,node(i)+28);
        if(index>=count || rows[index]!=-1) return fail("row-index",unsigned(i));
        if(parent< -1 || parent>=int(count) || direct< -1 || direct>=int(count))
            return fail("parent-index",unsigned(i));
        rows[index]=int16_t(i);
        const auto name=word(node(i)+12);
        if(name<sk+32 || (name&1) || name+2>end) return fail("name-bounds",unsigned(i));
        for(unsigned k=0;k<6;++k){
            const size_t n=2*names[k].size();
            if(name+n+2<=end && !std::memcmp(f.data()+name,names[k].data(),n) &&
               !load<uint16_t>(f,name+n)){
                if(indices[k]!=-1) return fail("duplicate-joint",k);
                indices[k]=int(i);
            }
        }
    }
    // First indexed stream only. A palette number belongs to one mesh,
    // not to all the meshes in a FLVER. Do not reuse a node index as a slot.
    Palette mapping{};
    if(palette){
        const size_t mesh=nodes+128*count;
        // No local bone list on the measured 8070 mesh. In that case only
        // test the explicit base skeleton order, never raw node numbers.
        const bool base=word(mesh+20)==0;
        const size_t n=base?load<uint16_t>(f,sk):word(mesh+20);
        const size_t start=base?word(sk+4):word(mesh+28);
        const size_t stride=base?16:4;
        const size_t vb=word(mesh+44),face=word(mesh+36);
        if(f[mesh]==1 && n && n<=256 && n<=count && start>=sk+32 && start+stride*n<=end &&
           word(mesh+40)==1 && vb>=sk+32 && vb+4<=end && !word(vb) &&
           word(mesh+32) && face>=sk+32 && face+4<=end && !word(face)){
            auto indexAt=[&](size_t t){return word(start+stride*t+(base?8:0));};
            for(size_t t=0;t<n;++t){
                if(indexAt(t)>=count) return fail("palette-index",unsigned(t));
                for(size_t prev=0;prev<t;++prev)
                    if(indexAt(prev)==indexAt(t)) return fail("palette-duplicate",unsigned(t));
            }
            mapping.size=unsigned(n);
            mapping.fromBase=base;
            for(size_t k=0;k<6;++k){
                int i=indices[k];
                for(size_t hop=0;i>=0 && hop<count;++hop){
                    for(size_t t=0;t<n;++t){
                        if(indexAt(t)!=size_t(i)) continue;
                        if(mapping.slot[k]!=-1) return fail("palette-ambiguous",unsigned(k));
                        mapping.slot[k]=int(t);
                        mapping.depth[k]=unsigned(hop);
                    }
                    if(mapping.slot[k]>=0) break;
                    int parent=load<int16_t>(f,extended+16*rows[i]);
                    i=parent<0?-1:int(word(extended+16*parent+8));
                }
            }
        }
    }
    Joints result{};
    Vec* out[]={&result.root,&result.spine,&result.neck,&result.head,&result.left,&result.right};
    for(unsigned k=0;k<6;++k){
        int i=indices[k];
        if(i<0) return fail("missing-joint",k);
        detail::Point p{};
        // Bound both kinds of parent traversal without recursion. Disabled
        // nodes are stored relative to their closest enabled ancestor.
        size_t remaining=count;
        while(i>=0){
            if(!remaining) return fail("parent-cycle",k);
            if(!p.apply(f,node(i))) return fail("transform",k);
            --remaining;
            if(!disabled(i)){
                i=load<int16_t>(f,node(i)+28);
                continue;
            }
            for(;;){
                const int parent=load<int16_t>(f,extended+16*rows[i]);
                i=parent<0 ? -1 : int(word(extended+16*parent+8));
                if(i<0 || !disabled(i)) break;
                if(!remaining) return fail("ancestor-cycle",k);
                --remaining;
            }
        }
        *out[k]={float(-p.x),float(p.y),float(-p.z)};
    }
    if(palette) *palette=mapping;
    return result;
}
} // namespace ac6::rig
