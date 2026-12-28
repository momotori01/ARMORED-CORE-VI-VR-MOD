#pragma once
#include "bone_weights.hpp"

// Stock FLVER 0x2001b. Transient topology for first-mesh diagnostics only.
// A parent relation never certifies a draw, a b5 address or a rigid socket.
namespace ac6::rig::links {
using detail::load;
struct Edge {
    int direct=-1,ext=-1,base=-1,bind=-1;
    bool operator==(const Edge&)const=default;
};
using Tree=std::vector<Edge>;
// Lowest common ancestor in one checked parent table. Distances start at
// the named attachment and verified weighted node, not their parents.
struct Common {int node=-1,socket=-1,weighted=-1;};
inline Common common(const Tree& t,int socket,int weighted,int Edge::*field){
    if(t.empty() || t.size()>weights::maxNodes || !field ||
       socket<0 || weighted<0)return {};
    std::array<int,weights::maxNodes> depth{};
    int steps=0;
    for(int p=socket;p!=-1;p=t[p].*field){
        if(p<0 || size_t(p)>=t.size() || depth[p])return {};
        depth[p]=++steps;
    }
    Common out{};
    steps=0;
    for(int p=weighted;p!=-1;p=t[p].*field){
        if(p<0 || size_t(p)>=t.size() || size_t(steps)>=t.size())return {};
        if(out.node<0 && depth[p])out={p,depth[p]-1,steps};
        ++steps;
    }
    return out;
}
// Both FLVER skeleton tables must be complete permutations here. Each
// parent in a skeleton table is a row number, not a node identifier.
inline Tree parse(detail::Bytes f,const weights::Model& m){
    if(f.size()<128 || std::memcmp(f.data(),"FLVER\0L\0\x1b\0\x02\0",12))return {};
    auto word=[&](size_t at)->size_t{return load<uint32_t>(f,at);};
    size_t end=word(12),n=word(28),nodes=128+64*word(20)+32*word(24);
    size_t sk=nodes+128*n+80*word(32)+32*word(80)+16*word(84)+32*word(88);
    if(!n || n!=m.nodes.size() || n>weights::maxNodes || n!=m.base.size() ||
       word(32)!=word(36) || end>f.size() || sk+32>end ||
       load<uint16_t>(f,sk)!=n || load<uint16_t>(f,sk+2)!=n)return {};
    Tree t(n);
    for(size_t i=0;i<n;++i){
        int p=load<int16_t>(f,nodes+128*i+28);
        if(p< -1 || p>=int(n) || m.nodes[i].flags!=word(nodes+128*i+60))return {};
        t[i].direct=p;
    }
    for(unsigned pass=0;pass<2;++pass){
        size_t at=word(sk+4+4*pass);
        if(at<sk+32 || at+16*n>end)return {};
        std::array<bool,weights::maxNodes> seen{};
        for(size_t i=0;i<n;++i){
            size_t node=word(at+16*i+8);
            int parent=load<int16_t>(f,at+16*i);
            if(node>=n || seen[node] || (!pass && m.base[i]!=node) ||
               parent< -1 || parent>=int(n))return {};
            seen[node]=true;
            auto p=parent<0?n:word(at+16*size_t(parent)+8);
            if(parent>=0 && p>=n)return {};
            (pass?t[node].ext:t[node].base)=parent<0?-1:int(p);
        }
    }
    for(size_t i=0;i<n;++i){
        int p=t[i].direct;
        if(m.nodes[i].flags&1){
            p=t[i].ext;
            size_t hops=0;
            while(p>=0 && (m.nodes[p].flags&1)){
                if(++hops>=n)return {};
                p=t[p].ext;
            }
        }
        t[i].bind=p;
    }
    // Reject malformed chains even when a weighted node precedes the cycle.
    for(auto field:{&Edge::direct,&Edge::ext,&Edge::base,&Edge::bind}){
        std::array<unsigned,weights::maxNodes> seen{};
        for(unsigned i=0;i<n;++i){
            int p=int(i);
            while(p>=0 && !seen[p]){seen[p]=i+1;p=t[p].*field;}
            if(p>=0 && seen[p]==i+1)return {};
        }
    }
    return t;
}
struct Hit {int node=-1,slot=-1,hops=-1;const char* status="none";};
// Never skip an uncertain closer match. Resolved vertices have positive
// weights and agree on all six bounds under every surviving mapping.
inline Hit nearest(const Tree& tree,const weights::Model& m,const weights::Summary& s,
                   int child,int Edge::*field){
    if(tree.empty() || tree.size()!=m.nodes.size() || m.meshes.empty() ||
       !s.positiveMask(m.meshes[0]) || s.bins.size()!=tree.size() ||
       !(s.possible|s.modelPossible) || !field)return {-1,-1,-1,"invalid"};
    const auto& mesh=m.meshes[0];
    int n=child;
    for(int depth=0;n!=-1;++depth){
        if(n<0 || n>=int(tree.size()) || depth>=int(tree.size()))return {-1,-1,-1,"invalid"};
        for(unsigned k=0;k<s.bins.size();++k)if(s.bins[k].count){
            bool possible=false;
            for(unsigned j=0;j<4;++j)if((s.possible|s.modelPossible)&(1u<<j)){
                if(weights::node(m,mesh,weights::Order(j),k)==n)possible=true;
            }
            if(!possible)continue;
            auto id=weights::identify(m,mesh,s,k);
            if(id.verified!=n)return {n,-1,depth,"unverified"};
            return {n,int(k),depth,"verified"};
        }
        n=tree[n].*field;
    }
    return {};
}
} // namespace ac6::rig::links
