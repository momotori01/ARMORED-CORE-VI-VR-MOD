#include "core_draw_log.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
#pragma comment(lib,"d3dcompiler.lib")
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
using namespace ac6::corevisibility;
int main(int argc,char** argv){
    assert(std::string_view(tag("P[ACParts]_ColorMaterial_Repair_Damage_DptA_Skin@[cl].vpo.pdb"))=="DptA");
    assert(std::string_view(tag("P[ACParts]_ColorMaterial_Repair_Damage_0_DptA.ppo.pdb"))=="DptA");
    assert(std::string_view(tag("P[ACParts]_Damage_DptAux_Skin@[cl].vpo.pdb"))=="ACParts");
    assert(std::string_view(tag("P[Other]_Damage_DptA_Skin@[cl].vpo.pdb"))=="other");
    assert(std::string_view(tag("P[ACParts][AMSN]_Emissive_Glow_Dpt_Skin@[cl].vpo.pdb"))=="Dpt");
    assert(shape(303728,44,0,82758).model==8070);
    assert(!shape(303728,44,0,82757).model && !shape(303728,36,0,82758).model);
    assert(shape(1669632,36,834704,60).part==2);
    assert(shape(1688256,36,835144,6576).part==3);
    assert(shape(723920,36,359344,2616).model==1010);
    assert(shape(990288,36,495136,6).model==1010);
    assert(!shape(990288,36,495136,7).model);
    SetEnvironmentVariableW(L"AC6VR_TEST_CORE_PASSES",nullptr);
    assert(!requested());
    SetEnvironmentVariableW(L"AC6VR_TEST_CORE_PASSES",L"1");
    SetEnvironmentVariableW(L"AC6VR_AC_TEST",L"1");
    SetEnvironmentVariableW(L"AC6VR_AC_TEST_OPERATION",L"0");
    assert(!requested());
    SetEnvironmentVariableW(L"AC6VR_AC_TEST_OPERATION",L"1");assert(requested());
    SetEnvironmentVariableW(L"AC6VR_AC_TEST",L"0");assert(!requested());
    List st;
    api::viewport vp{0,0,1920,1080};
    assert(!viewport(8,1,1,&vp).stamp && !viewport(8,0,2,&vp).stamp);
    st.view=viewport(8,0,1,&vp);
    vp.width=NAN;assert(!viewport(8,0,1,&vp).stamp);
    st.targets={8,5,{919191,1920,1080,24},{838383,1920,1080,40},true};
    auto info=std::make_shared<corevs::Info>();info->vs="P[ACParts]_Damage_Gbuf_Skin@[cl].vpo.pdb";
    info->ps="P[ACParts]_Damage_0_Gbuf.ppo.pdb";info->status="dxc";
    const auto h=shape(303728,44,0,82758);
    {
        using exterior::Pass;
        auto pass=[&](exterior::Binding seat,exterior::Binding mesh,uint64_t at,unsigned stride,unsigned first,unsigned count){
            return exterior::select(seat,mesh,st,info,at,stride,first,count);
        };
        st.targets.depth.fmt=19;
        unsigned stocks=0,streams=0;
#define AC6_STREAM(id,bytes,vb,stride,first,n) { \
        exterior::Binding s{8,id,61,700,bytes}; \
        assert(pass(s,s,vb,stride,first,n)==Pass::surface); \
        assert(pass(s,s,vb,stride,first,n-3)==Pass::keep); \
        assert(pass(s,s,vb+1,stride,first,n)==Pass::keep); \
        assert(pass(s,s,vb,stride,first+1,n)==Pass::keep); \
        auto enemy=s; ++enemy.generation; assert(pass(s,enemy,vb,stride,first,n)==Pass::keep); \
        ++streams; if(!first) ++stocks; }
#include "stock_core_streams.inc"
#undef AC6_STREAM
        assert(stocks==17 && streams==69);
        exterior::Binding s{8,8070,61,700,1753344};
        auto main=[&](exterior::Binding m){return pass(s,m,303728,44,0,82758);};
        for(unsigned i=0;i<5;++i){
            auto m=s;
            switch(i){case 0:++m.ticket;break;case 1:++m.frame;break;case 2:m.model=1010;break;
                      case 3:m.generation=0;break;default:m.bytes=0;}
            assert(main(m)==Pass::keep);
        }
        assert(pass(s,s,1665808,36,832656,240)==Pass::surface);
        assert(pass(s,s,1669632,36,834704,60)==Pass::surface);
        assert(pass(s,s,1688256,36,835144,6576)==Pass::surface);
        assert(pass(s,s,152128,44,0,234)==Pass::keep);
        info->vs="P[ACParts]_Dpt_Skin";info->ps="?";
        assert(main(s)==Pass::depth);
        st.targets.count=0;assert(main(s)==Pass::keep);
        st.targets.count=1;st.targets.color.fmt=34;
        info->vs=info->ps="P[ACParts]_Velo_Skin";assert(main(s)==Pass::velocity);
        st.view.x=1;assert(main(s)==Pass::keep);st.view.x=0;
        st.bundle=true;assert(main(s)==Pass::keep);st.bundle=false;
        st.targets.count=5;st.targets.color.fmt=24;st.targets.depth.fmt=40;
        info->vs="P[ACParts]_Damage_Gbuf_Skin@[cl].vpo.pdb";
        info->ps="P[ACParts]_Damage_0_Gbuf.ppo.pdb";
        assert(main(s)==Pass::keep);
    }
    st.capture(8,17,h,2,info);
    st.capture(9,19,h,2,nullptr);
    auto& a=st.events->rows[0];auto& b=st.events->rows[1];
    assert(!a.partial && a.targets.known && !b.targets.known && !b.view.stamp && b.partial);
    Batch t;
    t.add(a,4,61,8070,2);t.add(a,5,61,8070,3);t.add(a,6,61,1010,2);
    assert(t.rows[0].linked && !t.rows[1].linked && !t.rows[2].linked);
    auto text=t.encode(2,8,false,true);
    assert(text.find("919191")==text.npos && text.find("838383")==text.npos);
    assert(text.find("2\t8\t4\t17\t61\t8070\t0\t0\t1\t0\tGbuf\tGbuf\t0\t1\t5")!=text.npos);
    assert(t.encode(2,8,true,false).find("0\t0\t1\t0\tGbuf")==text.npos);
    assert(t.encode(2,9,false,false).find("0\t0\t1\t0\tGbuf")==text.npos);
    std::istringstream lines(text);std::string s;int n=0;
    while(std::getline(lines,s)){assert(std::count(s.begin(),s.end(),'\t')==29);if(n++) assert(s.ends_with("\t0"));}
    assert(n==4);
    info->truncated=true;st.capture(8,20,h,2,info);assert(st.events->rows[2].partial);
    for(unsigned i=0;i<100;i++){t.add(a,1,61,8070,2);st.capture(8,i+1,h,2,info);}
    assert(t.lost && t.used==96 && st.events->lost && st.events->used==32);
    t.reset();st.reset();assert(!t.used && !t.lost && !st.view.stamp && !st.targets.known && !st.events->used && !st.events->lost);
    unsigned rows=0;
    if(argc==2){
        std::ifstream input(argv[1]);unsigned offset,stride,first,count,model,part;
        while(input>>offset>>stride>>first>>count>>model>>part){
            auto r=shape(offset,stride,first,count);
            assert(r.model==model && (!model || r.part==part));++rows;
        }
        assert(rows>0 && input.eof());
    }
    std::cout<<"PASS core visibility, replayed "<<rows<<" measured indexed draws\n";
}
