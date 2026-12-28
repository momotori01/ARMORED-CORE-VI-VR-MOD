// Synthetic only. No D3D device, GPU transfers or resource mappings.
#include "core_draw_log.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
using namespace ac6;
namespace api=reshade::api;
namespace audit=ac6::t25audit;
static std::string usageLine,originLine;
namespace ervr {
void Log(LogLevel,const char* fmt,...){
    char s[1024];va_list args;va_start(args,fmt);vsnprintf(s,sizeof s,fmt,args);va_end(args);
    if(std::string_view(s).starts_with("core t25 usage "))usageLine=s;
    if(std::string_view(s).starts_with("core t25 origin "))originLine=s;
}
}
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(0)
int main()try{
    auto cpu=std::make_shared<int>(),gpu=std::make_shared<int>();
    coreorigin::Endpoint src{1,8192,cpu,true,false,0},dst{2,5632,gpu,false,false,audit::vs|audit::dest};
    coreorigin::Event event{src,dst,64,16,32,0};
    coreorigin::Target target{dst,16,32,4,true};
    audit::Ledger l;
    l.apply({2,0,0,0,audit::Kind::Copy},1,false);
    l.apply({2,0,audit::dest,audit::vs,audit::Kind::Barrier},1,false);
    auto proof=audit::Certificate{1,2,1,1,true,true,true,true,true,true,true,true};
    unsigned reads=0;
    uint32_t v=1;
    auto read=[&](uint64_t gen,uint64_t at,unsigned bytes){
        CHECK(gen==1 && at==68 && bytes==4);
        ++reads;
        return std::as_bytes(std::span(&v,1));
    };
    auto r=l.get(dst);
    auto test=[&]{return audit::inspect(target,event,r,proof,read);};
    CHECK(test().value==1);v=0;CHECK(test().value==0 && reads==2);
    auto reject=[&](const char* why){
        auto d=test();CHECK(!d.value && std::string_view(d.status)==why && reads==2);
    };
    target.size=1365;reject("srv-range");target.size=32;
    event.bytes=5632;reject("copy-range");event.bytes=32;
    target.offset=48;reject("word-not-covered");target.offset=16;
    proof.drawQueue=2;reject("cross-queue-not-proven");proof.drawQueue=1;
    proof.noAlias=false;reject("history");proof.noAlias=true;
    proof.cpuStable=false;reject("no-stable-cpu-window");proof.cpuStable=true;
    proof.nonPixelAtDraw=false;reject("state");proof.nonPixelAtDraw=true;
    r.mismatch=1;reject("state");r.mismatch=0;
    r.copies=2;reject("history");r.copies=1;
    r.clears=1;reject("write-risk");r.clears=0;
    r.streamBinds=1;reject("write-risk");r.streamBinds=0;
    target.buffer.usage|=audit::uav;reject("write-risk");target.buffer.usage=dst.usage|audit::so;
    reject("write-risk");target.buffer=dst;
    auto impostor=std::make_shared<int>();
    target.buffer.life=impostor;reject("generation");target.buffer=dst;
    // PID44800 metadata only. Never synthesize its missing payload.
    event.bytes=5632;event.to=0;target.offset=0;target.size=1365;target.requested=0;
    proof.drawQueue=2;event.dst.writable=true;target.buffer.writable=true;
    proof.rawViewConfirmed=false;proof.noInterveningWrites=false;
    reject("srv-range");cpu.reset();reject("generation");
    std::cout<<"PID44800 metadata refused, reader calls on negative cases=0\n";
    l.apply({2,0,audit::uav,audit::vs,audit::Kind::Barrier},2,true);
    auto a=l.get(dst);
    CHECK(a.replay && a.cross && a.uavUse==1 && a.mismatch==1 && a.toVS==2);
    l.apply({258,0,0,0,audit::Kind::Stream},1,false);CHECK(!l.get(dst).generation && l.drops==1);
    api::resource_desc d{};
    d.type=api::resource_type::buffer;d.heap=api::memory_heap::default_;d.buffer.size=5632;
    auto& buffers=coretables::buffers;
    buffers.enabled=true;
    unsigned ordinal=0;
    for(unsigned bits:{0u,audit::uav,audit::so,audit::uav|audit::so}){
        d.usage=api::resource_usage(bits|audit::vs);
        buffers.init({71},d);
        auto b=buffers.active.at(71).endpoint();
        CHECK(b.writable==(bits!=0) && b.usage==(bits|audit::vs));
        corelog::State p;
        corelog::markUse(&p,{71},audit::Kind::Copy);
        corelog::markUse(&p,{71},audit::Kind::Barrier,audit::dest,audit::vs);
        if(bits&audit::so)corelog::markUse(&p,{71},audit::Kind::Stream);
        if(bits&audit::uav)corelog::markUse(&p,{71},audit::Kind::Clear);
        p.traceWord=true;
        auto auditData=std::make_shared<coreskin::Audit>();
        auditData->model=8070;auditData->frame=++ordinal;auditData->probe=2;
        auditData->boneSurvey.scalar=true;
        auditData->boneSurvey.t25.target={b,0,1365,0,true};
        p.draws.emplace_back().probe.audit=auditData;
        // An after-draw event must not leak into the preceding sample.
        corelog::markUse(&p,{71},audit::Kind::Counter);
        corelog::smallCopies(reinterpret_cast<api::command_queue*>(1),p,true);
        CHECK(usageLine.find(bits&audit::uav?"capUAV=1":"capUAV=0")!=std::string::npos);
        CHECK(usageLine.find(bits&audit::so?"capSO=1":"capSO=0")!=std::string::npos);
        CHECK(usageLine.find("soCounters=0")!=std::string::npos);
        CHECK(usageLine.find("syncProven=0 valueProven=0")!=std::string::npos);
        CHECK(usageLine.find("toVS=1")!=std::string::npos);
        CHECK(usageLine.find(bits&audit::uav?"clears=1":"clears=0")!=std::string::npos);
        CHECK(usageLine.find(bits&audit::so?"soBinds=1":"soBinds=0")!=std::string::npos);
        buffers.retire(71);CHECK(b.life.expired());
        p.uses.reset();CHECK(!p.uses.count && !p.uses.submitted);
        for(int j=0;j<17;++j)p.uses.push({b.generation});
        CHECK(p.uses.lost && p.uses.count==16);
    }
    // After four successful records, miss one descriptor as in PID58076.
    // Keep the same ordinal and generation at both sparse boundaries.
    buffers.init({71},d);
    auto b=buffers.active.at(71).endpoint();
    unsigned n=0;
    for(unsigned seq=5;seq<=66;++seq){
        corelog::State p;
        p.traceWord=true;
        auto auditData=std::make_shared<coreskin::Audit>();
        auditData->model=8070;auditData->frame=seq;auditData->probe=111;
        auditData->boneSurvey.scalar=true;
        if(seq!=5)auditData->boneSurvey.t25.target={b,0,1365,0,true};
        p.draws.emplace_back().probe.audit=auditData;
        originLine.clear();usageLine.clear();
        corelog::smallCopies(reinterpret_cast<api::command_queue*>(1),p,true);
        bool keep=seq<=24 || seq%32==0;
        CHECK(!originLine.empty()==keep && !usageLine.empty()==(keep && seq!=5));
        if(!usageLine.empty()){
            auto suffix=" ordinal="+std::to_string(seq)+" gen="+std::to_string(b.generation);
            CHECK(originLine.ends_with(suffix) && usageLine.ends_with(suffix));
            if(seq>=32){++n;std::cout<<suffix<<" paired\n";}
        }
    }
    CHECK(n==2);
    std::cout<<"OK capabilities, generation, ordering, commands, limits, sparse log join and conditional CPU word\n";
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
