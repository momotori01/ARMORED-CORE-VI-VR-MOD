// Default build: ac6_cpu_test(view_timing). No device, game or runtime.
#include "view_timing.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>
#ifdef AC6VR_VIEW_TIMING_INTEGRATION
// Dedicated single-TU smoke test only. Never install hooks or touch the game.
#include "../src/camera.cpp"
namespace ervr {
void* MidHookInstall(void*,MidHookFn,void*){std::abort();}
void MidHookRemove(void*){std::abort();}
void Log(LogLevel,const char*,...){std::abort();}
}
#endif
namespace {
using namespace ac6::viewtiming;
namespace fs=std::filesystem;
#define CHECK(x) do{if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
Row row(Capture& c,uint64_t frame,int64_t p){
    auto id=c.consume(p+2);
    return {frame,frame,p,p+3,p+5,1000,1,1,true,c.take(frame,id,p+6)};
}
void intervals(){
    Capture c;
    c.read(1,false);c.write(2,true);
    CHECK(!c.armed() && !c.consume(3));
    auto gap=row(c,30,10);
    CHECK(!gap.interval() && !gap.clean() && !gap.receipt() && c.armed());
    c.write(19,true);c.read(19,false);
    auto a=row(c,31,20);
    CHECK(a.sample.last==19 && a.present==20 && a.sample.end==22);
    CHECK(a.interval() && a.clean() && a.receipt() && std::string_view(a.order())=="write-read");
    CHECK(a.sample.writes.firstOrder==1 && a.sample.reads.firstOrder==2);
    a.candidate=30;CHECK(!a.receipt());
    a.candidate=31;a.poseBegin=a.sample.end-1;CHECK(!a.receipt());
    a.poseBegin=a.poseEnd+1;CHECK(!a.receipt());
    c.read(23,false);c.write(24,true);c.read(25,false);c.write(26,true);
    auto many=row(c,32,30);
    CHECK(!many.clean() && many.sample.reads.count==2 && many.sample.writes.lastQpc==26 &&
          many.sample.reads.lastOrder==3 && std::string_view(many.order())=="multiple");
    c.read(33,false);c.write(40,true);
    auto late=row(c,33,39);CHECK(late.interval() && !late.clean());
    CHECK(late.sample.last==40 && late.sample.end==41);
    late.present=40;CHECK(!late.clean());
    late.present=41;CHECK(late.clean());
    c.read(44,false);c.write(43,true);
    auto reverse=row(c,34,50);CHECK(!reverse.interval() && !reverse.clean());
    c.read(53,true);c.write(54,false);c.write(55,true);
    auto changed=row(c,35,60);
    CHECK(changed.sample.unmatched==1 && changed.sample.switches==1 && !changed.clean());
    c.read(64,false);c.write(65,true);
    auto skipped=row(c,37,70);
    CHECK(!skipped.sample.id && !skipped.receipt() && !skipped.sample.reads.count);
    c.read(79,false);c.write(80,true);
    const auto before=c.consume(82);
    c.write(83,true);c.read(84,false);
    auto first=c.take(38,before,86);
    CHECK(first.reads.firstQpc==79 && first.writes.firstQpc==80);
    auto next=row(c,39,90);CHECK(next.clean() && next.sample.writes.firstQpc==83);
    c.read(94,false);c.write(95,true);
    c.consume(100);
    CHECK(!c.take(40,before,101).id);
    auto missing=row(c,41,110);CHECK(!missing.clean() && std::string_view(missing.order())=="missing");
    c.read(0,false);c.write(119,true);
    CHECK(!row(c,42,120).interval());
    c.stop();c.stop();
    CHECK(!c.armed() && !c.consume(130));
    CHECK(!c.take(43,before,131).id);c.stop();
    c.take(50,0,135);c.read(136,false);c.write(144,true);
    auto backwards=row(c,51,140);
    CHECK(backwards.sample.invalid && !backwards.interval() && !backwards.clean());
}
std::vector<std::string> fields(const std::string& s){
    std::string col;std::istringstream input(s);std::vector<std::string> v;
    while(std::getline(input,col,'\t')) v.push_back(col);
    return v;
}
void disk(const fs::path& dir){
    const auto folder=dir.wstring()+L"\\";
    const auto path=dir/L"view-timing.tsv";
    Writer w;
    CHECK(w.flush() && !fs::exists(path));
    Capture c;
    for(uint64_t i=0;i<36000;++i){
        int64_t p=1000+int64_t(i)*10;
        c.read(p-4,false);c.write(p-3,true);
        auto r=row(c,i+5,p);
        CHECK(w.append(folder,r));
        if(i==0) CHECK(!fs::exists(path));
        if(i==100) CHECK(fs::file_size(path)>0);
        if(i==200){
            CHECK(!w.append(folder,r));
            r.frame++;CHECK(!w.append(folder,r));
            r.present++;CHECK(!w.append(folder+L"other\\",r));
        }
    }
    CHECK(w.flush() && w.flush());
    std::ifstream in(path);std::string s;
    CHECK(std::getline(in,s) && s+"\n"==Writer::header);
    size_t n=0;
    while(std::getline(in,s)){
        auto v=fields(s);CHECK(v.size()==28);
        CHECK(std::stoull(v[0])==n+5 && std::stoll(v[1])==1000+int64_t(n)*10);
        CHECK(v[23]==(n?"read-write":"gap") && v[26]==(n?"1":"0"));
        if(n) CHECK(v[19]=="1" && v[20]=="2" && std::stoll(v[16])-std::stoll(v[15])==1);
        ++n;
    }
    CHECK(n==36000);
    in.close();
    auto size=fs::file_size(path);
    Writer duplicate;CHECK(duplicate.append(dir.wstring(),row(c,36005,361000)));
    CHECK(!duplicate.flush() && fs::file_size(path)==size);
    CHECK(fs::remove(path));
}
#ifdef AC6VR_VIEW_TIMING_INTEGRATION
void callbacks(const fs::path& dir){
    using namespace ac6;
    auto folder=dir.wstring()+L"\\";
    auto path=dir/L"view-timing.tsv";
    RenderCamera local{};local.vertical=1.1f;
    local.world.rows[0].xyz.x=local.world.rows[1].xyz.y=local.world.rows[2].xyz.z=1;
    ervr::MidHookRegs regs{};regs.rax=regs.rdi=reinterpret_cast<uint64_t>(&local);
    auto original=local;
    inspect(&regs,nullptr);ac6::write(&regs,nullptr);
    auto disabled=consume();
    CHECK(!disabled.timingId && !fs::exists(path));
    auto firstPresent=viewTimingQpc();
    CHECK(recordViewTiming(folder,1,firstPresent,disabled,true,0,viewTimingQpc()));
    for(unsigned i=2;i<=4;++i){
        if(i==2){inspect(&regs,nullptr);ac6::write(&regs,nullptr);}
        if(i==3){ac6::write(&regs,nullptr);inspect(&regs,nullptr);}
        auto start=viewTimingQpc();while(viewTimingQpc()==start){}
        auto present=viewTimingQpc();auto obs=consume();
        CHECK(obs.timingId && !obs.drawn);
        CHECK(recordViewTiming(folder,i,present,obs,true,i==2?i:0,viewTimingQpc()));
    }
    CHECK(stopViewTiming() && stopViewTiming());
    inspect(&regs,nullptr);ac6::write(&regs,nullptr);
    CHECK(!consume().timingId && std::memcmp(&local,&original,sizeof(local))==0);
    std::ifstream in(path);std::string s;
    CHECK(std::getline(in,s));
    for(auto label:{"gap","read-write","write-read","missing"}){
        CHECK(std::getline(in,s));
        auto v=fields(s);CHECK(v.size()==28 && v[23]==label);
        if(v[23]=="read-write" || v[23]=="write-read") CHECK(v[26]=="1");
        CHECK(v[27]==(v[23]=="read-write"?"1":"0"));
    }
    CHECK(!std::getline(in,s));
    in.close();CHECK(fs::remove(path));
}
#endif
}
int main()try{
    intervals();
    auto dir=fs::path("timing-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(fs::create_directory(dir));
    disk(dir);
#ifdef AC6VR_VIEW_TIMING_INTEGRATION
    CHECK(fs::create_directory(dir/"callbacks"));callbacks(dir/"callbacks");
    CHECK(fs::remove(dir/"callbacks"));
    std::cout<<"Camera callbacks and unmodified mock view OK. ";
#endif
    CHECK(fs::remove(dir));
    std::cout<<"View timing: order, gaps, disabled, stale samples and 36000 TSV rows OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
