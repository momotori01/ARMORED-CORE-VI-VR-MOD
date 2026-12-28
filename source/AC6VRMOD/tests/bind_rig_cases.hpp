#pragma once
#include "../src/bind_rig.hpp"
#include "../src/rig_anchor.hpp"
#include <cstdio>
#include <limits>
#include <vector>

#define AC6_BIND_CHECK(cond) do { if(!(cond)){ \
    std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#cond); return false; \
} } while(false)

inline bool bindRigCases(){
    using Bytes=std::vector<unsigned char>;
    using ac6::Vec;
    auto read=[](const Bytes& f){return ac6::rig::read(f);};
    auto put=[](Bytes& data,size_t off,auto value){
        std::memcpy(data.data()+off,&value,sizeof(value));
    };
    auto close=[](Vec a,Vec b){return ac6::dot(ac6::minus(a,b),ac6::minus(a,b))<1e-9f;};
    constexpr uint32_t nodes=128+64+32,sk=nodes+6*128+48+32+32+16+32;
    constexpr uint32_t ext=sk+32,strings=ext+6*16,end=strings+6*32;
    Bytes raw(end+48);
    std::memcpy(raw.data(),"FLVER\0L\0\x1b\0\x02\0",12);
    put(raw,12,end);put(raw,16,48u);
    for(unsigned i:{20,24,32,36,80,84,88}) put(raw,i,1u);
    put(raw,28,6u);
    put(raw,sk+2,uint16_t(6));
    put(raw,sk+8,ext);
    const char16_t* names[]={u"BD_Root",u"Spine1",u"Neck",u"Head",u"L_ArmJoint",u"R_ArmJoint"};
    const Vec local[]={{0,7,0},{0,1,0},{0,1.6f,.1f},{0,1.9f,.2f},{1.7f,1,.25f},{-1.7f,1,.25f}};
    const int parents[]={-1,0,1,2,1,1};
    for(unsigned i=0;i<6;++i){
        const unsigned at=nodes+128*i,name=strings+32*i,row=ext+16*(5-i);
        put(raw,at,local[i]);put(raw,at+12,name);
        put(raw,at+28,int16_t(i>=2?-1:parents[i]));
        put(raw,at+32,Vec{1,1,1});put(raw,at+60,i>=2?1u:14u);
        put(raw,row,int16_t(parents[i]<0?-1:5-parents[i]));
        put(raw,row+8,i);
        std::memcpy(raw.data()+name,names[i],2*std::char_traits<char16_t>::length(names[i]));
    }
    auto a=read(raw);
    auto prefix=std::span<const unsigned char>(raw.data(),end);
    AC6_BIND_CHECK(!ac6::rig::read(prefix) && ac6::rig::read(prefix,true));
    AC6_BIND_CHECK(!ac6::rig::read(prefix.first(end-1),true));
    // The first streamed block may contain the complete metadata but no
    // vertex payload. Require all three stock layout dimensions.
    Bytes header(512);
    std::memcpy(header.data(),raw.data(),12);
    put(header,12,512u);put(header,16,2153728u);
    put(header,32,2u);put(header,36,2u);put(header,80,2u);
    constexpr size_t firstFace=128+48*2,firstStream=firstFace+64;
    put(header,firstFace+8,82758u);put(header,firstFace+44,1665312u);
    put(header,firstStream+8,44u);put(header,firstStream+12,30945u);
    put(header,firstStream+28,303728u);put(header,firstStream+40,36u);
    AC6_BIND_CHECK(ac6::rig::geometryNumber(header)==8070);
    for(size_t n=0;n<header.size();++n)
        AC6_BIND_CHECK(!ac6::rig::geometryNumber({header.data(),n}));
    put(header,firstFace+8,82755u);
    AC6_BIND_CHECK(!ac6::rig::geometryNumber(header));
    put(header,firstFace+8,82758u);put(header,firstStream+28,303744u);
    AC6_BIND_CHECK(!ac6::rig::geometryNumber(header));
    AC6_BIND_CHECK(a && close(a->root,{0,7,0}) && close(a->spine,{0,8,0}));
    auto narrow=ac6::rig::place(8070,*a),regular=ac6::rig::place(1400,*a);
    AC6_BIND_CHECK(narrow && regular && close(narrow->eye,{0,8.42f,-.06f}) &&
                   close(regular->eye,{0,8.29f,-.01f}));
    AC6_BIND_CHECK(close(narrow->left,a->left) && close(narrow->right,a->right) &&
                   close(narrow->neck,a->neck) && close(narrow->head,a->head));
    Bytes skinned=raw;
    constexpr uint32_t mesh=nodes+128*6;
    skinned[mesh]=1;
    put(skinned,mesh+20,3u);put(skinned,mesh+28,end);
    put(skinned,mesh+32,1u);put(skinned,mesh+36,end+12);
    put(skinned,mesh+40,1u);put(skinned,mesh+44,end+16);
    skinned.resize(end+20+48);
    put(skinned,12,end+20);
    put(skinned,end,0u);put(skinned,end+4,4u);put(skinned,end+8,1u);
    ac6::rig::Palette slots;
    AC6_BIND_CHECK(ac6::rig::read(skinned,false,&slots));
    AC6_BIND_CHECK(slots.size==3 && slots.slot[0]==0 && slots.slot[1]==2 &&
                   slots.slot[4]==1 && slots.slot[5]==2 && slots.depth[5]==1);
    auto base=skinned;
    put(base,mesh+20,0u);
    put(base,sk,uint16_t(6));put(base,sk+4,ext);
    AC6_BIND_CHECK(ac6::rig::read(base,false,&slots) && slots.fromBase &&
                   slots.size==6 && slots.slot[0]==5 && slots.slot[1]==4 && slots.slot[5]==0);
    put(base,sk+4,0xfffffffcu);
    AC6_BIND_CHECK(ac6::rig::read(base,false,&slots) && !slots.size);
    put(skinned,end+8,4u);
    AC6_BIND_CHECK(!ac6::rig::read(skinned,false,&slots) && slots.size==0);
    put(skinned,mesh+28,0xfffffffcu);
    AC6_BIND_CHECK(ac6::rig::read(skinned,false,&slots) && slots.size==0);
    AC6_BIND_CHECK(close(a->neck,{0,9.6f,-.1f}) && close(a->head,{0,9.9f,-.2f}));
    AC6_BIND_CHECK(close(a->left,{-1.7f,9,-.25f}) && close(a->right,{1.7f,9,-.25f}));
    Bytes turned=raw;
    constexpr float q=1.57079632679f;
    put(turned,nodes+128+16,Vec{q,q,q});
    put(turned,nodes+128+32,Vec{2,3,4});
    auto b=read(turned);
    AC6_BIND_CHECK(b && close(b->left,{-3,11.4f,1}) && close(b->right,{-3,4.6f,1}));

    constexpr unsigned pos=160;
    Bytes binder(pos+raw.size());
    std::memcpy(binder.data(),"BND4",4);
    put(binder,12,1u);put(binder,32,uint64_t(36));
    put(binder,72,uint64_t(raw.size()));put(binder,80,uint64_t(raw.size()));
    put(binder,88,pos);put(binder,92,200u);
    std::memcpy(binder.data()+pos,raw.data(),raw.size());
    auto c=read(binder);
    AC6_BIND_CHECK(c && close(c->head,a->head) && close(c->left,a->left));
    for(const auto* sample:{&raw,&binder})
        for(size_t n=0;n<sample->size();++n)
            AC6_BIND_CHECK(!ac6::rig::read({sample->data(),n}));
    auto rejects=[&](Bytes data,size_t off,auto value){
        put(data,off,value); return !read(data);
    };
    AC6_BIND_CHECK(rejects(binder,12,0xffffffffu) && rejects(binder,32,32u));
    AC6_BIND_CHECK(rejects(binder,72,uint64_t(1)) && rejects(binder,88,0xfffffff0u));
    AC6_BIND_CHECK(rejects(binder,92,100u) && rejects(raw,8,0x2001au));
    AC6_BIND_CHECK(rejects(raw,20,0xffffffffu) && rejects(raw,28,8193u));
    AC6_BIND_CHECK(rejects(raw,sk+2,uint16_t(5)) && rejects(raw,sk+8,0xfffffff0u));
    AC6_BIND_CHECK(rejects(raw,nodes+12,end-2) && rejects(raw,nodes+12,strings+32));
    AC6_BIND_CHECK(rejects(raw,ext+8,4u) && rejects(raw,ext+8,6u));
    AC6_BIND_CHECK(rejects(raw,ext,int16_t(0)) && rejects(raw,ext,int16_t(-2)));
    AC6_BIND_CHECK(rejects(raw,nodes+28,int16_t(1)) && rejects(raw,nodes+28,int16_t(6)));
    AC6_BIND_CHECK(rejects(raw,nodes+32,std::numeric_limits<float>::infinity()));
    AC6_BIND_CHECK(rejects(raw,nodes+128+16,std::numeric_limits<float>::quiet_NaN()));
    return true;
}
#undef AC6_BIND_CHECK
