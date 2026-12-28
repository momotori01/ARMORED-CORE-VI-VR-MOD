// What the centre display says while the AC is down (panel_reboot.hpp), and that the shader writes the same words.
#include "panel_reboot.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"%s(%d): %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using namespace ac6;
int main(){
    using P=RebootPanel;
    constexpr float dt=1/90.f;
    P p;
    const auto step=[&](bool lit,bool active,float progress,bool ready=false,bool queued=false,bool switches=true){return p.step({lit,active,ready,queued,progress,switches},dt);};
    CHECK(step(false,false,0)==P::None && step(false,true,.4f)==P::None && step(false,true,1,true)==P::None);
    p={};
    CHECK(step(true,false,0)==P::Down);                       // alone
    CHECK(step(true,true,0)==P::Waiting);
    float m=0;
    for(int i=0;i<450;++i){m+=dt/10;CHECK(step(true,true,m)==P::Filling);}
    for(int i=0;i<20;++i) CHECK(step(true,true,m)==P::Filling);   // the meter runs at the game's rate, the display faster
    for(int i=0;i<200;++i){m-=dt/10;CHECK(step(true,true,m)==P::Draining);}
    for(int i=0;i<60;++i){(void)step(true,true,m);}
    CHECK(step(true,true,m)==P::Draining);
    while(m>0){m=std::max(0.f,m-dt/10);(void)step(true,true,m);}
    CHECK(step(true,true,0)==P::Waiting);
    CHECK(step(true,true,1,true)==P::Ready && step(true,true,1,true,true)==P::Rebooting);
    CHECK(step(true,true,1,true,false,false)==P::ReadySwitches && step(true,true,1,true)==P::Ready);   // the last switch goes up
    CHECK(step(true,true,std::nanf(""))==P::Waiting);
    // The pilot's own REBOOT: the same bar and the same end, and not a word of allies, from the first picture on.
    for(const float at:{0.f,.1f,.1f,.99f}) CHECK(p.step({true,true,false,false,at,true,true},dt)==P::Charging);
    CHECK(p.step({false,true,false,false,0,true,true},dt)==P::None && p.step({true,true,true,false,1,true,true},dt)==P::Ready);
    CHECK(std::string(P::line(P::Charging))==P::line(P::Filling) && !*P::below(P::Charging));
    // The shader's table against line() and below().
    const std::string s=panelRebootShader;
    CHECK(s.find("bool own=shown=="+std::to_string(int(P::Charging))+"u;")!=s.npos && s.find("if(shown=="+std::to_string(int(P::Filling))+"u && !own) below=")!=s.npos);
    const std::string alphabet="STANDBYREOLICFPGHMUWK";
    std::vector<int> ids;
    auto at=s.find("rebootText[");
    CHECK(at!=s.npos);
    const int size=std::atoi(s.c_str()+at+11);
    at=s.find('{',at);
    for(const auto end=s.find("};",at);at<end;){
        if(s[at]=='/'){at=s.find('\n',at);continue;}
        if(s[at]>='0' && s[at]<='9'){ids.push_back(std::atoi(s.c_str()+at));while(s[at]>='0' && s[at]<='9') ++at;continue;}
        ++at;
    }
    CHECK(int(ids.size())==size);
    std::string text;
    for(const int id:ids) text+=id==99?' ':alphabet[size_t(id)];
    struct Row {int shown;bool below;int first,count;};
    for(const Row r:{Row{P::Down,false,0,11},{P::Waiting,false,0,11},{P::Waiting,true,11,16},{P::Filling,false,27,14},{P::Draining,false,27,14},
                     {P::Filling,true,42,13},{P::Draining,true,55,17},{P::Ready,false,72,12},{P::Ready,true,84,14},{P::Rebooting,false,98,9},
                     {P::ReadySwitches,false,72,12},{P::ReadySwitches,true,107,16}}){
        const std::string want=r.below?P::below(r.shown):P::line(r.shown);
        CHECK(text.substr(size_t(r.first),size_t(r.count))==want);
        CHECK(s.find(std::to_string(r.first)+"u")!=s.npos);
    }
    CHECK(std::string(P::line(P::Restarted))=="READY" && !*P::line(P::None) && !*P::below(P::Down));
    // Without the cabin.
    RebootNotice n;
    const auto note=[&](bool active,float progress,bool ready=false,bool queued=false){return n.step({false,active,ready,queued,progress},dt);};
    CHECK(note(false,0).line.empty() && note(true,0).line==L"SYSTEM DOWN" && note(true,.435f).line==L"REBOOT STANDBY 43%");
    CHECK(note(true,.42f).shown==P::Draining && note(true,1,true).line==L"REBOOT READY" && note(true,1,true,true).line==L"REBOOTING");
    int shown=0;
    for(int i=0;i<400;++i) shown+=note(false,0).line==L"READY";
    CHECK(shown>=224 && shown<=227);
    // The mission failed instead: nobody took the restart on.
    CHECK(note(true,.5f).shown==P::Filling && note(false,0).line.empty());
    std::puts("PASS words of a downed AC");
}
