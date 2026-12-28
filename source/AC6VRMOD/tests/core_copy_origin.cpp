#include "core_draw_log.hpp"
#include <iostream>
#include <stdexcept>
std::string last,causeLog;
namespace ervr {
void Log(LogLevel,const char* fmt,...){
    char buf[1024];va_list a;va_start(a,fmt);vsnprintf(buf,sizeof buf,fmt,a);va_end(a);
    last=buf;std::cout<<last<<"\n";
    if(last.starts_with("core t25 cause "))causeLog=last;
}
}
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(0)
using namespace ac6;
using namespace ac6::coretables;
int main()try{
    api::resource_desc cpu{};
    cpu.type=api::resource_type::buffer;cpu.heap=api::memory_heap::upload;
    cpu.buffer.size=8192;cpu.usage=api::resource_usage::copy_source;
    auto gpu=cpu;
    gpu.heap=api::memory_heap::default_;
    gpu.usage=api::resource_usage::shader_resource_non_pixel|api::resource_usage::copy_dest;
    corelog::State p;
    stage(p.wordCopies,1,0,2,0,4,0);CHECK(p.wordCopies.events.empty());
    buffers.enabled=true;
    buffers.init({1},cpu);buffers.init({2},gpu);
    auto q=reinterpret_cast<api::command_queue*>(1);
    auto q2=reinterpret_cast<api::command_queue*>(2);
    const Index from{1,8},dest{2,9};
    SourceCheck desc{{99},{2},{api::format::r32_typeless,16,1}};
    shapes.slot(99)={99,{1,39,true,true,true}};
    transfer(from,dest,true,&desc);
    CHECK(watch.last.offset==16 && watch.last.size==1 && watch.last.capacity==8192);
    auto stamp=history.get(dest).trace.stamp;
    CHECK(stamp && watch.stamp==stamp && watch.target.buffer.generation);
    CHECK(!present(srvTables.find(dest)));
    auto target=watch.target;target.requested=0;
    transfer(from,{2,10},true);
    CHECK(history.get({2,10}).trace.stamp==stamp);
    direct(from,false,0);
    CHECK(!watch.target.buffer.generation);
    p.traceWord=true;
    auto a=std::make_shared<coreskin::Audit>();a->frame=1;a->model=8070;a->probe=4;
    a->boneSurvey.scalar=true;a->boneSurvey.t25.target=target;
    p.draws.emplace_back().probe.audit=a;
    stage(p.wordCopies,1,128,2,16,12,0);
    corelog::smallCopies(q,p,true);
    CHECK(last.find("status=invalid-srv-range")!=std::string::npos && last.find("prior=1")!=std::string::npos);
    CHECK(corelog::queues.empty());
    auto status=[&](unsigned id=1){return std::string_view(corelog::journal.assess(target,id).status);};
    target.size=12;target.requested=4;
    auto r=corelog::journal.assess(target,1);
    CHECK(status()=="upload-candidate" && r.covered && r.from==132);
    CHECK(!r.causes && r.liveAtSubmit);
    CHECK(status(2)=="cross-queue");
    target.requested=12;CHECK(status()=="no-word");
    target.size=16;CHECK(status()=="not-covered");
    target.requested=0;target.offset=12;CHECK(status()=="not-covered");
    target.offset=16;target.size=4;
    corelog::smallCopies(q,p,true);CHECK(last.find("status=list-replayed")!=std::string::npos);
    CHECK(corelog::journal.assess(target,1).causes==(coreorigin::SubmittedAgain|coreorigin::MultipleWrites));
    CHECK(causeLog.find("causes=0x41 srcAtSubmit=1")!=std::string::npos);
    CHECK(status()=="ambiguous-write");
    auto fresh=[&]{
        buffers.init({2},gpu);
        CHECK(status()=="expired-target");
        target.buffer=buffers.active.at(2).endpoint();
        a->boneSurvey.t25.target=target;
        p.wordCopies.reset();
        CHECK(status()=="no-prior-copy");
    };
    fresh();
    stage(p.wordCopies,1,64,2,16,4,1);
    corelog::smallCopies(q,p,true);
    CHECK(last.find("status=no-prior-copy")!=std::string::npos && status()=="upload-candidate");
    buffers.retire(1);CHECK(status()=="expired-source");
    CHECK(corelog::journal.assess(target,1).liveAtSubmit);
    buffers.init({1},cpu);CHECK(status()=="expired-source");
    fresh();stage(p.wordCopies,1,64,2,16,4,0);p.wordCopies.reset();
    corelog::smallCopies(q,p,true);CHECK(status()=="no-prior-copy");
    fresh();stage(p.wordCopies,1,0,2,0,UINT64_MAX,0);corelog::smallCopies(q2,p,true);
    CHECK(status()=="large-copy");
    fresh();stage(p.wordCopies,1,8191,2,0,4,0);corelog::smallCopies(q,p,true);
    CHECK(corelog::journal.assess(target,1).causes==coreorigin::SourceRange);
    CHECK(status()=="ambiguous-write");
    fresh();stage(p.wordCopies,1,0,2,16,4,0);corelog::smallCopies(q2,p,true);
    CHECK(status()=="cross-queue");
    corelog::State other;other.traceWord=true;other.draws.emplace_back().probe.audit=a;
    corelog::smallCopies(q,other,true);
    CHECK(last.find("status=cross-queue")!=std::string::npos);
    buffers.init({3},gpu);
    fresh();stage(p.wordCopies,3,0,2,16,4,0);corelog::smallCopies(q,p,true);
    CHECK(status()=="not-cpu-upload");
    gpu.usage=gpu.usage|api::resource_usage::unordered_access;
    fresh();stage(p.wordCopies,1,0,2,16,4,0);corelog::smallCopies(q,p,true);
    CHECK(corelog::journal.assess(target,1).causes==coreorigin::Writable);
    CHECK(status()=="ambiguous-write");
    gpu.usage=api::resource_usage::shader_resource_non_pixel|api::resource_usage::copy_dest;
    fresh();
    stage(p.wordCopies,1,0,2,16,4,0);
    corelog::smallCopies(q,p,true);
    CHECK(status()=="upload-candidate");
    auto saved=target.buffer.generation;
    target.buffer.generation+=corelog::journal.slots.size();
    CHECK(status()=="no-prior-copy");
    target.buffer.generation=saved;
    p.wordCopies.reset();
    stage(p.wordCopies,1,64,2,16,4,0);
    corelog::smallCopies(q,p,true);
    CHECK(status()=="ambiguous-write");
    fresh();for(unsigned i=0;i<129;++i)stage(p.wordCopies,1,0,2,16,4,0);
    corelog::smallCopies(q,p,true);
    CHECK(p.wordCopies.lost && status()=="copy-history-incomplete");
    CHECK(coreorigin::allocated==128);
    std::cout<<"Synthetic range, lifetime, ordering, reset, replay, GPU exclusion, loss cap OK\n";
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
