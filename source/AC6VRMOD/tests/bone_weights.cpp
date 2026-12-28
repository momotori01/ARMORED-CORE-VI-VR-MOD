#include "bone_weights.hpp"
#include <cstdio>

namespace {
using namespace ac6::rig::weights;
using Blob=std::vector<unsigned char>;
using ac6::Vec;
constexpr unsigned nodes=128,mesh=nodes+6*128,vb=mesh+2*48+2*32;
constexpr unsigned layout=vb+2*32,sk=layout+2*16,base=sk+32;
constexpr unsigned members=base+6*16,links=members+10*20,end=links+64;
constexpr unsigned start=16,second=start+6*44,bytes=second+3*36;
template<class T> void put(Blob& b,unsigned offset,T value){
    std::memcpy(b.data()+offset,&value,sizeof(value));
}
#define CHECK(c) do{if(!(c)){std::fprintf(stderr,"bone_weights line %d: %s\n",__LINE__,#c);return false;}}while(false)
// All synthetic. First mesh uses weights and has no per-mesh list.
// Second is rigid, bound via NormalW to a mesh-local node.
Blob header(){
    Blob h(end);
    std::memcpy(h.data(),"FLVER\0L\0\x1b\0\x02\0",12);
    put(h,12,end);put(h,16,bytes);put(h,28,6u);
    for(unsigned off:{32,36,80,84}) put(h,off,2u);
    for(unsigned i=0;i<6;++i){
        auto n=nodes+128*i;
        put(h,n,Vec{float(i)*10,0,0});
        put(h,n+28,int16_t(-1));put(h,n+32,Vec{1,1,1});
        put(h,n+48,Vec{0,0,0});put(h,n+64,Vec{1,1,1});
        put(h,n+60,8u);
        put(h,base+16*i+8,i<2?1u-i:i);
    }
    put(h,nodes+128+12,links+32);
    std::memcpy(h.data()+links+32,u"Spine1",14);
    put(h,sk,uint16_t(6));put(h,sk+4,base);
    h[mesh]=1;
    put(h,mesh+48+20,1u);put(h,mesh+48+28,links+12);put(h,links+12,2u);
    for(unsigned i=0;i<2;++i){
        put(h,mesh+i*48+40,1u);put(h,mesh+i*48+44,links+4*i);put(h,links+4*i,i);
        put(h,vb+i*32+4,i);put(h,vb+i*32+8,i?36u:44u);
        put(h,vb+i*32+12,i?3u:6u);put(h,vb+i*32+28,i?second:start);
        put(h,layout+i*16,i?4u:6u);put(h,layout+i*16+12,members+(i?120u:0u));
    }
    constexpr unsigned fields[][3]={{0,2,0},{12,19,1},{16,17,2},{20,17,3},{24,3,5},{40,17,6},
                                    {0,2,0},{12,17,3},{16,3,5},{32,17,6}};
    for(unsigned i=0;i<10;++i) std::memcpy(h.data()+members+i*20+4,fields[i],12);
    return h;
}
Blob stream(){
    Blob b(bytes);
    constexpr Vec xyz[]={{0,0,0},{1,1,0},{0,1,1}};
    for(unsigned i=0;i<6;++i){
        unsigned v=start+44*i;
        auto p=xyz[i%3];
        if(i<3) p.x+=10;
        put(b,v,p);
        b[v+12]=255;
        b[v+16]=i<3?0:1;
        b[v+17]=b[v+18]=b[v+19]=255; // zero-weight sentinels
        b[v+23]=99; // NormalW must not affect this mesh
        if(i<3) put(b,second+36*i,xyz[i]);
    }
    return b;
}
bool layoutAndStats(){
    auto h=header(),b=stream();
    auto m=describe(h);
    CHECK(m && m->nodes.size()==6 && m->meshes.size()==2 && m->nodes[1].joint==2);
    CHECK(m->meshes[0].weighted && m->meshes[0].local.empty() &&
          m->meshes[0].stride==44 && m->meshes[0].index.offset==16);
    auto a=measure(*m,0,b);
    CHECK(a && a->distinct==2 && a->highest==1 && !a->bad && !a->zero);
    CHECK(a->ids0to63==3 && std::string_view(a->below64())=="yes");
    CHECK(a->positiveMask(m->meshes[0])==3);
    CHECK(a->order==Order::Base && a->possible==1 && a->exact==1);
    CHECK(a->bins[0].count==3 && a->bins[1].mass==3 && a->bins[0].positions.lo.x==10);
    CHECK(a->bins[0].local[0].lo.x==0 && a->bins[0].local[0].hi.x==1);
    CHECK(!m->meshes[1].weighted && m->meshes[1].normal.offset==12);
    auto rigid=measure(*m,1,b);
    CHECK(rigid && rigid->order==Order::Mesh && rigid->distinct==1 &&
          node(*m,m->meshes[1],Order::Mesh,0)==2);
    CHECK(!rigid->positiveMask(m->meshes[1]));
    b[start+12]=127;b[start+13]=128;b[start+17]=1;
    auto blend=measure(*m,0,b);
    CHECK(blend && blend->bins[1].count==4 && !blend->bad &&
          std::abs(blend->bins[1].mass-3.-128./255.)<1.e-6);
    b[start+12]=b[start+13]=0;
    auto zero=measure(*m,0,b);
    CHECK(zero && zero->zero==1 && zero->order==Order::Unknown);
    CHECK(std::string_view(zero->below64())=="unknown");
    CHECK(!zero->positiveMask(m->meshes[0]));
    b[start+12]=255;b[start+16]=254;
    auto bad=measure(*m,0,b);
    CHECK(bad && bad->highest==254 && bad->bad && bad->order==Order::Unknown);
    CHECK(std::string_view(bad->below64())=="no");
    CHECK(!bad->positiveMask(m->meshes[0]));
    return true;
}
bool transferRange(){
    auto m=describe(header());
    CHECK(m);
    auto b=stream();
    CHECK(payload(*m,b).size()==bytes);
    b.resize(768,255);
    for(size_t n=0;n<=b.size();++n){
        auto data=payload(*m,Bytes(b).first(n));
        CHECK(data.size()==((n==bytes || n==512)?bytes:0));
    }
    CHECK(!measure(*m,0,b)); // measure itself still requires an exact length
    auto padded=payload(*m,Bytes(b).first(512));
    auto a=measure(*m,0,padded);
    CHECK(a && a->order==Order::Base && a->ids0to63==3);
    ++m->bytes; // no stream at the declared end
    CHECK(payload(*m,Bytes(b).first(512)).empty());
    --m->bytes;
    m->meshes.back().issue="stride";
    CHECK(payload(*m,Bytes(b).first(512)).empty());
    m->nodes.resize(65);
    b[start+16]=63;
    a=measure(*m,0,padded);
    CHECK(a && a->ids0to63==((uint64_t{1}<<63)|3) && std::string_view(a->below64())=="yes");
    CHECK(a->positiveMask(m->meshes[0])==a->ids0to63);
    b[start+16]=64;
    a=measure(*m,0,padded);
    CHECK(a && a->ids0to63==3 && a->highest==64 && std::string_view(a->below64())=="no");
    CHECK(!a->positiveMask(m->meshes[0]));
    return true;
}
bool consensus(){
    auto m=describe(header());
    CHECK(m);
    const auto& first=m->meshes[0];
    auto b=stream();
    m->bones=m->base;
    auto a=measure(*m,0,b);
    CHECK(a && a->order==Order::Unknown && a->possible==5 && a->exact==5);
    CHECK(identify(*m,first,*a,0).verified==1 && identify(*m,first,*a,1).verified==0);
    CHECK(identify(*m,first,*a,2).agreed<0 && identify(*m,first,*a,99).agreed<0);
    // Identical transforms and boxes are insufficient when node IDs differ.
    m->nodes[2]=m->nodes[1];m->nodes[2].joint=0;
    m->bones[0]=2;
    a=measure(*m,0,b);
    CHECK(a && a->exact==5 && identify(*m,first,*a,0).agreed<0);
    CHECK(identify(*m,first,*a,1).verified==0);
    m->bones=m->base;
    m->nodes[1].box.hi.x=2;
    a=measure(*m,0,b);
    CHECK(a && !a->exact && identify(*m,first,*a,0).agreed==1);
    CHECK(identify(*m,first,*a,0).verified<0 && identify(*m,first,*a,1).verified==0);
    // Base and raw index order now agree, as can occur with complete base tables.
    std::swap(m->nodes[0],m->nodes[1]);m->nodes[0].box.hi.x=1;
    m->base={0,1};m->bones.clear();
    a=measure(*m,0,b);
    CHECK(a && a->exact==3 && a->possible==3 && identify(*m,first,*a,0).verified==0);
    m->bones={2,1};m->nodes[2].box={};
    a=measure(*m,0,b);
    CHECK(a && a->possible==7 && a->exact==3 && identify(*m,first,*a,0).agreed<0);
    CHECK(identify(*m,first,*a,1).verified==1);
    b[start+12]=0;
    a=measure(*m,0,b);
    CHECK(a && a->zero && identify(*m,first,*a,1).agreed<0);
    return true;
}
bool alternatives(){
    auto h=header(),b=stream();
    auto fixture=describe(h);
    CHECK(fixture);
    auto& m=*fixture;
    auto check=[&](Order expected){
        auto a=measure(m,0,b);
        return a && a->order==expected;
    };
    m.bones=m.base;
    CHECK(check(Order::Unknown)); // duplicate candidate orders
    m.base={0,1};
    CHECK(check(Order::Bone));
    m.nodes[0].box.hi.x=2;
    CHECK(check(Order::Unknown)); // subset only
    m.nodes[0].box.hi.x=1;
    m.nodes[0].inverse.valid=false;
    CHECK(check(Order::Unknown));
    std::swap(m.nodes[0],m.nodes[1]);
    m.nodes[1].inverse.valid=true;
    m.base={1,0};
    CHECK(check(Order::Node));
    m.nodes[0].box={};
    CHECK(check(Order::Unknown));
    // Actual inverse, not translation-only: Z rotation and nonuniform scale.
    put(h,nodes+16,Vec{0,0,1.570796327f});
    put(h,nodes+32,Vec{2,3,4});
    auto inv=inverseBind(h,nodes,6,0);
    auto q=inv.local({-3,2,4});
    CHECK(inv.valid && std::abs(q.x-1)<.00001f && std::abs(q.y-1)<.00001f && q.z==1);
    put(h,nodes+28,int16_t(0));
    CHECK(!inverseBind(h,nodes,6,0).valid);
    return true;
}
bool malformed(){
    auto h=header(),b=stream();
    for(size_t i=0;i<h.size();++i) CHECK(!describe(Bytes(h).first(i)));
    const auto model=describe(h);
    CHECK(model);
    for(size_t i=0;i<b.size();++i) CHECK(!measure(*model,0,Bytes(b).first(i)));
    CHECK(!measure(*model,2,b));
    for(unsigned off:{12u,16u,20u,24u,28u,32u,36u,80u,84u,88u,sk+4,mesh+20,mesh+40,
                      mesh+44,links,vb+4,vb+8,vb+12,vb+28,mesh+48+28}){
        auto bad=h;
        put(bad,off,~0u);
        CHECK(!describe(bad));
    }
    for(unsigned off:{layout,layout+12,members+24,members+28,members+36}){
        auto bad=h;
        put(bad,off,~0u);
        auto m=describe(bad);
        CHECK(m && m->meshes[0].issue && !measure(*m,0,b) && measure(*m,1,b));
    }
    put(b,start,0x7fc00000u);
    CHECK(!measure(*model,0,b));
    return true;
}
bool formats(){
    Blob b(16);
    b[0]=127;b[3]=42;
    CHECK(normalW(b,{18,0})==127 && normalW(b,{17,0})==42);
    CHECK(weight(b,{16,0},0)==1);
    put(b,6,int16_t(301));
    CHECK(normalW(b,{24,0})==301 && normalW(b,{26,0})==301);
    put(b,0,uint16_t(0x7fff));
    CHECK(weight(b,{26,0},0)==1 && weight(b,{22,0},0)==1);
    put(b,12,4.5f);
    CHECK(normalW(b,{3,0})<0);
    return true;
}
}
int main(){
    if(!layoutAndStats() || !transferRange() || !consensus() || !alternatives() || !malformed() || !formats()) return 1;
    std::puts("PASS bone weights: layouts, padding, 64-index range, bounds, node consensus, ambiguity, malformed input");
    return 0;
}
