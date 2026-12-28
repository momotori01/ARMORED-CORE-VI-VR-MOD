// CPU only. No installed callback, game, device, process or electronic input.
#include "core_draw_log.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>
namespace ervr{void Log(LogLevel,const char*,...){}}
using namespace ac6;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
namespace dp=drawprobe;
static_assert(corebones::wanted[1]==8);
struct Fixture{
    coreactors::Pass p;
    coreactors::Entry e;
    dp::Origin key{61,41,30945,1753344,2,true};
    Fixture(){
        p.model=8070;p.ticket=2;p.frame=45;p.gbuffer=true;p.world=Camera{};
        p.world->position={.1f,3,4};
        p.timing.b4End=1;p.timing.b5Begin=2;p.timing.b5End=3;
        auto result=std::make_shared<corecompare::Result>();
        result->pose.ticket=2;result->pose.world=p.world;result->tested=26;
        result->pose.matches=15;result->state="same-references";p.hypothesis=result;
        auto& joint=result->pose.slots[1];joint.index=8;joint.state="rigid";
        joint.pose.position={.75f,2.25f,-3.5f};
        e.timing=p.timing;e.ticket=p.ticket;e.world=p.world;e.main=e.valid=e.other=4;
        e.hypothesis=p.hypothesis;e.gbuffer=1;e.generation=61;e.recordedDraft=true;
        e.submission={INT64_MAX,120};
    }
};
int64_t after(int64_t t){int64_t n=0;do{n=actortiming::now();}while(n<=t);return n;}
void logic(int argc,char** argv){
    for(unsigned i=0;i<16;++i)CHECK(dp::requested(i&1,i&2,i&4,i&8)==(i==3));
    dp::Recorder<2> trace;
    CHECK(!trace.get(45));trace.begin(45);trace.begin(46);
    CHECK(trace.get(45)&&trace.get(46)&&!trace.get(44)&&!trace.get(47));
    Fixture f;
    for(int bad=0;bad<=10;++bad){
        dp::Slot slot;
        auto key=f.key;auto e=f.e;
        if(bad==1)key.generation=62;
        if(bad==2)key.ticket=10;
        if(bad==3)e.recordedDraft=false;
        if(bad==4)slot.observe(actortiming::now());
        if(bad==5)e.world->position.z+=1;
        if(bad==6)e.ambiguous=true;
        if(bad==9)key.submitted=45;
        if(bad==10)e.submission={1,120};
        CHECK(slot.publish(45,key,f.p));
        if(bad==7)CHECK(!slot.publish(45,key,f.p));
        slot.observe(after(actortiming::now()));
        if(bad==8)slot.observe(after(actortiming::now()));
        auto r=slot.finish(45,e,true);
        CHECK(r.verified()==(bad==0) && r.verified8()==(bad==0));
        CHECK(!slot.publish(45,key,f.p));
        CHECK(!slot.finish(45,e,true).verified());
        if(bad==1||bad==3||bad==5||bad==6||bad==7||bad==8||bad==10)
            CHECK(r.visit.acquired); // Later failure cannot erase a previous copy.
        if(!bad && argc==2){
            std::filesystem::path dir(argv[1]);std::filesystem::create_directories(dir);
            dp::save(dir.wstring(),r);dp::save(dir.wstring(),{});
            std::ifstream rows(dir/"draw-offer.tsv");std::string line;
            CHECK(std::getline(rows,line) && line.starts_with("coreFrame\t"));
            CHECK(std::getline(rows,line) && line.starts_with("45\t1\t1\t61\t2\t1\t3\t") &&
                  line.ends_with("\t1\t1\t1\t1\t0.1\t3\t4\t1\t0\t0\t0\t1\t0\t0\t0\t1"
                                 "\t1\t1\t1\t1\t0.75\t2.25\t-3.5\t1\t0\t0\t0\t1\t0\t0\t0\t1"));
        }
    }
    for(int i=0;i<4;++i){
        Fixture candidate;
        dp::Slot slot;
        auto result=std::make_shared<corecompare::Result>(*candidate.p.hypothesis);
        if(i==0)result->tested=25;
        if(i==1)result->state=nullptr;
        if(i==2)result->state="different-references";
        if(i==3)result->state="other-unresolved";
        candidate.e.hypothesis=candidate.p.hypothesis=result;
        CHECK(slot.publish(45,candidate.key,candidate.p));
        slot.observe(after(actortiming::now()));
        auto report=slot.finish(45,candidate.e,true);
        CHECK(report.verified()==(i==3) && report.visit.acquired==(i==3));
        CHECK(!report.draft.sameReferences && !report.verified8());
        CHECK(report.equal8==(i==3) && report.visit.acquired8==(i==3));
    }
    for(int i=0;i<8;++i){
        Fixture candidate;
        dp::Slot slot;
        auto result=std::make_shared<corecompare::Result>(*candidate.p.hypothesis);
        auto& joint=result->pose.slots[1];
        if(i==0)joint.index=4;
        if(i==1)joint.state=nullptr;
        if(i==2)joint.state="invalid";
        if(i==3)joint.pose.up={};
        if(i==4)joint.pose.forward={0,0,-1};
        if(i<5)candidate.p.hypothesis=result;
        CHECK(slot.publish(45,candidate.key,candidate.p));
        slot.observe(after(actortiming::now()));
        if(i==5)joint.pose.position.z=0;
        if(i==6)joint.index=11;
        if(i==7)result->state="other-unresolved";
        candidate.e.hypothesis=result;
        auto report=slot.finish(45,candidate.e,true);
        CHECK(report.verified() && !report.verified8() && !report.equal8);
        CHECK(report.visit.acquired8==(i>=5));
        if(i>=5)CHECK(report.visit.copy.slot8.position.z==-3.5f);
    }
    // Delayed publication, already closed, stale generation or late callback.
    dp::Slot waiting;
    CHECK(waiting.draw.claim());waiting.observe(actortiming::now());
    auto partial=waiting.finish(45,f.e,true);CHECK(!partial.verified());
    waiting.draw.commit({});CHECK(!waiting.draw.claim());
}
void concurrent(){
    constexpr int n=2048;
    auto slots=std::make_unique<dp::Slot[]>(n);
    Fixture f;
    std::atomic<bool> start{};
    auto draw=[&]{
        while(!start.load())std::this_thread::yield();
        for(int i=0;i<n;++i)slots[i].publish(45,f.key,f.p);
    };
    auto visit=[&]{
        while(!start.load())std::this_thread::yield();
        for(int i=n-1;i>=0;--i)slots[i].observe(actortiming::now());
    };
    std::thread a(draw),b(draw),c(visit),d(visit);
    start=true;a.join();b.join();c.join();d.join();
    for(int i=0;i<n;++i){
        auto r=slots[i].finish(45,f.e,true);
        CHECK(r.draws==2 && r.visits==2 && !r.verified() && !r.verified8());
        CHECK(r.visit.acquired8==r.visit.acquired);
        if(r.visit.acquired8)CHECK(dp::same(r.visit.copy.slot8,f.p.hypothesis->pose.slots[1].pose));
        if(r.visit.acquired)CHECK(r.visit.copy.ready<r.visit.stamp &&
            dp::same(r.visit.copy.world,*f.p.world));
    }
}
void cost(){
    constexpr int trials=50000;
    std::vector<int64_t> draw,visit;
    draw.reserve(trials);visit.reserve(trials);
    Fixture f;
    for(int i=0;i<trials;++i){
        dp::Slot slot;
        auto a=actortiming::now();slot.publish(45,f.key,f.p);
        auto b=actortiming::now();slot.observe(b);auto c=actortiming::now();
        draw.push_back(b-a);visit.push_back(c-b);
        auto r=slot.finish(45,f.e,true);CHECK(r.draws==1 && r.visits==1);
    }
    auto stat=[](auto& data){
        std::sort(data.begin(),data.end());
        double us=1.e6/actortiming::frequency();
        std::cout<<" median_us="<<data[data.size()/2]*us<<" p95_us="<<data[data.size()*95/100]*us;
    };
    std::cout<<"bytes="<<sizeof(dp::records)<<" iterations="<<trials<<" draw";stat(draw);
    std::cout<<" visit";stat(visit);
    // Same existing lock and lookup. Fill the table to force a worst-case linear search.
    using namespace corelog;
    ids[55]=61;weightRecords.back().generation=61;
    weightRecords.back().source.ticket=2;
    for(unsigned i=0;i<64;++i)trainingUploads.observe(i+1,8070);
    uint64_t checksum=0;
    dp::Origin origin{};
    for(bool extra:{false,true}){
        std::vector<int64_t> times;
        for(unsigned i=0;i<200;++i){
            auto begin=actortiming::now();
            for(unsigned t=0;t<256;++t){
                auto s=weightSource(55,0,extra?&origin:nullptr);
                checksum+=s.ticket+origin.generation+unsigned(origin.stock);
            }
            times.push_back(actortiming::now()-begin);
        }
        std::cout<<(extra?" lookup_plus_256":" lookup_256");stat(times);
    }
    CHECK(origin.generation==61 && origin.stock && checksum>0);
    std::cout<<'\n';
}
int main(int argc,char** argv){
    logic(argc,argv);concurrent();cost();
    std::cout<<"draw probe tests passed\n";
}
