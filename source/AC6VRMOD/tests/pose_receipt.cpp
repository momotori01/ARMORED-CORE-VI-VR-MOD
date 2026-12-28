// Synthetic submit and Present events only. No graphics device or game.
#include "core_draw_log.hpp"
#include <iostream>
#include <thread>
#include <stdexcept>
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
using namespace ac6::corelog;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
namespace {
int token{};
auto q=reinterpret_cast<api::command_queue*>(&token);
unsigned serial{};
void send(unsigned frame,unsigned level,bool skin=true){
    State state;state.poseStamp=frame;
    auto& l=coreactors::levels[level];
    unsigned id=level?83:61;
    for(bool other:{false,true}){
        Draw d{};
        d.vb[0]={id,other?l.otherOffset:l.mainOffset,other?36u:44u};
        d.ib={id,0,2};d.instances=1;
        d.first=other?l.otherFirst:l.first;d.count=other?l.otherCount:l.count;
        auto p=std::make_shared<coreactors::Pass>();
        p->model=l.model;p->frame=frame;p->ticket=id+1;
        if(!other){
            p->world.emplace();p->world->position={float(id),2,3};
            p->gbuffer=skin;
            auto proof=std::make_shared<corecompare::Result>();
            proof->tested=2;proof->state="same-references";
            proof->pose.ticket=p->ticket;proof->pose.world=p->world;
            proof->pose.matches=level?8:15;
            p->hypothesis=proof;
            d.probe.world=p->world;d.probe.skinPass=skin;
        }
        d.actor=p;
        state.draws.push_back(d);
    }
    reserved+=state.draws.capacity();
    trainingDraws(&state,{actortiming::now(),++serial});
}
void test(const std::wstring& dir){
    rig::Joints bind{{0,6,0},{0,6.2f,0},{0,8,.1f},{0,8.2f,.1f},
                     {-1.5f,7.9f,.2f},{1.5f,7.9f,.2f}};
    rig::seen[0]={8070,bind,true,{}};rig::used=1;
    ids[61]=61;ids[83]=83;
    weightRecords[0]={61,{8070,62,{}},1753344,30945,2};
    weightRecords[1]={83,{1010,84,{}},990464,12958,3};
    trainingUploads.observe(61,8070);trainingUploads.observe(83,1010);
    CHECK(!receiptEnabled);
    CHECK(!trainingPose(q,41,true));
    send(42,0);send(42,2);
    CHECK(!receiptSample.seatReady && !receiptSample.attempts);
    CHECK(trainingPose(q,42,true));
    actorFolder=dir;
    receiptEnabled=true;
    send(43,0);
    CHECK(receiptSample.seatReady && !receiptSample.pairReady);
    send(43,2);
    const auto a=receiptSample;
    CHECK(a.pairReady>=a.seatReady && a.seatReady>=a.begin && a.seatSerial<a.pairSerial);
    CHECK(a.pair.player.ticket==62 && a.pair.trainer.ticket==84);
    receipt::Probe probe;
    auto root=a;root.stock=true;root.rootReady=root.seatReady+1;
    root.pair={};root.pairReady=0;
    probe.publishRoot(root,a.pair.player);
    probe.observe(43,root.rootReady);
    CHECK(!probe.consume(43).root.ready); // QPC tie
    probe.publishRoot(root,a.pair.player);
    probe.observe(43,root.rootReady+1);
    const auto one=probe.consume(43);
    CHECK(one.root.ready==root.rootReady && one.root.key==a.pair.player &&
          !one.read.pairReady && receipt::identical(one.root.seat,root.seat));
    probe.publishRoot(root,a.pair.trainer);
    probe.observe(43,root.rootReady+1);
    CHECK(!probe.consume(43).root.ready);
    probe.publishRoot(root,a.pair.player);probe.observe(44,root.rootReady+1);
    CHECK(!probe.consume(44).root.ready); // No cross-frame copy
    coreactors::Frame frame{};
    auto& e=frame.rows[0];
    e.world.emplace();e.main=e.other=e.valid=e.gbuffer=1;e.generation=61;e.ticket=3;
    auto proof=std::make_shared<corecompare::Result>();
    proof->tested=26;proof->pose.matches=15;proof->pose.ticket=3;proof->pose.world=e.world;
    proof->state="other-unresolved";e.hypothesis=proof;e.submission={1,22};
    CHECK(receipt::rootKey(frame).serial==22);
    proof->state="different-references";CHECK(!receipt::rootKey(frame).serial);
    proof->state="same-references";e.stale=true;CHECK(!receipt::rootKey(frame).serial);
    e.stale=false;e.other=2;CHECK(!receipt::rootKey(frame).serial);
    e.main=e.valid=2;CHECK(receipt::rootKey(frame).sameRefs);
    e.gbuffer=2;CHECK(!receipt::rootKey(frame).serial);
    probe.publish(a);
    probe.observe(43,a.pairReady); // Equal QPC is not earlier.
    CHECK(!probe.consume(43).read.pairReady);
    probe.publish(a);
    probe.observe(44,a.pairReady+1);
    CHECK(!probe.consume(44).read.pairReady); // No stale fallback.
    auto b=a;b.stock=true;b.mountReady=b.pairReady+5;
    Camera measured=trainingview::mountTarget();
    probe.publish(b,&measured);
    probe.observe(43,b.mountReady);
    auto tie=probe.consume(43);
    CHECK(tie.read.pairReady && !tie.read.mountReady);
    probe.publish(b,&measured);
    probe.observe(43,b.mountReady+1);
    auto both=probe.consume(43);
    CHECK(both.visits==1 && both.read.mountReady==b.mountReady &&
          coreskin::same(both.read.upper,measured) && receipt::identical(both.read.seat,a.seat));
    CHECK(!probe.consume(43).visits);
    probe.publish(a);
    probe.observe(43,a.pairReady+1);probe.observe(43,a.pairReady+2);
    CHECK(probe.consume(43).visits==2);
    receipt::probe.observe(43,a.pairReady+1);
    auto actual=trainingPose(q,43,true);
    CHECK(a.matches(61,actual) && !a.matches(62,actual) && !receiptSample.seatReady);
    actual->eye.x+=.01f;
    CHECK(!a.matches(61,actual));
    send(44,2);send(44,0);CHECK(receiptSample.pairReady);
    send(44,0); // A later duplicate invalidates the original candidate.
    CHECK(!trainingPose(q,44,true));
    weightRecords[1].source.ticket++;
    send(45,0);send(45,2);
    CHECK(receiptSample.seatReady && !receiptSample.pairReady);
    CHECK(trainingPose(q,45,true)); // Diagnostic rejection never affects the original.
    weightRecords[1].source.ticket--;
    std::atomic<bool> locked{},stop{};
    std::thread worker([&]{
        std::lock_guard hold(rig::guard);
        locked=true;
        while(!stop)std::this_thread::yield();
    });
    while(!locked)std::this_thread::yield();
    send(46,0);
    stop=true;worker.join();
    CHECK(!receiptSample.seatReady && receiptSample.busy==1);
    send(46,2);CHECK(receiptSample.pairReady);
    CHECK(trainingPose(q,46,true));
    send(47,0);send(47,2);
    CHECK(receiptSample.pairReady);
    releaseQueue(q);
    CHECK(!receiptSample.seatReady && !trainingPose(q,47,false));
    std::ifstream f(std::filesystem::path(dir)/L"pose-receipt.tsv");
    std::string line;
    CHECK(std::getline(f,line) && line.starts_with("coreFrame\tfrequency") &&
          line.ends_with("\tfinalSeatMatch\tfinalPairMatch"));
    for(const auto& suffix:{"\t1\t1","\t0\t0","\t1\t0","\t1\t1"}){
        CHECK(std::getline(f,line) && std::count(line.begin(),line.end(),'\t')==20 &&
              line.ends_with(suffix));
    }
    CHECK(!std::getline(f,line));
}
}
void shadow(const std::wstring& dir){
    using namespace ac6::seatshadow;
    History history;
    auto old=trainingview::mountTarget();
    old.position.y=7.260576f;
    auto pose=old;
    pose.position.x+=.01f;
    trainingview::Command cmd{old,900,100,1100};
    CHECK(!observe(nullptr).source);
    auto seen=observe(&cmd);
    CHECK(seen.source==100);
    cmd.movingUntil=0;
    CHECK(!observe(&cmd).source);
    Frame first{100,61,2,91,10,12,old,true,true};
    Frame next{101,61,2,92,20,22,pose,true,true};
    auto run=[&](Frame f,Write w,int64_t ready,bool equal=true){
        History h;
        h.compare(first,{},1,16,14,1000,true);
        return h.compare(f,w,1,26,ready,1000,equal);
    };
    CHECK(!run(next,seen,24).flags);
    CHECK(run(next,seen,26).flags&stale);
    CHECK(run(next,seen,24,false).flags&missingCopy);
    auto wrong=next;wrong.ticket++;
    CHECK(run(wrong,seen,24).flags&differentUpload);
    wrong=next;wrong.generation++;
    CHECK(run(wrong,seen,24).flags&differentUpload);
    wrong=next;wrong.sameRefs=false;
    CHECK(run(wrong,seen,24).flags&unconfirmedSelector);
    wrong=next;wrong.b4=16;
    CHECK(run(wrong,seen,24).flags&stale);
    wrong=next;wrong.rigid.position.x+=.7f;
    CHECK(run(wrong,seen,24).flags&abrupt);
    wrong=next;wrong.rigid.position.y=3.f;
    CHECK(run(wrong,seen,24).flags&invalidPose);
    CHECK(run(next,{99,old},24).flags&badCommand);
    CHECK(run(next,{100,pose},24).flags&badPrevious);
    history.compare(first,{},1,16,14,1000,true);
    CHECK(history.compare(next,seen,1,26,24,1000,true).raw);
    auto drop=history.compare({102,61,2,93,30,32,pose,true,true},{101,pose},1,36,0,1000,false);
    CHECK(drop.hasStep && drop.wasRaw && !drop.raw && drop.rawStep.m==0 && drop.oldStep.m>.009);
    record(dir,first,{},1,16,14,1000,true);
    record(dir,next,seen,1,26,24,1000,true);
    std::ifstream in(std::filesystem::path(dir)/L"seat-shadow.tsv");
    std::string header,row;
    CHECK(std::getline(in,header) && std::getline(in,row));
    CHECK(std::count(header.begin(),header.end(),'\t')==26 &&
          std::count(row.begin(),row.end(),'\t')==26);
}
int main(int argc,char** argv){
    try{
        CHECK(argc==2 && std::filesystem::create_directories(argv[1]));
        test(std::filesystem::path(argv[1]).wstring()+L"/");
        shadow(std::filesystem::path(argv[1]).wstring());
        std::cout<<"pose receipt OK\n";return 0;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
