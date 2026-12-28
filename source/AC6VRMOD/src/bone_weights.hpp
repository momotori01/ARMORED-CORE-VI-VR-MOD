#pragma once
#include "bind_rig.hpp"
#include <vector>

// Diagnostic only. FLVER 0x2001b little-endian, in the file's own axes.
// Field formats: soulsmods/SoulsFormats, Formats/FLVER/{LayoutMember,Vertex}.cs
// A node number is never a shader slot, an actor identity or a live pose.
namespace ac6::rig::weights {
using detail::Bytes;
using detail::load;
constexpr unsigned maxNodes=512,maxMeshes=64;

struct Box {
    Vec lo{},hi{};
    void add(Vec v,bool first){
        if(first){lo=hi=v;return;}
        lo={(std::min)(lo.x,v.x),(std::min)(lo.y,v.y),(std::min)(lo.z,v.z)};
        hi={(std::max)(hi.x,v.x),(std::max)(hi.y,v.y),(std::max)(hi.z,v.z)};
    }
    bool usable() const {
        auto d=minus(hi,lo);
        return finite(lo) && finite(hi) && d.x>=0 && d.y>=0 && d.z>=0 &&
               dot(d,d)>1.e-8f && dot(d,d)<1.e5f;
    }
};
struct Inverse {
    Vec origin{},x{},y{},z{};
    bool valid{};
    Vec local(Vec v) const {
        auto a=minus(v,origin);
        return {dot(a,x),dot(a,y),dot(a,z)};
    }
};
// Use the full bind transform including nonuniform scale. Disconnected
// nodes have no unambiguous direct chain; never infer an inverse for them.
inline Inverse inverseBind(Bytes f,size_t nodes,unsigned count,int index){
    detail::Point p[4]={{},{1,0,0},{0,1,0},{0,0,1}};
    for(unsigned n=0;index!=-1;++n){
        if(n>=count || index<0 || unsigned(index)>=count) return {};
        auto at=nodes+128*size_t(index);
        if(load<unsigned>(f,at+60)&1) return {};
        for(auto& point:p) if(!point.apply(f,at)) return {};
        index=load<int16_t>(f,at+28);
    }
    auto delta=[&](unsigned i)->Vec{
        return {float(p[i].x-p[0].x),float(p[i].y-p[0].y),float(p[i].z-p[0].z)};
    };
    auto a=delta(1),b=delta(2),c=delta(3);
    float det=dot(a,cross(b,c));
    if(!std::isfinite(det) || std::abs(det)<1.e-8f) return {};
    return {{float(p[0].x),float(p[0].y),float(p[0].z)},scale(cross(b,c),1/det),
            scale(cross(c,a),1/det),scale(cross(a,b),1/det),true};
}
struct Node {
    Box box;Inverse inverse;unsigned flags;
    unsigned joint{};
    bool operator==(const Node& b) const {
        auto same=[](Vec v,Vec w){return !std::memcmp(&v,&w,sizeof(Vec));};
        return flags==b.flags && joint==b.joint && same(box.lo,b.box.lo) && same(box.hi,b.box.hi) &&
               inverse.valid==b.inverse.valid && same(inverse.origin,b.inverse.origin) &&
               same(inverse.x,b.inverse.x) && same(inverse.y,b.inverse.y) && same(inverse.z,b.inverse.z);
    }
};
inline constexpr const char* jointNames[]={"other","BD_Root","Spine1","Neck","Head","L_ArmJoint","R_ArmJoint"};
struct Field {unsigned type{},offset{};bool operator==(const Field&) const=default;};
struct Mesh {
    unsigned offset{},stride{},count{},layout{};
    bool weighted{};
    Field weight,index,normal;
    std::vector<unsigned> local;
    const char* issue{};
    bool operator==(const Mesh&) const=default;
};
struct Model {
    unsigned bytes{};
    std::vector<Node> nodes;
    std::vector<unsigned> base,bones;
    std::vector<Mesh> meshes;
    bool operator==(const Model&) const=default;
};
// Complete stock uploads can include a 256-byte alignment tail. Allow it
// only when a validated stream reaches the declared end of the payload.
inline Bytes payload(const Model& model,Bytes upload){
    const size_t end=model.bytes;
    if(upload.size()==end) return upload;
    if(upload.size()!=((end+255)&~size_t(255))) return {};
    for(const Mesh& m:model.meshes)
        if(!m.issue && m.offset+size_t(m.count)*m.stride==end) return upload.first(end);
    return {};
}

inline unsigned width(unsigned type){
    switch(type){
    case 1: case 22: case 24: case 26: case 46:return 8;
    case 2:return 12;
    case 3:return 16;
    case 0: case 16: case 17: case 18: case 19: case 20:
    case 21: case 23: case 45: case 47:return 4;
    default:return 0;
    }
}
inline bool normalType(unsigned t){
    return t==3 || t==16 || t==17 || t==18 || t==19 || t==24 || t==26 || t==46 || t==47;
}
inline const char* fields(Bytes f,size_t layout,size_t start,Mesh& m){
    auto n=load<unsigned>(f,layout);
    size_t at=load<unsigned>(f,layout+12);
    if(!n || n>32 || at<start || at+20*n>f.size()) return "members";
    unsigned cursor=0;
    for(unsigned i=0;i<n;++i,at+=20){
        unsigned off=load<unsigned>(f,at+4),type=load<unsigned>(f,at+8);
        unsigned semantic=load<unsigned>(f,at+12),channel=load<unsigned>(f,at+16);
        if(off!=cursor || !width(type) || cursor+width(type)>m.stride) return "member-range";
        if(!i && (semantic || type!=2 || channel)) return "position";
        cursor+=width(type);
        if(semantic<1 || semantic>3) continue;
        auto& field=semantic==1?m.weight:semantic==2?m.index:m.normal;
        if(field.type || !type || channel) return "channel";
        field={type,off};
    }
    if(cursor!=m.stride) return "stride";
    if(!m.weighted) return normalType(m.normal.type)?nullptr:"normal-format";
    auto w=m.weight.type,b=m.index.type;
    if(w!=16 && w!=19 && w!=22 && w!=26) return "weight-format";
    if(b!=17 && b!=18 && b!=23 && b!=24 && b!=47) return "index-format";
    return nullptr;
}

// The metadata may be the only part of the file in this block. Never
// follow an offset into the data payload, another block or another model.
inline std::optional<Model> describe(Bytes f){
    if(f.size()<128 || std::memcmp(f.data(),"FLVER\0L\0\x1b\0\x02\0",12)) return {};
    auto word=[&](size_t pos){return load<unsigned>(f,pos);};
    size_t end=word(12);
    unsigned count=word(28),meshes=word(32),layouts=word(84);
    if(end<128 || end>f.size() || !count || count>maxNodes || !meshes || meshes>maxMeshes ||
       word(36)!=meshes || !layouts || layouts>1024 || !word(16) || word(16)>(4u<<20)) return {};
    f=f.first(end);
    size_t nodes=128+size_t(word(20))*64+size_t(word(24))*32;
    size_t mesh=nodes+128*count,vb=mesh+48*meshes+32*size_t(word(80));
    size_t layout=vb+32*meshes,sk=layout+16*layouts+32*size_t(word(88));
    if(sk+32>end) return {};
    auto table=[&](size_t pos,unsigned n,unsigned stride){
        return pos>=sk+32 && pos+size_t(n)*stride<=end;
    };
    Model model;
    model.bytes=word(16);
    unsigned len=load<uint16_t>(f,sk);
    size_t base=word(sk+4);
    if(len>count || (len && !table(base,len,16))) return {};
    auto add=[&](std::vector<unsigned>& ids,unsigned i){
        if(i>=count || std::find(ids.begin(),ids.end(),i)!=ids.end()) return false;
        ids.push_back(i);
        return true;
    };
    for(unsigned i=0;i<len;++i) if(!add(model.base,word(base+16*i+8))) return {};
    for(unsigned i=0;i<count;++i){
        size_t at=nodes+128*i;
        unsigned flags=word(at+60);
        if((flags&9)==8) model.bones.push_back(i);
        model.nodes.push_back({{load<Vec>(f,at+48),load<Vec>(f,at+64)},
                               inverseBind(f,nodes,count,int(i)),flags});
        constexpr std::u16string_view labels[]={u"BD_Root",u"Spine1",u"Neck",u"Head",u"L_ArmJoint",u"R_ArmJoint"};
        size_t name=word(at+12);
        for(unsigned k=0;k<std::size(labels);++k){
            size_t bytes=labels[k].size()*2;
            if(name>=sk+32 && name+bytes+2<=end && !std::memcmp(f.data()+name,labels[k].data(),bytes) &&
               !load<uint16_t>(f,name+bytes)) model.nodes.back().joint=k+1;
        }
    }
    for(unsigned i=0;i<meshes;++i,mesh+=48){
        Mesh m;
        if(f[mesh]>1 || word(mesh+40)!=1 || !table(word(mesh+44),1,4)) return {};
        m.weighted=f[mesh]!=0;
        auto j=word(word(mesh+44));
        if(j>=meshes) return {};
        size_t row=vb+32*j;
        m.layout=word(row+4);m.stride=word(row+8);m.count=word(row+12);m.offset=word(row+28);
        if(m.layout>=layouts || !m.count || m.count>65535 || m.stride<12 || m.stride>256 ||
           size_t(m.offset)+m.stride*m.count>model.bytes) return {};
        for(const auto& prior:model.meshes)
            if(prior.offset<m.offset+m.stride*m.count &&
               m.offset<prior.offset+prior.stride*prior.count) return {};
        auto n=word(mesh+20);
        size_t list=word(mesh+28);
        if(n>count || (n && !table(list,n,4))) return {};
        for(unsigned k=0;k<n;++k) if(!add(m.local,word(list+4*k))) return {};
        m.issue=fields(f,layout+16*m.layout,sk+32,m);
        model.meshes.push_back(std::move(m));
    }
    return model;
}

inline int normalW(Bytes v,Field field){
    size_t pos=field.offset;
    if(field.type==3){
        auto w=load<float>(v,pos+12);
        return w>=0 && w<=65535 && w==std::floor(w)?int(w):-1;
    }
    if(field.type==18) return v[pos];
    if(width(field.type)==8) return load<int16_t>(v,pos+6);
    return v[pos+3];
}
inline float weight(Bytes v,Field f,unsigned lane){
    size_t at=f.offset;
    if(f.type==19) return v[at+lane]/255.f;
    if(f.type==16) return load<int8_t>(v,at+lane)/127.f;
    if(f.type==22) return (load<uint16_t>(v,at+2*lane)^0x8000u)/65535.f;
    return load<int16_t>(v,at+2*lane)/32767.f;
}

enum class Order : unsigned { Base, Node, Bone, Mesh, Unknown };
inline const char* label(Order o){
    constexpr const char* names[]={"base","node","bone","mesh","unresolved"};
    return names[unsigned(o)];
}
inline int node(const Model& model,const Mesh& mesh,Order o,unsigned slot){
    if(o==Order::Node) return slot<model.nodes.size()?int(slot):-1;
    const auto& ids=o==Order::Mesh?mesh.local:o==Order::Base?model.base:model.bones;
    return slot<ids.size()?int(ids[slot]):-1;
}
struct Bin {
    unsigned count{};
    double mass{};
    Box positions;
    std::array<Box,4> local{};
    unsigned exactOrders{};
};
struct Summary {
    unsigned distinct{},highest{},zero{},bad{};
    uint64_t ids0to63{};
    unsigned possible{},exact{},modelPossible{},modelExact{};
    Order order{Order::Unknown};
    std::vector<Bin> bins;
    uint64_t positiveMask(const Mesh& m) const {
        return m.weighted && !m.issue && distinct && highest<64 && !bad && !zero?ids0to63:0;
    }
    // Numeric range only. This does not associate a draw with a CBV.
    const char* below64() const {
        if(highest>=64) return "no";
        return distinct && !bad && !zero?"yes":"unknown";
    }
};
// Orders can differ outside the observed slots. A slot may still identify
// one node when every surviving order selects it and matches all six bounds.
struct Identity {
    int agreed=-1;
    int verified=-1;
};
inline Identity identify(const Model& model,const Mesh& mesh,const Summary& s,unsigned slot){
    unsigned candidates=s.possible|s.modelPossible;
    if(!candidates || s.bad || s.zero || slot>=s.bins.size() || !s.bins[slot].count) return {};
    int agreed=-1;
    for(unsigned j=0;j<4;++j) if(candidates&(1u<<j)){
        int n=node(model,mesh,Order(j),slot);
        if(n<0 || unsigned(n)>=model.nodes.size() || (agreed>=0 && n!=agreed)) return {};
        agreed=n;
    }
    return {agreed,(s.bins[slot].exactOrders&candidates)==candidates?agreed:-1};
}
inline void compare(const Model& model,const Mesh& mesh,Summary& s){
    // Bounds may span other meshes. A subset is inconclusive, never proof
    // against a candidate. Accept only a single complete six-extrema fit.
    constexpr float tolerance=.001f;
    for(unsigned space=0;space<(mesh.weighted?2u:1u);++space) for(unsigned j=0;j<4;++j){
        auto o=Order(j);
        if((o==Order::Mesh && mesh.local.empty()) || (o!=Order::Mesh && !mesh.local.empty()) ||
           (o==Order::Base && model.base.empty())) continue;
        bool transform=mesh.weighted && space==0;
        bool plausible=true,exact=true;
        for(unsigned i=0;i<s.bins.size();++i){
            auto& bin=s.bins[i];
            if(!bin.count) continue;
            int n=node(model,mesh,o,i);
            if(n<0){plausible=false;break;}
            const Node& b=model.nodes[n];
            if(!b.box.usable() || (transform && !b.inverse.valid)){exact=false;continue;}
            const auto& box=transform?bin.local[j]:bin.positions;
            bool complete=box.usable() && bin.count>=3;
            auto minDiff=minus(box.lo,b.box.lo),maxDiff=minus(b.box.hi,box.hi);
            for(float diff:{minDiff.x,minDiff.y,minDiff.z,maxDiff.x,maxDiff.y,maxDiff.z}){
                if(diff< -tolerance) plausible=false;
                if(std::abs(diff)>tolerance) complete=false;
            }
            if(complete) bin.exactOrders|=1u<<(j+space*4);
            else exact=false;
        }
        if(plausible) (space?s.modelPossible:s.possible)|=1u<<j;
        if(plausible && exact) (space?s.modelExact:s.exact)|=1u<<j;
    }
    const unsigned possible=s.possible|s.modelPossible,exact=s.exact|s.modelExact;
    for(auto& bin:s.bins)
        bin.exactOrders=(bin.exactOrders&s.possible)|((bin.exactOrders>>4)&s.modelPossible);
    if(s.distinct && !s.bad && !s.zero && exact==possible && std::has_single_bit(exact))
        s.order=Order(std::countr_zero(exact));
}
inline std::optional<Summary> measure(const Model& model,unsigned part,Bytes data,bool idsOnly=false){
    if(data.size()!=model.bytes || part>=model.meshes.size()) return {};
    const Mesh& m=model.meshes[part];
    if(m.issue) return {};
    Summary s;
    s.bins.resize(model.nodes.size());
    for(unsigned i=0;i<m.count;++i){
        auto v=data.subspan(m.offset+size_t(i)*m.stride,m.stride);
        auto p=load<Vec>(v,0);
        if(!finite(p) || dot(p,p)>1.e6f) return {};
        auto add=[&](unsigned id,float w){
            s.highest=(std::max)(s.highest,id);
            if(id<64) s.ids0to63|=uint64_t{1}<<id;
            if(id>=s.bins.size()){++s.bad;return;}
            auto& bin=s.bins[id];
            if(!bin.count) ++s.distinct;
            if(idsOnly){++bin.count;return;}
            bin.positions.add(p,!bin.count);
            if(m.weighted) for(unsigned j=0;j<4;++j){
                int n=node(model,m,Order(j),id);
                if(n<0 || !model.nodes[n].inverse.valid) continue;
                bin.local[j].add(model.nodes[n].inverse.local(p),!bin.count);
            }
            ++bin.count;
            bin.mass+=w;
        };
        if(!m.weighted){
            int w=normalW(v,m.normal);
            if(w<0) ++s.bad; else add(unsigned(w),1.f);
            continue;
        }
        float total=0;
        for(unsigned k=0;k<4;++k){
            float w=weight(v,m.weight,k);
            if(!w) continue; // including any index sentinel on an unused lane
            if(w<0 || (m.index.type==23 && k>=2)){++s.bad;continue;}
            total+=w;
            auto at=m.index.offset;
            auto id=m.index.type==23 || m.index.type==24?load<uint16_t>(v,at+2*k):unsigned(v[at+k]);
            add(id,w);
        }
        if(!total) ++s.zero;
        else if(std::abs(total-1.f)>.017f) ++s.bad;
    }
    if(s.distinct && !idsOnly) compare(model,m,s);
    return s;
}
} // namespace ac6::rig::weights
