// Stand-alone synthetic observations; no graphics device, API calls or game.
#include "core_draw_log.hpp"
#include <iostream>
#include <stdexcept>
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
int main(int argc,char** argv){
    using namespace b8window;
    CHECK(corelog::depthStamp()==0);
    corevisibility::enabled=true;
    actest::turn::depthFrame=101;corelog::trainingStamp=101;
    corelog::trainingQueue=reinterpret_cast<reshade::api::command_queue*>(&argc);
    receipt::probeEnabled=true;CHECK(!corelog::depthStamp());
    viewproof::enabled=true;CHECK(corelog::depthStamp()==101 && !corelog::visibilityStamp());
    corelog::trainingStamp=102;CHECK(!corelog::depthStamp());
    corelog::trainingStamp=101;actest::turn::depthFrame=0;CHECK(!corelog::depthStamp());
    corelog::trainingQueue=nullptr;receipt::probeEnabled=false;
    corevisibility::enabled=false;viewproof::enabled=false;
    corevisibility::List list{};
    list.targets={101,5,{1,1920,1080,24},{2,1920,1080,19},true};
    list.view={101,0,0,1920,1080};
    CHECK(mainPass(list,101) && !mainPass(list,102));
    list.targets.count=0;CHECK(!mainPass(list,101));
    list.targets.count=5;list.bundle=true;CHECK(!mainPass(list,101));
    list.bundle=false;list.view.x=100;CHECK(!mainPass(list,101));
    corevs::Info info;
    info.vs="P[ACParts]_ColorMaterial_Repair_Damage_Dpt_Skin@[cl].vpo.pdb";
    info.status="dxc";
    auto& b=info.buffers.emplace_back(corevs::Buffer{"cbSceneParam",8,0,2048,{}});
    b.fields.push_back({"FC_MatrixInvView",320,64,D3D_SVC_MATRIX_COLUMNS,D3D_SVT_FLOAT,4,4,0});
    CHECK(depthBlock(info));
    info.vs="P[ACParts]_ColorMaterial_Repair_Damage_DptA_Skin@[cl].vpo.pdb";
    CHECK(depthBlock(info));
    b.fields[0].elements=1;CHECK(!depthBlock(info));
    b.fields[0].elements=0; b.fields.push_back({"collision",383,16,0,0,0,0,0});
    CHECK(!depthBlock(info));
    b.fields.pop_back();info.buffers.push_back(info.buffers[0]);CHECK(!depthBlock(info));
    info.buffers.pop_back();info.truncated=true;CHECK(!depthBlock(info));
    auto live=std::make_shared<int>();
    Probe d,g;
    d.screen=g.screen=true;
    d.depth=true;d.bind=11;d.begin=12;d.end=14;
    d.slot=g.slot={live,512,4096};
    d.decode({1,0,0,3,0,1,0,4,0,0,1,5,0,0,0,0});CHECK(!d.valid);
    d.decode({1,0,0,3,0,1,0,4,0,0,1,5,0,0,0,1});CHECK(d.valid && d.pose.position.z==5);
    coreactors::Entry e;
    e.ticket=5;e.generation=4;e.submission={22,77};e.main=e.other=e.valid=4;e.gbuffer=1;
    e.world=Camera{};
    auto r=std::make_shared<corecompare::Result>();
    r->tested=true;r->pose.ticket=5;r->pose.world=e.world;r->pose.matches=15;
    e.hypothesis=r;
    auto& s=e.timing.scene;
    s.bind=17;s.begin=18;s.end=20;
    auto& a=s.audit;a.stage=sceneaudit::sampled;
    a.orientation=a.viewInverse=a.projectionInverse=1;a.pose=d.pose;
    auto& w=e.window;
    auto result=[&]{return std::string_view(w.classify(e,true));};
    w.add(g,true);CHECK(result()=="pass");
    w.add(d,false);CHECK(result()=="slice");
    CHECK(std::string_view(w.classify(e,false))=="actor");
    e.stale=true;CHECK(result()=="actor");e.stale=false;
    s.begin=14;CHECK(result()=="order");s.begin=18;
    a.orientation=2;CHECK(result()=="scene");a.orientation=1;
    a.pose.position.x=3.001f;CHECK(result()=="different");a.pose=d.pose;
    w.g.offset=768;CHECK(result()=="pose");w.g=g.slot;
    auto recycled=std::make_shared<int>();w.g.life=recycled;
    CHECK(result()=="pose");recycled.reset();CHECK(result()=="pass");
    w.g=g.slot;CHECK(result()=="slice");
    coreactors::Frame f;
    CHECK(!onlyPlayer(f));f.rows[0]=e;CHECK(onlyPlayer(f));
    f.rows[2].other=1;CHECK(!onlyPlayer(f));
    f.rows[2]={};f.rows[1].generation=3;CHECK(!onlyPlayer(f));
    f.rows[1]={};f.rejected=true;CHECK(!onlyPlayer(f));
    if(argc==2){
        std::filesystem::path dir(argv[1]);std::filesystem::create_directories(dir);
        for(unsigned i=1;i<=16;++i) save(dir.wstring(),i,e,true,i==2);
        std::ifstream rows(dir/"b8-window.tsv");std::string line;
        CHECK(std::getline(rows,line) && line.starts_with("coreFrame\t"));
        CHECK(std::getline(rows,line) && line=="1\t4\t5\t77\t11\t12\t14\t17\t18\t20\tslice");
        CHECK(std::getline(rows,line) && line=="2\t4\t5\t77\t11\t12\t14\t17\t18\t20\tsolo-slice");
    }
    w.add(d,false);CHECK(result()=="pass");
    w.depth=1;live.reset();CHECK(result()=="pass");
    std::cout<<"B8 availability synthetic checks passed\n";
}
