// Synthetic AC TEST draws, QPC ordering and joins. No live resources.
#include "core_draw_log.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

static void checkClock(){
    namespace at=actortiming;
    CHECK(!at::binding().qpc && at::frequency()>0);
    at::armedFrame=42;
    auto stamp=at::binding();
    CHECK(stamp.qpc>0 && stamp.qpc<=at::now() && stamp.frame==42);
    at::armedFrame=0;
    coreprobe::Snapshot s{};
    s.active=3;
    std::array<at::Bind,coreprobe::roots> binds{};
    binds[11]=stamp;
    s.slots[0].reg=4;s.slots[1].reg=5;
    for(unsigned i:{0,1}){s.slots[i].space=0;s.slots[i].root=11;s.slots[i].table=true;}
    CHECK(!at::bound(s,binds,42,4)); // Cleared root, stale clock.
    s.bound=1ull<<11;
    CHECK(at::bound(s,binds,42,4)==stamp.qpc && at::bound(s,binds,42,5)==stamp.qpc);
    CHECK(!at::bound(s,binds,43,4));
    s.slots[1].reg=4;
    CHECK(!at::bound(s,binds,42,4));
    s.slots[1].space=1;
    CHECK(at::bound(s,binds,42,4)==stamp.qpc);
    s.incomplete=true;
    CHECK(!at::bound(s,binds,42,4));
    at::Row row{1,42,8070,"full",61,62,true,{10,10,10,10,10,10},{10,3},true};
    CHECK(row.valid()); // Ties below QPC resolution.
    for(auto field:{&at::Reads::b4Bind,&at::Reads::b4Begin,&at::Reads::b4End,
                    &at::Reads::b5Bind,&at::Reads::b5Begin,&at::Reads::b5End}){
        auto missing=row;
        missing.reads.*field=0;
        CHECK(!missing.valid());
    }
    row.reads.b4End=11;
    CHECK(!row.valid());
    row.reads.b4End=10;row.submit.qpc=9;
    CHECK(!row.valid());
    row.submit.qpc=10;row.candidate=false;
    CHECK(!row.valid());
}
static viewproof::Draw sceneSample(){
    using namespace coreworld;
    Matrix p{2,0,0,0, 0,3,0,0, 0,0,0,1, 0,0,1,0};
    Matrix ip{.5f,0,0,0, 0,1.f/3,0,0, 0,0,0,1, 0,0,1,0};
    Matrix iv{1,0,0,5, 0,1,0,7, 0,0,1,15, 0,0,0,1};
    SceneMatrices m{p,iv,p};
    sceneaudit::Prefix prefix{{1,0,0,-5, 0,1,0,-7, 0,0,1,-15},ip,ip};
    viewproof::Draw d{100,121,122};
    d.audit.extended=2;
    sceneaudit::inspect(d.audit,m,diagnoseScene(m),&prefix);
    CHECK(actorscene::complete(d.audit));
    return d;
}
static void checkScene(){
    actortiming::Row p{1,42,8070,"full",61,62,true,{100,110,120,105,130,140},{150,3},true};
    p.reads.scene=sceneSample();
    auto t=p;t.model=1010;t.lod="medium";t.generation=83;t.ticket=84;t.submit={151,4};
    auto match=actorscene::compare(p,t);
    CHECK(match.mask==63 && match.sameBytes && std::string_view(match.status)=="same");
    auto reject=[&](const auto& bad){CHECK(!actorscene::compare(p,bad).mask);};
    auto b=t;b.frame++;reject(b);
    b=t;b.sample++;reject(b);
    b=t;b.paired=false;reject(b);
    b=t;b.ticket=p.ticket;reject(b);
    b=t;b.generation=p.generation;reject(b);
    b=t;b.reads.scene.bind=0;reject(b);
    b=t;b.reads.scene.begin=119;reject(b);
    b=t;b.reads.scene.end=152;reject(b);
    b=t;b.reads.scene.audit.orientation=0;reject(b);
    b=t;b.reads.scene.audit.extended=1;reject(b);
    b=t;b.reads.scene.audit.constants.viewProjection[1]=-.125f;
    match=actorscene::compare(p,b);
    CHECK(match.mask==47 && !match.sameBytes && std::string_view(match.status)=="different");
    b=t;b.reads.scene.audit.constants.projection[1]=-0.f;
    match=actorscene::compare(p,b);
    CHECK(match.mask==63 && !match.sameBytes);
}
static corelog::Draw makeDraw(unsigned index,bool secondary,unsigned frame){
    const auto& level=coreactors::levels[index];
    unsigned id=index?83:61;
    corelog::Draw d{};
    d.vb[0]={id,secondary?level.otherOffset:level.mainOffset,secondary?36u:44u};
    d.ib={id,0,2};d.instances=1;
    d.first=secondary?level.otherFirst:level.first;
    d.count=secondary?level.otherCount:level.count;
    d.actor=std::make_shared<coreactors::Pass>();
    auto& p=*d.actor;
    p.frame=frame;p.model=level.model;p.ticket=id+1;
    if(!secondary){
        p.gbuffer=true;p.world.emplace();p.world->position={float(id),1,1};
        p.timing={100,110,120,105,130,140};
        p.timing.scene=sceneSample();
        auto r=std::make_shared<corecompare::Result>();
        r->tested=4;r->state="other-unresolved";
        r->pose.ticket=p.ticket;r->pose.matches=index?8:15;r->pose.world=p.world;
        for(auto& slot:r->pose.slots){slot.state="rigid";slot.pose=*p.world;}
        p.hypothesis=r;
    }
    return d;
}
int main(int argc,char** argv){
    try{
        CHECK(argc==2);
        checkClock();
        checkScene();
        auto dir=std::filesystem::path(argv[1]);
        CHECK(std::filesystem::create_directories(dir));
        actorscene::save<actortiming::Row>(dir.wstring(),nullptr,0);
        CHECK(!std::filesystem::exists(dir/"actor-b8.tsv"));
        viewproof::enabled=true;
        using namespace corelog;
        auto q=reinterpret_cast<api::command_queue*>(uintptr_t(1));
        actorFolder=dir.wstring();
        ids[61]=61;ids[83]=83;
        weightRecords[0]={61,{8070,62,{}},1753344,30945,2};
        weightRecords[1]={83,{1010,84,{}},990464,12958,3};
        trainingUploads.observe(61,8070);trainingUploads.observe(83,1010);
        trainingPose(q,41,true);
        for(unsigned n:{42,43,44,45}){
            State main,other;
            main.poseStamp=other.poseStamp=n;
            for(unsigned i:{0,2}){
                auto d=makeDraw(i,false,n);
                if(n==43 && i) d.actor->hypothesis.reset();
                if(n==44) ++d.actor->ticket;
                if(n==45) main.draws.push_back(d);
                main.draws.push_back(d);
                other.draws.push_back(makeDraw(i,true,n));
            }
            trainingDraws(&main,{150,n+1});
            trainingDraws(&other,{999,999}); // Must not replace the actual G-buffer timestamp.
            trainingPose(q,n,true);
        }
        trainingPose(q,46,false);
        CHECK(!actortiming::binding().qpc);
        std::ifstream file(dir/"core-actor-timing.tsv"),branches(dir/"core-actors-b5.tsv");
        std::string line,branch;
        CHECK(std::getline(file,line) && std::count(line.begin(),line.end(),'\t')==17 &&
              line.ends_with("submitQpc\tsubmission\tb5Candidate\tvalid"));
        CHECK(std::getline(branches,branch) && std::count(branch.begin(),branch.end(),'\t')==36);
        for(unsigned n:{42,43}) for(unsigned i:{0,2}){
            auto key=std::to_string(n-41)+"\t"+std::to_string(n)+
                    (i?"\t1010\tmedium\t83\t84\t1\t":"\t8070\tfull\t61\t62\t1\t");
            auto expected=key+std::to_string(actortiming::frequency())+
                "\t100\t110\t120\t105\t130\t140\t150\t"+std::to_string(n+1)+
                (n==43 && i?"\t0\t0":"\t1\t1");
            CHECK(std::getline(file,line) && line==expected);
            for(unsigned slot=0;slot<(i?1u:4u);++slot)
                CHECK(std::getline(branches,branch) && branch.starts_with(key) &&
                      std::count(branch.begin(),branch.end(),'\t')==36);
        }
        CHECK(!std::getline(file,line) && !std::getline(branches,branch));
        std::ifstream pairs(dir/"actor-b8.tsv");
        CHECK(std::getline(pairs,line) && std::count(line.begin(),line.end(),'\t')==21);
        CHECK(std::getline(pairs,line) && line.starts_with("1\t42\tmedium\t61\t62\t43\t") &&
              line.ends_with("\t63\t1\tsame"));
        CHECK(std::getline(pairs,line) && line.ends_with("\t0\t0\tactor"));
        CHECK(!std::getline(pairs,line));
        std::cout<<"AC TEST recorder: six B8 matrices, separate submissions and missing evidence OK\n";
        std::cout<<"AC TEST actor QPC bind/read/submit, 37-column b5 join and stale rejection OK\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
