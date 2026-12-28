// CPU-only harness. All HUD functions below are inert test doubles.
// No event registration, swapchain, device, camera, input or target process.
#include "camera.hpp"
#include "hud.h"
#include "garage_inspect_win.hpp"
namespace ervr { bool TryRetireTestMirror(); }
#include "garage_hud_capture.hpp"
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace ervr {
static unsigned setups{},takes{},mirrors{},closes{};
static int overrideValue=-1;
Config& Cfg(){static Config c;return c;}
void Log(LogLevel,const char*,...){}
void HudRegisterEvents(){++setups;}
void HudSetEnabledOverride(int value){overrideValue=value;}
void HudOnPresent(void*){++closes;}
bool HudTakeFrame(HudFrame&){++takes;return false;}
void HudMirrorPanel(const Dx12Frame&){++mirrors;}
bool TryRetireTestMirror(){return true;}
}
using namespace ac6;
namespace gh=garagehud;
namespace ht=passes::hudtrace;
namespace fs=std::filesystem;
using Phase=inspect::Session::Phase;
#define CHECK(c) do{if(!(c)) throw std::runtime_error(std::to_string(__LINE__)+" "+#c);}while(0)

struct Fixture {
    gh::Commands commands;
    inspect::Session session;
    ervr::Dx12Frame f{};
    std::wstring folder;
    uint64_t now=10000;
    unsigned core=4700,present=4700;
    int64_t stamp=0;
    explicit Fixture(const fs::path& dir):folder(dir.wstring()+L"\\"){
        fs::create_directories(dir);
        f.queue=reinterpret_cast<ID3D12CommandQueue*>(uintptr_t(123));
        f.backBuffer=reinterpret_cast<ID3D12Resource*>(uintptr_t(456));
        f.width=1920;f.height=1080;f.format=DXGI_FORMAT_R10G10B10A2_UNORM;
        session.review.operation=true;
        session.review.acTest=true;
        session.phase=Phase::Settle;
        session.number=1;
        session.until=11200;
        LARGE_INTEGER hz{};CHECK(QueryPerformanceFrequency(&hz));stamp=hz.QuadPart;
        ht::watching=true;ht::epoch=0;ht::dropped=ht::overwritten=0;ht::frame.clear();
    }
    void call(Phase before,bool focused=true){
        ++core;++present;stamp+=100;
        commands.tick(folder,session,before,true,focused,f,this,core,present,stamp,now);
    }
    void arm(){
        call(Phase::Await);
        commands.motion=false;
        CHECK(commands.running && !ht::epoch);
        now=11040;call(Phase::Settle);
        CHECK(ht::epoch>=gh::Commands::base);
    }
    void draw(){
        ht::Record r;
        r.target={456,1920,1080,24};r.topology=4;r.views=1;r.count=3;r.list=1;r.ordinal=1;
        ht::frame.push_back(r);
    }
    void queue(){
        now=11200;session.phase=Phase::Saving;session.number=2;session.frame=core+1;
        call(Phase::Settle);
    }
};
void traces(const fs::path& base){
    for(int i=0;i<12;++i){
        auto dir=base/std::to_wstring(i);
        Fixture t(dir);
        t.arm();
        t.draw();
        t.now=11100;t.call(Phase::Settle);
        CHECK(ht::frame.empty());
        if(i!=1)t.draw();
        switch(i){
            case 2:ht::dropped=1;break;
            case 3:ht::overwritten=1;break;
            case 4:t.session.stale=true;break;
            case 5:t.session.review.stage=1;break;
            case 6:t.f.width=1600;break;
            case 7:t.call(Phase::Settle,false);break;
            case 8:t.session.acTestStarted=true;break;
            case 9:{std::ofstream stop(dir/L"inspect.stop");break;}
            case 10:ht::epoch=61;break;
            case 11:t.present++;break;
        }
        t.queue();
        auto output=dir/(L"garage-hud-"+std::to_wstring(t.core)+L".tsv");
        CHECK(fs::exists(output)==(i==0));
        CHECK(t.commands.finished && ht::epoch==(i==10?61u:0u) && ht::watching);
        if(i!=10) {
            CHECK(ht::frame.empty() && !ht::lists && !ht::overwritten && !ht::dropped && !ht::queueId);
            ht::present(t.folder,999,777,1920,1080,8900,45678,3,true,false,true);
            CHECK(ht::epoch==4 && ht::queueId==999 && ht::frame.empty());
            ht::epoch=0;
        }
        CHECK(!fs::exists(dir/L"display.ac6hud") && !fs::exists(dir/L"garage-hud.ac6hud"));
        if(i==0){
            std::ifstream data(output);std::string line;
            std::getline(data,line);
            CHECK(line.starts_with("# garage=2\tcoreFrame=4704\tqpc=") &&
                  line.find("\tpresent=4704\trows=1\tdropped=0\tback=1")!=line.npos);
            CHECK(!ht::save(t.folder,1,t.core,100,456,false,ht::frame,0,false,1));
            t.session.number=1;t.session.phase=Phase::Settle;t.call(Phase::Await);
            CHECK(!ht::epoch && t.commands.finished);
        }
    }
    CHECK(!ervr::setups && !ervr::takes && !ervr::mirrors && !ervr::closes);
    ht::epoch=0;
}
namespace gd=ac6::garagedraw;
struct Ram {
    struct V {float x,y; unsigned tail[4];};
    V v[4]={{90,133,{}},{92,133,{}},{90,181,{}},{92,181,{}}};
    uint16_t ix[6]={0,1,2,2,1,3};
    bool cpu=true;
    gd::geo::Memory info(uint64_t id){return {id==1?sizeof v:sizeof ix,0,cpu};}
    template<class F> bool read(uint64_t id,gd::geo::Range span,F f){
        CHECK(span.end<=info(id).capacity);
        f((id==1?reinterpret_cast<unsigned char*>(v):reinterpret_cast<unsigned char*>(ix))+span.begin);
        return true;
    }
    gd::Shape shape(){
        gd::Shape s;gd::measure(*this,{1,0,24},{2,0,2},true,0,6,0,1,0,s);return s;
    }
};
struct GarageMemory {
    reshade::api::device* dev{};
    std::array<float,384> data{};
    bool canVB{},canIB{},canCB=true;
    unsigned maps{},last{};
    gd::geo::Memory info(uint64_t id){
        return {sizeof data,0,id==1?canVB:id==2?canIB:canCB};
    }
    template<class Fn> bool read(uint64_t id,gd::geo::Range r,Fn fn){
        CHECK(info(id).upload && r.begin<r.end && r.end<=sizeof data);
        ++maps;last=unsigned(r.end-r.begin);
        fn(reinterpret_cast<const unsigned char*>(data.data())+r.begin);
        return true;
    }
};
void vertexTests(const fs::path& dir){
    GarageMemory mem;
    gd::Shape s;
    auto measure=[&](bool indexed,unsigned first=2){
        gd::measure(mem,{1,32,indexed?8u:12u},{2,4,2},indexed,first,6,0,1,0,s);
    };
    measure(true);
    CHECK(!mem.maps && s.evidence.selected && !s.evidence.vertices.end &&
          s.evidence.indices.begin==8 && s.evidence.indices.end==20);
    measure(false);
    CHECK(!mem.maps && s.evidence.vertices.begin==56 && s.evidence.vertices.end==128);
    measure(true,UINT32_MAX);
    CHECK(!mem.maps && !s.evidence.indices.end && !std::strcmp(s.status,"index-range"));
    mem.canIB=true;measure(true);
    CHECK(mem.maps==1 && !std::strcmp(s.status,"vertex-heap") &&
          s.evidence.vertices.begin==32 && s.evidence.vertices.end==40);
    CHECK(!gd::candidate(true,12,9) && !gd::candidate(false,24,432));
    ht::State st;
    auto shader=std::make_shared<ht::Shader>();shader->vertex.bytes[0]=1536;
    auto layout=std::make_shared<ht::Layout>();
    layout->cbCount=1;layout->cb[0]={{0,0,0,0},0,true,false};
    st.layout=layout;st.shader=shader;st.vb[0].stride=24;
    st.constants[0].direct={{3},0,UINT64_MAX};
    for(unsigned i=0;i<24;++i){
        auto p=mem.data.data()+i*16+8;
        p[0]=1.f/960;p[5]=-1.f/540;
        p[3]=113.f/960-1;p[7]=1-(i?513.f:133.f)/540;
    }
    gd::geo::Summary legacy{};
    mem.maps=0;ht::inspectConstants(st,mem,legacy);
    CHECK(mem.maps==1 && mem.last==64);
    auto read=[&](){
        mem.maps=0;s={};s.evidence.selected=true;
        ht::inspectConstants(st,mem,s.constants,&s.evidence);
    };
    read();
    CHECK(mem.maps==1 && mem.last==1536 && s.evidence.count==24 &&
          s.constants.constants[0].changes==legacy.constants[0].changes &&
          s.constants.constants[0].bytes==64);
    const auto& p=s.evidence.estimates;
    CHECK(p[0].offset==32 && p[23].offset==1504 && std::abs(p[0].x-113)<.01f &&
          std::abs(p[23].y-p[0].y-380)<.01f);
    Fixture t(dir);t.call(Phase::Await);t.commands.motion=true;t.now=11040;t.call(Phase::Settle);
    auto window=gd::active.load();CHECK(window);
    t.draw();auto& row=ht::frame.back();row.garageSlot=window->claim();row.count=366;
    row.vb[0].stride=24;window->shapes[0]=s;
    t.queue();
    std::ifstream file(dir/"garage-vertex-4703.tsv");std::string h,n,r;
    std::getline(file,h);std::getline(file,n);std::getline(file,r);
    CHECK(h.starts_with("# garageVertex=2\tcoreFrame=4703\t") &&
          r.find("\t1536\t32,")!=r.npos && r.find(";1504,")!=r.npos &&
          std::count(n.begin(),n.end(),'\t')==std::count(r.begin(),r.end(),'\t'));
    mem.data[8]=NAN;mem.data[25]=.2f;read();CHECK(s.evidence.count==22);
    layout->cbPartial=true;read();CHECK(mem.maps==1 && mem.last==64 && !s.evidence.sampled);
    layout->cbPartial=false;mem.canCB=false;read();CHECK(!mem.maps && !s.evidence.sampled);
    mem.canCB=true;st.constants[0].direct.size=64;read();CHECK(!mem.maps && !s.evidence.sampled);
    std::cout<<"PASS garage vertex ranges, no GPU maps, 24 hypothetical transforms, old prefix intact\n";
}
void motionTests(const fs::path& base){
    Ram data;
    auto a=data.shape();
    CHECK(a.quads==1 && a.box[0].left==90 && a.box[0].bottom==181);
    data.v[1].tail[1]=5;
    auto b=data.shape();CHECK(a.xy==b.xy && a.attributes!=b.attributes);
    for(auto& v:data.v)v.y+=380;
    auto c=data.shape();CHECK(c.xy!=b.xy && c.attributes==b.attributes && c.box[0].top==513);
    data.ix[5]=0;CHECK(data.shape().quads==0);
    data.ix[5]=4;CHECK(!std::strcmp(data.shape().status,"vertex-range"));
    data.ix[5]=3;data.v[0].x=NAN;CHECK(!std::strcmp(data.shape().status,"nonfinite"));
    data.cpu=false;CHECK(!std::strcmp(data.shape().status,"vertex-heap"));
    for(unsigned i=0;i<9;++i){
        auto dir=base/("pair"+std::to_string(i));
        Fixture t(dir);t.call(Phase::Await);t.commands.motion=true;
        auto priorBytes=ht::mappedBytes.load(),priorDraws=ht::measured.load();
        t.now=11040;t.call(Phase::Settle);
        auto w=gd::active.load();CHECK(w && w->image==2 && !gd::take(61));
        t.draw();ht::frame.back().garageSlot=w->claim();w->shapes[0]=a;
        while(w->next<gd::geo::maxDraws)CHECK(w->claim()>0);
        CHECK(!w->claim());
        t.queue();
        CHECK(!gd::active.load() && !t.commands.finished && !t.commands.running && t.commands.image==4);
        CHECK(fs::exists(dir/"garage-hud-4703.tsv") && fs::exists(dir/"garage-motion-4703.tsv"));
        auto last=i==8?5u:4u;
        t.session.phase=Phase::Settle;
        if(i==8){
            t.call(Phase::Await);
            CHECK(t.commands.image==5 && !t.commands.running && !ht::epoch);
        }
        t.session.command.key=inspect::Key::Up;
        t.session.number=last-1;t.session.until=13400;t.now=12200;
        if(i==1)t.session.command.key=inspect::Key::None;
        if(i==2)t.f.queue=nullptr;
        if(i==3)t.stamp+=int64_t(t.commands.frequency)*25;
        if(i==4)t.session.review.stage=1;
        if(i==5)ht::epoch=61;
        t.call(Phase::Await,i!=6);
        if(i==0 || i==7 || i==8){
            CHECK(t.commands.running);
            t.now=13240;t.call(Phase::Settle);
            auto u=gd::active.load();CHECK(u && u->image==last && !gd::take(w->epoch));
            t.draw();ht::frame.back().garageSlot=u->claim();u->shapes[0]=c;
            t.session.phase=Phase::Saving;t.session.number=last;t.session.frame=t.core+1;
            t.now=13400;t.call(Phase::Settle,i!=7);
        }
        CHECK(t.commands.finished && !gd::active.load() && ht::epoch==(i==5?61u:0u));
        CHECK(!fs::exists(dir/"garage-hud-4706.tsv") && fs::exists(dir/"garage-motion-4706.tsv")==(!i));
        CHECK(!fs::exists(dir/"garage-hud-4707.tsv") && fs::exists(dir/"garage-motion-4707.tsv")== (i==8));
        CHECK(ht::mappedBytes==priorBytes && ht::measured==priorDraws);
        if(!i){
            std::ifstream in(dir/"garage-motion-4706.tsv");std::string h,n,r;
            std::getline(in,h);std::getline(in,n);std::getline(in,r);
            CHECK(h.starts_with("# garageMotion=4\tcoreFrame=4706\t") &&
                  n.ends_with("\tquadCount\tquadBounds") && r.ends_with("\t1\t90,513,92,561"));
            CHECK(std::count(n.begin(),n.end(),'\t')==std::count(r.begin(),r.end(),'\t'));
        }
        ht::epoch=0;
    }
    std::cout<<"PASS garage pair, delayed rail, 9 ownership cases, upload rectangles, independent budgets\n";
}
void intervalTests(const fs::path& base){
    for(unsigned i=0;i<4;++i){
        ht::garageDischarge=i!=1;
        Fixture t(base/("interval"+std::to_string(i)));
        t.call(Phase::Await);t.commands.motion=true;
        t.now=11040;t.call(Phase::Settle);
        auto first=gd::active.load();CHECK(first);
        first->other.cs.note({gd::Compute::Correct,43},false);
        t.draw();
        if(i==2)ht::dropped=1;
        t.now=11102;t.call(Phase::Settle);
        auto second=gd::active.load();CHECK(second && first->epoch!=second->epoch);
        second->sparks.cs.note({gd::Compute::Emit,44},false);
        t.draw();
        if(i==3)ht::overwritten=1;
        t.queue();
        auto& intervals=t.commands.intervals;
        CHECK(intervals.used==(i==1?0u:i?1u:2u));
        if(i==0){
            auto& a=intervals.samples[0];auto& b=intervals.samples[1];
            CHECK(a.frame==4703 && b.frame==4704 && a.qpc<b.qpc);
            CHECK(a.other.correct==1 && !a.display.emit && b.display.emit==1 && !b.other.correct);
            t.session.phase=Phase::Settle;t.session.command.key=inspect::Key::Up;
            t.session.number=3;t.session.until=13400;t.now=12200;t.call(Phase::Await);
            CHECK(!intervals.used);
            t.commands.retire();
        }
        CHECK(!gd::active.load() && !ht::epoch.load());
    }
    ht::garageDischarge=false;
    std::cout<<"PASS discharge windows separated by frame, queue and image, dropped snapshots ignored\n";
}
void separate(const fs::path& base){
    using Mode=gh::Mode;
    CHECK(gh::choose(true,true,false,false,false,false)==Mode::Dual);
    CHECK(gh::choose(true,true,true,true,true,false)==Mode::Commands);
    CHECK(gh::choose(true,true,true,false,false,false)==Mode::Off);
    CHECK(gh::choose(true,true,true,true,false,true)==Mode::Off);
    CHECK(gh::choose(false,true,true,true,true,false)==Mode::Off);
    CHECK(gh::choose(false,true,false,false,false,false)==Mode::Off);
    CHECK(gh::choose(true,false,false,false,false,false)==Mode::Off);
    auto suffix=L"20261222-120000-"+std::to_wstring(GetCurrentProcessId());
    auto garage=base/(L"core-"+suffix),combat=base/(L"ac-test-"+suffix);
    fs::create_directory(garage);fs::create_directory(combat);
    auto dir=garage.wstring()+L"\\",battle=combat.wstring()+L"\\";
    CHECK(actest::dedicated(dir,true) && !actest::dedicated(dir));
    CHECK(!actest::dedicated(battle,true) && actest::dedicated(battle));
    std::atomic<bool> active{false};
    gh::Dual d;
    ervr::Dx12Frame frame{};
    frame.width=1920;frame.height=1080;
    CHECK(!d.tick(dir,true,true,nullptr,frame,{},1,100,100,active));
    d.setup();
    CHECK(!d.tick(dir,false,true,nullptr,frame,{},1,100,100,active));
    CHECK(ervr::overrideValue==0 && !ervr::takes);
    CHECK(d.tick(dir,true,true,nullptr,frame,{},10,110,110,active));
    CHECK(ervr::overrideValue==1 && !ervr::takes && !active);
    CHECK(!std::memcmp(d.probe.header.magic,"AC6GAR01",8));
    CHECK(std::wstring(d.probe.finalName())==L"garage-hud.ac6hud");
    CHECK(std::wstring(d.probe.partialName())==L"garage-hud.partial");
    CHECK(!d.tick(dir,false,true,nullptr,frame,{},11,120,8610,active));
    CHECK(ervr::overrideValue==0 && !active && !d.pending());
    CHECK(!d.tick(dir,true,true,nullptr,frame,{},12,130,8620,active));
    CHECK(ervr::takes==1 && !ervr::mirrors);
    actest::DisplayProbe original;
    CHECK(!std::memcmp(original.header.magic,"AC6DSP01",8));
    CHECK(std::wstring(original.finalName())==L"display.ac6hud");
    CHECK(std::wstring(original.partialName())==L"display.partial");
    {std::ofstream exists(garage/L"garage-hud.ac6hud");exists<<"preserve";}
    gh::Dual duplicate;
    duplicate.setup();
    CHECK(!duplicate.tick(dir,true,true,nullptr,frame,{},12,130,8700,active));
    CHECK(fs::file_size(garage/L"garage-hud.ac6hud")==8);
    CHECK(!fs::exists(garage/L"display.ac6hud"));
}
int main(){
    try {
        auto dir=fs::current_path()/(L"garage-observer-"+std::to_wstring(GetCurrentProcessId())+
                                    L"-"+std::to_wstring(GetTickCount64()));
        traces(dir);motionTests(dir);intervalTests(dir);vertexTests(dir/"vertices");separate(dir);
        std::cout<<"PASS separate garage mode, 12 census cases, time limit, untouched control and combat outputs\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
