#include "core_draw_log.hpp"
#include <cassert>
#include <sstream>
#include <iostream>
#pragma comment(lib,"d3dcompiler.lib")
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
int main(int argc,char** argv){
    using namespace partlinks;
    assert(!member(303728,44,0,82758) && !member(100880,44,26648,17847));
    assert(!member(81808,36,0,22698) && !member(81808,44,0,22697));
    assert(member(81808,44,0,22698) && member(1064192,44,457064,41583));
    auto info=std::make_shared<corevs::Info>();
    info->vs=corevs::targetVS;info->status="dxc";
    info->ps="P[ACParts]_ColorMaterial_Repair_Damage_0_Gbuf.ppo.pdb";
    assert(!known(info));info->instanceWorld=true;assert(known(info));
    info->truncated=true;assert(!known(info));info->truncated=false;
    info->skinTruncated=true;assert(!known(info));info->skinTruncated=false;
    info->ps.clear();assert(!known(info) && !known(nullptr));
    List list;
    assert(!list.next(0,1,81808));
    auto a=list.next(12,5,81808);assert(a);
    a->pose=Camera{{1,0,0},{0,1,0},{0,0,1},{4,5,6}};
    Batch batch;
    batch.add(*a,7,49,12);
    auto b=list.next(12,6,416144);
    batch.add(*b,7,9,12);
    auto text=batch.encode(3,12,false,true);
    assert(text.find("3\t12\t7\t5\t49\t81808\t0\t0\t0\t1\t4\t5\t6")!=text.npos);
    assert(text.find("3\t12\t7\t6\t9\t416144\t0\t0\t0\t0\t")!=text.npos);
    int n=0;std::istringstream lines(text);std::string line;
    while(std::getline(lines,line)){assert(std::count(line.begin(),line.end(),'\t')==21);++n;}
    assert(n==3);
    for(auto invalid:{batch.encode(3,13,false,false),batch.encode(3,12,true,false)})
        assert(invalid.find("\t4\t5\t6")==invalid.npos);
    batch.add(*a,7,49,11);assert(batch.lost && batch.used==2);
    for(int i=1;i<=40;++i){list.next(12,i,81808);batch.add(*a,7,49,12);}
    assert(batch.used==32 && batch.lost && list.used==8 && list.lost);
    list.reset();batch.reset();assert(!list.used && !batch.used && !list.lost && !batch.lost);
    assert(!list.next(13,1,81808)->pose);
    unsigned total=0,hits=0;
    if(argc==2){
        std::ifstream file(argv[1]);unsigned offset,stride,first,count,expected;
        while(file>>offset>>stride>>first>>count>>expected){
            assert(member(offset,stride,first,count)==bool(expected));hits+=expected;++total;
        }
        assert(file.eof() && hits);
    }
    std::cout<<"PASS core_part_links indexed="<<total<<" shape hits="<<hits<<"\n";
}
