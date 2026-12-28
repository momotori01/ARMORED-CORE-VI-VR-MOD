// Run in a private scratch directory. Fake flat API only, no client or input.
#include "manual_steam.hpp"
#include "steam_priority.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>
using namespace ac6::menu::steam;
#define CHECK(test) do {if(!(test)){std::printf("FAIL %d %s\n",__LINE__,#test);return 1;}}while(false)
namespace {
struct Fake {
    int pipe=1,count=1;
    unsigned app=1888160,calls=0;
    bool ready=true,missing=false,changed=false,neutral=false;
    Handle target=8,current=8;
    Analog left{6,-.5f,.25f,1},right{6,1,-1,1};
    Digital a{1,1};
} fake;
template<class F> FARPROC asProc(F fn){
    FARPROC p{};
    std::memcpy(&p,&fn,sizeof(p));
    return p;
}
FARPROC resolve(HMODULE,const char* name){
    const std::string n=name;
    if(n=="SteamAPI_GetHSteamPipe") return asProc(+[](){return fake.pipe;});
    if(n=="SteamAPI_SteamUtils_v010") return asProc(+[]()->void*{return &fake;});
    if(n=="SteamAPI_ISteamUtils_GetAppID") return asProc(+[](void*){return fake.app;});
    if(n=="SteamAPI_SteamInput_v006") return asProc(+[]()->void*{return fake.ready?&fake:nullptr;});
    if(n=="SteamAPI_ISteamInput_GetActionSetHandle") return asProc(+[](void*,const char* key)->Handle{
        return !std::strcmp(key,"fnr_controls")?fake.target:0;
    });
    if(n=="SteamAPI_ISteamInput_GetConnectedControllers") return asProc(+[](void*,Handle* h){
        h[0]=12345678987ull;h[1]=12345678988ull;return fake.count;
    });
    if(n=="SteamAPI_ISteamInput_GetCurrentActionSet") return asProc(+[](void*,Handle)->Handle{
        return fake.changed && fake.calls?0:fake.current;
    });
    if(n=="SteamAPI_ISteamInput_GetAnalogActionHandle") return asProc(+[](void*,const char* key)->Handle{
        if(fake.missing) return 0;
        if(!std::strcmp(key,"left_analog_controls")) return 1;
        return !std::strcmp(key,"right_analog_controls")?2:0;
    });
    if(n=="SteamAPI_ISteamInput_GetDigitalActionHandle") return asProc(+[](void*,const char* key)->Handle{
        if(!fake.missing) for(unsigned i=0;i<std::size(actions);++i) if(!std::strcmp(key,actions[i])) return i+1;
        return 0;
    });
    if(n=="SteamAPI_ISteamInput_GetDigitalActionData") return asProc(+[](void*,Handle,Handle h){
        ++fake.calls;
        if(!std::strcmp(actions[h-1],"pad_r_down")) return fake.a;
        if(fake.neutral) return Digital{0,1};
        return Digital{uint8_t(!std::strcmp(actions[h-1],"pad_r_thumb") ||
                               !std::strcmp(actions[h-1],"pad_r_shoulder")),1};
    });
    if(n=="SteamAPI_ISteamInput_GetAnalogActionData") return asProc(+[](void*,Handle,Handle h){
        ++fake.calls;return h==1?fake.left:fake.right;
    });
    return nullptr;
}
std::vector<std::string> lines(const std::wstring& folder){
    std::ifstream f(folder+L"manual-steam.tsv");
    std::vector<std::string> out;
    for(std::string line;std::getline(f,line);) out.push_back(line);
    return out;
}
}
int main(){
    Api api{};
    auto mod=reinterpret_cast<HMODULE>(&fake);
    CHECK(api.bind(nullptr,resolve)==NoModule);
    CHECK(api.bind(mod,[](HMODULE m,const char* name)->FARPROC{
        return std::strcmp(name,"SteamAPI_SteamInput_v006")?resolve(m,name):nullptr;
    })==Unsupported);
    Sample s{};
    CHECK(api.read(s)==NoModule);
    CHECK(api.bind(mod,resolve)==Ok);
    fake.pipe=0;CHECK(api.read(s)==NoPipe);
    fake={};fake.app=1;CHECK(api.read(s)==WrongApp);
    fake={};fake.ready=false;CHECK(api.read(s)==NoInput);
    fake={};fake.target=0;CHECK(api.read(s)==NoSet);
    fake={};fake.count=0;CHECK(api.read(s)==NoDevice);
    fake.count=17;CHECK(api.read(s)==Invalid);
    fake.count=2;CHECK(api.read(s)==Ambiguous);
    fake.count=1;fake.current=9;CHECK(api.read(s)==OtherSet);
    fake.current=8;fake.missing=true;CHECK(api.read(s)==NoAction && !fake.calls);
    fake={};fake.changed=true;CHECK(api.read(s)==OtherSet && !s.sticks[0].active);
    fake={};fake.a.active=2;CHECK(api.read(s)==Invalid);
    fake={};fake.left.x=NAN;CHECK(api.read(s)==Invalid);
    fake={};fake.right.y=2;CHECK(api.read(s)==Invalid);
    fake={};fake.left.mode=5; // A small relative mouse delta is not stick movement.
    CHECK(api.read(s)==OtherMode && !s.sticks[0].active && s.sticks[1].active && s.buttons[0].state);
    fake.left.mode=7;fake.right.mode=8;fake.right.y=999;
    CHECK(api.read(s)==OtherMode && !s.sticks[0].active && !s.sticks[1].active);
    fake={};fake.a.active=0;CHECK(api.read(s)==Partial && !s.buttons[4].active);
    std::puts("PASS SteamInput006 fake exports, gating, invalid and unavailable samples");
    const std::wstring folder=L"fake-"+std::to_wstring(GetTickCount64())+L"\\";
    CHECK(std::filesystem::create_directory(folder));
    {
        ac6::SteamPriority gate;
        auto active=[&]{auto status=api.read(s);return gate.active(status,s);};
        fake={};fake.neutral=true;fake.a={0,1};
        fake.left=fake.right={6,0,0,1};
        CHECK(!active());
        fake.left.x=7800.f/32768.f;CHECK(!active());
        fake.left.x=7801.f/32768.f;CHECK(active());
        fake.left={5,0,0,1};CHECK(active());
        fake.left={6,0,0,1};CHECK(!active());
        fake.right.y=-1;CHECK(active());
        fake.right.y=NAN;CHECK(active());
        fake.right.y=0;CHECK(!active());
        fake.a={1,1};CHECK(active());
        fake.a={0,0};CHECK(active());
        fake.count=2;CHECK(active());
        fake.count=0;CHECK(!active());
        fake.count=1;fake.a={0,1};CHECK(!active());
        fake.right={5,0,-1,1};CHECK(!active());
        std::puts("PASS fake Steam priority stick, release, A, invalid, ambiguous and unplug");
    }
    Recorder r{};
    unsigned polls=0,reports=0;
    auto report=[&](const Recorder&){++reports;};
    fake={};
    Frame f{300,100,8000,0,999999,false};
    bool focused=false,lose=false;
    uint64_t elapsed=8000;
    auto tick=[&]{
        r.tick(folder,f,[&](Sample& value){
            ++polls;if(lose) focused=false;
            return api.read(value);
        },[&]{return focused && f.eligible(elapsed);},report);
    };
    tick();CHECK(!polls && !r.created);
    focused=true;tick();
    auto first=lines(folder);
    CHECK(first.size()==2 && first[0]+"\n"==Recorder::header);
    CHECK(first[1]=="200\t8000\t999999\t300\tmenu\t8000\tok\t-0.5\t0.25\t1\t-1\t1\t0\t1\t0\t1\t0\t0\t0\t0\t0\t0\t0\t0\t0");
    lose=true;tick();CHECK(r.rows==1 && polls==2);
    lose=false;focused=true;
    fake.a.active=0;tick();fake.a.active=1;
    fake.count=0;tick();fake.count=1;
    fake.left.mode=5;tick();fake.left.mode=6;
    for(unsigned i=0;i<4;++i){++f.core;tick();}
    auto eight=lines(folder);
    CHECK(eight.size()==9 && eight[2].find("\tpartial\t")!=std::string::npos);
    CHECK(eight[3].ends_with("no_device"+std::string(18,'\t')));
    CHECK(eight[4].find("\tother_mode\t\t\t1\t-1\t1\t0\t1\t")!=std::string::npos);
    CHECK(r.counts[Partial]==1 && r.counts[NoDevice]==1 && r.counts[OtherMode]==1 && r.counts[Ok]==5);
    auto before=polls;
    elapsed=300000;tick();CHECK(polls==before); // Reached deadline after Present timestamp.
    f.ms=elapsed;tick();CHECK(r.closed && r.rows==8 && polls==before);
    f.combat=true;f.phaseStart=f.ms=elapsed=310000;tick();CHECK(r.rows==1 && r.combat);
    f.ms=elapsed=489999;tick();CHECK(r.rows==2);
    f.ms=elapsed=490000;tick();CHECK(r.closed && r.rows==2 && polls==before+2);
    r.stop(report);CHECK(reports && !r.failed);
    auto all=lines(folder);
    CHECK(all.size()==11 && all[9].find("\tcombat\t0\tok\t")!=std::string::npos);
    for(auto& line:all){
        CHECK(std::count(line.begin(),line.end(),'\t')==24);
        CHECK(line.find("1234567898")==std::string::npos);
    }
    Recorder conflict{};
    f.combat=false;f.phaseStart=0;f.ms=elapsed=8100;
    conflict.tick(folder,f,[&](Sample& value){++polls;return api.read(value);},[]{return true;},report);
    CHECK(conflict.failed && polls==before+2 && lines(folder)==all);
    std::puts("PASS 25 TSV fields, QPC, R3/RB/A, both sticks, live flush, focus, 300s + late 180s, no ID or overwrite");
}
