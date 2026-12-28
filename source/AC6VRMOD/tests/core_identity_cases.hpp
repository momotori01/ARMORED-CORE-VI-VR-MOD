#pragma once
#include "../src/core_identity.hpp"
#include <cstdio>
#include <initializer_list>

#define CORE_ID_CHECK(expr) do { if(!(expr)){ \
    std::fprintf(stderr,"%s:%d %s\n",__FILE__,__LINE__,#expr); return false; \
} } while(false)

inline bool coreIdentityCases(){
    using U=std::uint64_t;
    ac6::CoreIdentity c;
    struct Layout { unsigned model,vertices,next,indices; };
    constexpr Layout stock[]={
#define AC6_LAYOUT(id,vb,next,indices) {id,vb,next,indices},
#include "../src/stock_layouts.inc"
#undef AC6_LAYOUT
    };
    CORE_ID_CHECK(c.model()==0);
    constexpr U id=0x100000008ull;
    for(auto a:stock){
        CORE_ID_CHECK(a.model && a.vertices>=(U(a.indices)*2) && a.next>a.vertices);
        CORE_ID_CHECK((a.next-a.vertices)%44<16);
        auto first=[&](){ c.observe(id,a.vertices,44,id,0,2,0,a.indices,0); };
        auto next=[&](){ c.observe(id,a.next+256,36,id,0,2,a.next/2,120,0); };
        c.reset();
        first();first();
        CORE_ID_CHECK(!c.model());
        next();next();
        CORE_ID_CHECK(c.model()==a.model);
        c.reset();
        next();
        CORE_ID_CHECK(!c.model());
        first();
        CORE_ID_CHECK(c.model()==a.model);
        // No row from the catalog may borrow the following block of another.
        for(auto b:stock) if(a.model!=b.model){
            c.reset();
            first();
            c.observe(id,b.next+256,36,id,0,2,b.next/2,120,0);
            CORE_ID_CHECK(!c.model());
        }
    }
    // Independent replay of the garage's 1400 streams and a later subdraw.
    auto first=[&](U vb){ c.observe(vb,229792,44,vb,0,2,0,58290,0); };
    auto next=[&](U vb){ c.observe(vb,1316384,36,vb,0,2,608752,33012,0); };
    c.reset();
    first(id);next(id);
    c.observe(id,1316384,36,id,0,2,641768,14262,0);
    CORE_ID_CHECK(c.model()==1400);
    // A closer block contradicts the bounds even when submitted out of order.
    c.observe(id,1000000,36,id,0,2,480000,2400,0);
    CORE_ID_CHECK(!c.model());
    c.reset();
    first(id);next(8);
    CORE_ID_CHECK(!c.model()); // Upper bits of a resource ID matter.
    c.reset();
    first(0);next(0);
    CORE_ID_CHECK(!c.model());
    for(int second=0;second<2;++second) for(int fault=0;fault<11;++fault){
        c.reset();
        if(second) first(id); else next(id);
        U vbOffset=second?1316384:229792;
        unsigned stride=second?36:44,begin=second?608752:0,count=second?33012:58290;
        c.observe(id,fault==0?vbOffset+(U(1)<<32):fault==1?vbOffset-150000:vbOffset,
                  fault==2?32:stride,fault==3?8:id,fault==4?2:0,fault==5?4:2,
                  fault==6?begin+1:fault==7?begin+0x80000000u:begin,
                  fault==8?0:fault==9?0xffffffffu:count,fault==10?-1:0);
        CORE_ID_CHECK(!c.model());
    }
    c.reset();
    c.observe(id,229792,44,id,0,2,0,58287,0);
    next(id);
    CORE_ID_CHECK(!c.model());
    // Two possible sources, with equal or different layouts, must fail closed.
    for(U other:{id,id+1}){
        c.reset();
        first(id);next(id);
        c.observe(other,100880,44,other,0,2,0,26646,0);
        c.observe(other,723920,36,other,0,2,335520,16032,0);
        CORE_ID_CHECK(!c.model());
    }
    c.reset();
    first(id);next(id);first(8);next(8);
    CORE_ID_CHECK(!c.model());
    c.reset();
    first(id);next(id);
    for(U i=1;i<=256;++i) next(i);
    CORE_ID_CHECK(!c.model());
    c.reset();
    first(id);
    CORE_ID_CHECK(!c.model());
    next(id);
    CORE_ID_CHECK(c.model()==1400);
    return true;
}

#undef CORE_ID_CHECK
