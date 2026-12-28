// Synthetic callback timing. No graphics device or game process.
#include "core_draw_log.hpp"
#include <iostream>
#include <stdexcept>
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
int main(int argc,char** argv){
    corevs::Info info;
    info.vs="P[ACParts]_ColorMaterial_Repair_Damage_DptA_Skin@[cl].vpo.pdb";
    info.ps="P[ACParts]_ColorMaterial_Repair_Damage_0_DptA.ppo.pdb";
    info.status="dxc";CHECK(depthclock::material(&info));
    info.skinTruncated=true;CHECK(!depthclock::material(&info));info.skinTruncated=false;
    info.ps="?";CHECK(!depthclock::material(&info));
    CHECK(!depthclock::material(nullptr));
    coreactors::Entry e;
    e.ticket=2;e.generation=61;e.submission={250,12};e.main=e.other=e.valid=4;e.gbuffer=1;
    e.world=Camera{};
    auto r=std::make_shared<corecompare::Result>();
    r->tested=true;r->pose.ticket=2;r->pose.world=e.world;r->pose.matches=15;
    e.hypothesis=r;e.timing.b4Begin=200;e.timing.b4End=201;
    actortiming::Reads depth{};
    depth.b4Bind=31;depth.b4Begin=32;depth.b4End=34;
    CHECK(!e.depth.valid(e,true));
    e.depth.observe(depth,{70,10});
    CHECK(e.depth.valid(e,true) && !e.depth.valid(e,false));
    e.stale=true;CHECK(!e.depth.valid(e,true));e.stale=false;
    e.depth.submit.serial=12;CHECK(!e.depth.valid(e,true));e.depth.submit.serial=10;
    e.depth.end=71;CHECK(!e.depth.valid(e,true));e.depth.end=34;
    e.ambiguous=true;CHECK(!e.depth.valid(e,true));e.ambiguous=false;
    e.valid=3;CHECK(!e.depth.valid(e,true));e.valid=4;
    if(argc==2){
        std::filesystem::path dir(argv[1]);std::filesystem::create_directories(dir);
        depthclock::save(dir.wstring(),9146,e,true,true);
        depthclock::save(dir.wstring(),9147,e,true,false);
        depthclock::save(dir.wstring(),9148,coreactors::Entry{},false,false);
        std::ifstream file(dir/"depth-b4.tsv");std::string line;
        CHECK(std::getline(file,line) && line.starts_with("coreFrame\t"));
        CHECK(std::getline(file,line) && line=="9146\t61\t2\t1\t1\t31\t32\t34\t70\t10\t12\t1");
        CHECK(std::getline(file,line) && line=="9147\t61\t2\t0\t1\t31\t32\t34\t70\t10\t12\t1");
    }
    e.depth.observe(depth,{79,11});CHECK(!e.depth.valid(e,true));
    std::cout<<"DptA clock checks passed\n";
}
