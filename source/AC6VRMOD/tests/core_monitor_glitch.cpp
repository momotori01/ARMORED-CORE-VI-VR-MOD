// The value a heavy hit gives to the monitor pass, and its two settings.
#include "monitor_glitch.hpp"
#include "monitor_turn.hpp"
#include <cstdio>
#include <cwchar>
#include <limits>
using namespace ac6;
#define REQUIRE(c) do{if(!(c)){std::printf("line %d: %s\n",__LINE__,#c);return 1;}}while(0)
int main(){
    constexpr std::int64_t s=1'000'000'000;
    const auto nan=std::numeric_limits<float>::quiet_NaN(),inf=std::numeric_limits<float>::infinity();
    auto g=MonitorGlitch::at(.8f,100*s,99*s,7);
    REQUIRE(g.level==.8f && g.seconds==1 && g.seed==7);
    REQUIRE(MonitorGlitch::at(4,100*s,99*s,7).level==1);
    REQUIRE(MonitorGlitch::at(.8f,100*s,100*s,2051).seed==3);
    for(float bad:{0.f,-1.f,nan,inf}) REQUIRE(MonitorGlitch::at(bad,100*s,99*s,1).level==0);
    REQUIRE(MonitorGlitch::at(1,99*s,100*s,1).level==0);   // from the future
    REQUIRE(MonitorGlitch::at(1,0,0,1).level==0 && MonitorGlitch::at(1,100*s,0,1).level==0);
    REQUIRE(MonitorGlitch::at(1,1000*s,s,1).level==0);     // a stale start
    REQUIRE(MonitorGlitch::at(1,100*s,99*s,1,0).level==0 && MonitorGlitch::at(1,100*s,99*s,1,nan).level==0);
    const auto normal=MonitorSettings::parse(nullptr,nullptr);
    REQUIRE(normal.gain==1 && normal.seams==0 && normal.byCore && normal.width==100);
    REQUIRE(MonitorSettings::parse(L"0",L"1").gain==0 && MonitorSettings::parse(L"0",L"1").seams==1);
    REQUIRE(MonitorSettings::parse(L"1",L"3").gain==.45f && MonitorSettings::parse(L"1",L"3").seams==3);
    // The older "m" (one width for all, divided by the core) is the default now.
    REQUIRE(MonitorSettings::parse(L"2",L"m").byCore && MonitorSettings::parse(L"2",L"m",L"80").style(8070)==normal.style(8070)+256*80);
    REQUIRE(MonitorSettings::parse(L"2",L"4").seams==0 && MonitorSettings::parse(L"2",L"cc").seams==0);
    REQUIRE(MonitorSettings::parse(L"2",L"9").gain==1 && MonitorSettings::parse(L"2",L"9").seams==0);
    for(const wchar_t* odd:{L"",L"9",L"cc",L"x"}) REQUIRE(MonitorSettings::parse(L"2",odd).byCore);
    for(const wchar_t* one:{L"0",L"1",L"2",L"3"}) REQUIRE(!MonitorSettings::parse(L"2",one).byCore);
    // The environment, as the headset and the garage pictures read it.
    const auto env=[](const wchar_t* glitch,const wchar_t* lines,const wchar_t* width){
        return MonitorSettings::from([&](const wchar_t* name,wchar_t* to,unsigned room)->unsigned{
            const wchar_t* text=!std::wcscmp(name,L"AC6VR_MONITOR_GLITCH")?glitch:
                                !std::wcscmp(name,L"AC6VR_PANEL_LINES")?lines:
                                !std::wcscmp(name,L"AC6VR_PANEL_WIDTH")?width:nullptr;
            const unsigned length=text?unsigned(std::wcslen(text)):0;
            for(unsigned i=0;i<room;++i) to[i]=i<length?text[i]:L'\0';
            return length<room?length:length+1; // too long: what it needs, no end mark
        });
    };
    const auto plain=env(nullptr,nullptr,nullptr);
    REQUIRE(plain.gain==1 && plain.style(8070)==MonitorSettings{}.style(8070) && plain.style(8070)!=0);
    REQUIRE(env(L"1",L"0",nullptr).style(8070)==0 && env(L"1",L"0",nullptr).gain==.45f);
    REQUIRE(env(nullptr,L"0",L"80").style(8070)==256*80 && env(nullptr,L"3",nullptr).style(8070)==96);
    REQUIRE(env(L"0000",L"000",L"12345678901").style(8070)==plain.style(8070) && env(L"0000",L"000",nullptr).gain==1);
    REQUIRE(MonitorSettings::parse(L"",L"33").gain==1 && MonitorSettings::parse(L"x",L"33").seams==0);
    const auto wide=[](const wchar_t* w){return MonitorSettings::parse(L"2",L"c",w).width;};
    REQUIRE(wide(nullptr)==100 && wide(L"")==100 && wide(L"50")==50 && wide(L"85")==85 && wide(L"200")==200);
    for(const wchar_t* bad:{L"49",L"201",L"0",L"-80",L"80%",L"8x",L"99999999999999999999",L" 80"}) REQUIRE(wide(bad)==100);
    // The earlier monitor in turn with this one (measurements).
    bool turns=false;
    REQUIRE(MonitorTurn::wish(L"a:C:\\x y.hlsl",turns)==L"C:\\x y.hlsl" && turns);
    REQUIRE(MonitorTurn::wish(L"1:x",turns)==L"x" && !turns);
    for(const wchar_t* bad:{L"",L"a",L"0:x",L"x.hlsl",L"C:\\x"}) REQUIRE(MonitorTurn::wish(bad,turns).empty());
    REQUIRE(MonitorTurn::wish(nullptr,turns).empty() && !turns);
    MonitorTurn turn;
    REQUIRE(!turn.step(0,false) && !turn.step(3000,false) && !turn.earlier); // not there: always this version
    turn.text="old";
    REQUIRE(turn.in("a new b","new")=="a old b" && turn.in("a b","new").empty() && turn.in("a b","").empty());
    turn.ready=turn.turns=true;
    REQUIRE(!turn.step(0,true) && !turn.earlier);                          // the monitor is coming up
    REQUIRE(turn.step(0,false) && turn.earlier && !turn.step(2999,false) && turn.earlier);
    REQUIRE(turn.step(3000,false) && !turn.earlier && turn.step(6000,false) && turn.earlier);
    REQUIRE(turn.step(6100,true) && !turn.earlier);
    turn.turns=false;
    REQUIRE(turn.step(3000,false) && turn.earlier && !turn.step(9000,false) && turn.earlier);
    turn.ready=false;
    REQUIRE(turn.step(0,false) && !turn.earlier);
    std::puts("monitor glitch ok");
}
