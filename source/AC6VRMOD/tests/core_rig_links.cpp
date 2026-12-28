// Synthetic node numbers only. No game assets needed.
#include "core_rig_links.hpp"
#include <cstdio>
using namespace ac6::rig;
#define CHECK(expr) do{if(!(expr)){std::fprintf(stderr,"FAIL line %d %s\n",__LINE__,#expr);return 1;}}while(0)
int main(){
    constexpr unsigned n=105,nodes=128,sk=nodes+128*n+80,base=sk+32,ext=base+16*n,end=ext+16*n;
    std::vector<unsigned char> b(end);
    std::memcpy(b.data(),"FLVER\0L\0\x1b\0\x02\0",12);
    auto put=[&](unsigned pos,auto value){std::memcpy(b.data()+pos,&value,sizeof(value));};
    put(12,end);put(28,n);put(32,1u);put(36,1u);
    put(sk,uint16_t(n));put(sk+2,uint16_t(n));put(sk+4,base);put(sk+8,ext);
    weights::Model m;
    m.nodes.resize(n);
    m.meshes.resize(1);
    m.meshes.front().weighted=true;
    for(unsigned i=0;i<n;++i){
        int p=i==71?11:i==104?13:i==67||i==11||i==13?8:i==68?67:-1;
        put(nodes+128*i+28,int16_t(p));
        put(base+16*i+8,i);
        put(base+16*i,int16_t(p));
        m.base.push_back(i);
        // Extended skeleton in reverse order, parent references a row.
        unsigned row=n-1-i;
        put(ext+16*row+8,i);
        put(ext+16*row,int16_t(p<0?-1:int(n-1)-p));
    }
    m.nodes[67].flags=1;put(nodes+128*67+60,1u);
    m.nodes[68].flags=1;put(nodes+128*68+60,1u);
    auto tree=links::parse(b,m);
    CHECK(tree.size()==n);
    CHECK(tree[71].ext==11 && tree[104].base==13 && tree[104].bind==13);
    CHECK(tree[68].direct==67 && tree[68].ext==67 && tree[68].bind==8);
    weights::Summary s;
    s.distinct=3;s.highest=13;s.ids0to63=0x2900;s.possible=3;s.bins.resize(n);
    for(unsigned k:{8u,11u,13u}){s.bins[k].count=85;s.bins[k].exactOrders=3;}
    auto run=[&](int node){return links::nearest(tree,m,s,node,&links::Edge::ext);};
    CHECK(run(71).slot==11 && run(104).slot==13);
    CHECK(run(68).slot==8 && run(68).hops==2 && run(8).hops==0);
    CHECK(run(3).node==-1);
    s.bins[11].exactOrders=0;
    CHECK(run(71).node==11 && run(71).slot<0);
    s.bins[11].exactOrders=3;
    std::swap(m.base[11],m.base[13]);CHECK(run(71).slot<0);
    std::swap(m.base[11],m.base[13]);
    s.bad=1;CHECK(run(104).slot<0);
    CHECK(links::parse(detail::Bytes(b).first(end-1),m).empty());
    put(ext+8,1u);CHECK(links::parse(b,m).empty());
    put(ext+8,104u);put(ext,int16_t(0));CHECK(links::parse(b,m).empty());
    put(ext,int16_t(105));CHECK(links::parse(b,m).empty());
    put(ext,int16_t(91));CHECK(links::parse(b,m).size()==n);
    put(base+16*8,int16_t(71));CHECK(links::parse(b,m).empty());
    // Synthetic counterexamples. Both reproduce the observed socket
    // parent/hit fields; only the weighted-node parent differs.
    s.bad=0;
    for(bool child:{true,false}){
        links::Tree t(n);
        t[71].ext=70;t[70].ext=69;t[69].ext=10;t[71].bind=10;
        t[104].ext=103;t[103].ext=102;t[102].ext=12;t[104].bind=12;
        t[10].ext=t[10].bind=t[12].ext=t[12].bind=9;t[9].ext=t[9].bind=8;
        t[11].ext=t[11].bind=child?10:8;t[13].ext=t[13].bind=child?12:8;
        for(int k:{71,104}){
            int w=k==71?11:13;
            auto x=links::nearest(t,m,s,k,&links::Edge::ext);
            auto y=links::nearest(t,m,s,k,&links::Edge::bind);
            CHECK(x.node==8 && x.hops==5 && y.node==8 && y.hops==3);
            auto c=links::common(t,k,w,&links::Edge::bind);
            CHECK(c.node==(child?w-1:8) && c.socket==(child?1:3) && c.weighted==1);
            auto other=links::common(t,k,24-w,&links::Edge::bind);
            CHECK(other.node==(child?9:8));
            std::printf("synthetic socket=%d bind=%d extHit=8/5 bindHit=8/3 slot=%d parent=%d common=%d/%d/%d\n",
                        k,t[k].bind,w,t[w].bind,c.node,c.socket,c.weighted);
        }
        CHECK(links::common(t,71,2,&links::Edge::bind).node==-1);
        t[11].bind=11;CHECK(links::common(t,71,11,&links::Edge::bind).node==-1);
        t[11].bind=105;CHECK(links::common(t,71,11,&links::Edge::bind).node==-1);
        t[10].bind=71;CHECK(links::common(t,71,13,&links::Edge::bind).node==-1);
    }
    std::puts("OK synthetic child/parent, reversed rows, disabled nodes, ambiguity, absent, truncation, cycle and invalid references");
}
