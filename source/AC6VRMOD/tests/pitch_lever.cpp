// PITCH LOCK, the lever that was HOOK (pitch_lever.hpp, docs/cabin_functions.md): held and moved, let go on the way, left alone, where it
// stands, its line. Which hand takes it is tested with grip_pick.hpp.
//   pitch_lever_test [cockpit.ac6mesh]
#include "pitch_lever.hpp"
#include "option_pad.hpp"
#include "option_words.hpp"
#include "panel_buttons.hpp"
#include "pause_settings.hpp"
#include "view_choice.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"pitch_lever line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace ervr {
void Log(LogLevel,const char* text,...){std::fprintf(stderr,"%s\n",text);}
}
using namespace ac6;
using L=PitchLever;
namespace {
struct Rig {
    L lever;
    float dt=1/90.f;
    bool setting=true,live=true;
    int holder=-1;
    Vec at=plus(L::hinge,plus(scale(L::up,-.02f),scale(L::out,.13f)));  // the palm of a hand on the grip
    int count=0,clicks=0,hand=-1;
    bool first=true;        // it is there at once, as it was left
    // One pair of pictures, and the add-on after it.
    bool frame(){
        const float before=lever.angle();
        const bool was=lever.locked;
        lever.update(holder,at,dt,live,setting);
        const float now=lever.angle();
        CHECK(now>=0 && now<=L::over && (first || std::abs(now-before)<=L::over*dt/.06f+.032f));
        first=false;
        CHECK(lever.lamp()==(lever.locked?1.f:0.f));
        clicks+=lever.by>=0;
        const int put=lever.take();
        CHECK(lever.take()==-1);
        if(put<0) return false;
        // It has changed at an end, at the one that it says, and it has clicked there.
        CHECK((put==1)!=was && lever.locked==(put==1) && lever.by>=0 && now==(put?0.f:L::over));
        setting=put==1;hand=lever.by;++count;
        return true;
    }
    void rest(float seconds){for(float t=0;t<seconds;t+=dt) frame();}
    // A hand closes on it: in that picture it is where it is, and it moves from the next one on.
    void grab(int h){holder=h;frame();}
    // The hand goes so far in a straight line, metres, at so many metres a second.
    void go(Vec d,float speed){
        const Vec from=at;
        const int n=std::max(1,int(std::ceil(std::sqrt(dot(d,d))/(speed*dt))));
        for(int k=1;k<=n;++k){at=plus(from,scale(d,float(k)/float(n)));frame();}
    }
    void along(float metres,float speed){go(scale(L::up,metres),speed);}
    bool ends() const {return lever.angle()==0 || lever.angle()==L::over;}
};
constexpr float travel=L::over*L::face;     // of a hand along the panel, end to end
void moves(){
    for(int hz:{45,60,72,90,120,144}) for(float speed:{.03f,.1f,.4f,1.f,2.f}) for(int h:{0,1}) for(float aside:{-.03f,0.f,.03f}) for(float away:{.10f,.13f,.18f}){
        Rig r;
        r.dt=1.f/hz;
        r.at=plus(L::hinge,plus(Vec{aside,0,0},plus(scale(L::up,aside),scale(L::out,away))));
        r.rest(.1f);
        r.grab(h);
        r.rest(.1f);
        CHECK(!r.count && !r.clicks && r.lever.angle()==0);            // taken, no more
        for(int round=0;round<2;++round){
            const int before=r.count,clicks=r.clicks;
            r.along(travel+.004f,speed);r.rest(.1f);
            CHECK(r.count==before+1 && r.clicks==clicks+1 && !r.setting && r.hand==h && r.lever.angle()==L::over && r.lever.lamp()==0);
            r.along(.08f,speed);                                        // the end holds
            CHECK(r.count==before+1 && r.clicks==clicks+1 && r.lever.angle()==L::over);
            r.along(-travel-.004f,speed);r.rest(.1f);                   // and nothing of that has to be taken back first
            CHECK(r.count==before+2 && r.clicks==clicks+2 && r.setting && r.lever.angle()==0 && r.lever.lamp()==1);
            r.along(-.05f,speed);
            CHECK(r.count==before+2 && r.clicks==clicks+2);
        }
    }
    // It goes with the hand, in the room straight up as well, and nothing has changed before the end.
    for(int h:{0,1}) for(const Vec d:{scale(L::up,.5f*travel),Vec{0,.5f*travel/.74172f,0}}){
        Rig r;
        r.rest(.1f);r.grab(h);
        r.go(d,.1f);r.rest(.1f);
        CHECK(std::abs(r.lever.angle()-.5f*L::over)<.002f && !r.count && !r.clicks && r.setting && r.lever.lamp()==1);
        r.rest(2);
        CHECK(std::abs(r.lever.angle()-.5f*L::over)<.002f && !r.count);
        r.go(scale(d,-1),.1f);r.rest(.1f);
        CHECK(r.lever.angle()==0 && !r.count && r.clicks==1 && r.setting);     // back where it was: felt, and nothing changed
    }
    // A hand that trembles at an end or on the way, and one that goes to the side or away from the panel.
    Rig r;
    r.rest(.1f);r.grab(1);
    for(int n=0;n<200;++n) r.along(n&1?-.004f:.004f,.2f);
    CHECK(r.lever.angle()==0 && !r.clicks);
    r.go({.10f,0,0},.5f);r.go(scale(L::out,.10f),.5f);
    CHECK(r.lever.angle()==0 && !r.clicks);
    std::puts("PASS held: both hands, .03 to 2 m/s, 45 to 144 Hz: with the hand, a click at the ends, changed once and only there");
}
void letgo(){
    // On the way, by an open hand, a lost one, a pause, a bad number: on to the nearer end within .1 s, and never between the ends.
    enum How {open,pause,bad};
    for(const bool locked:{true,false}) for(float part:{.25f,.4f,.47f,.53f,.6f,.8f}) for(int hz:{45,90,144}) for(How how:{open,pause,bad}){
        Rig r;
        r.dt=1.f/hz;r.setting=locked;
        r.rest(.1f);r.grab(1);
        r.along((locked?1:-1)*part*travel,.2f);r.rest(.05f);
        CHECK(!r.count && !r.ends());
        if(how==open) r.holder=-1;
        if(how==pause) r.live=false;
        if(how==bad) r.at.y=std::numeric_limits<float>::quiet_NaN();
        const bool over=part>.5f;
        for(int n=0;!r.ends() && n<20;++n) r.frame();
        CHECK(r.count==(over?1:0) && r.clicks==1 && r.setting==(over?!locked:locked) && r.lever.angle()==(r.setting?0.f:L::over));
        r.rest(1);
        CHECK(r.clicks==1 && r.count==(over?1:0));
        CHECK(!over || r.hand==1);
    }
    // A hand that comes back somewhere else goes on from where the lever is by then. The tracking that jumps moves nothing.
    Rig r;
    r.rest(.1f);r.grab(0);r.along(.4f*travel,.3f);
    CHECK(!r.count && !r.ends());
    r.holder=-1;r.rest(.2f);
    r.at=plus(r.at,Vec{0,.06f,.02f});r.holder=0;r.rest(.2f);
    CHECK(r.lever.angle()==0 && !r.count);
    r.at=plus(r.at,Vec{0,.25f,0});r.rest(.2f);
    CHECK(r.lever.angle()==0 && !r.count);
    r.along(.4f*travel,.3f);r.holder=1;r.at=plus(r.at,Vec{0,.10f,0});r.rest(.1f);
    CHECK(!r.count && !r.ends());
    std::puts("PASS let go: open, lost, a pause: on to the nearer end, changed only if that is the other one");
}
void untouched(){
    // Nobody holds it: whatever a hand does in front of it, on it or through it.
    for(const bool locked:{true,false}) for(int none:{-1,2}){
        Rig r;
        r.setting=locked;r.holder=none;r.rest(.1f);
        const Vec home=r.at;
        for(float speed:{.1f,.5f,2.f}) for(const Vec d:{scale(L::up,.12f),scale(L::up,-.12f),scale(L::out,-.15f),Vec{.1f,0,0},Vec{0,.1f,0}}){
            r.at=home;r.go(d,speed);r.go(scale(d,-1),speed);
            CHECK(!r.count && !r.clicks && r.lever.angle()==(locked?0.f:L::over));
        }
    }
    std::puts("PASS left alone: a hand that does not hold it moves nothing");
}
void stands(){
    // As the setting does, whoever has changed it, and from the first picture on without going over.
    Rig r;
    r.setting=false;r.live=false;
    r.frame();
    CHECK(r.lever.angle()==L::over && r.lever.lamp()==0);
    r.setting=true;r.rest(.1f);
    CHECK(r.lever.angle()==0 && r.lever.lamp()==1 && !r.count);
    CHECK(L{}.angle()==0 && L{}.lamp()==1);
    // Changed by somebody else, also while a hand is on it: it goes there, without a click.
    for(const int h:{-1,1}){
        Rig q;
        q.rest(.1f);q.holder=h;q.rest(.1f);
        q.setting=false;q.rest(.1f);
        CHECK(q.lever.angle()==L::over && q.lever.lamp()==0 && !q.count && !q.clicks);
        q.setting=true;q.rest(.1f);
        CHECK(q.lever.angle()==0 && !q.count && !q.clicks);
    }
    // On at the first start (186): down from the first picture on, lit, and without a click. Who has chosen off finds it up and dark. Kept in the file, and not among what RST puts back.
    CHECK(viewchoice::get(viewchoice::PitchLock)==1);
    for(const int kept:{1,0}) for(const float dt:{1/90.f,0.f,.5f}){
        viewchoice::choose(viewchoice::PitchLock,kept);
        L first;
        first.update(-1,{},dt,true,viewchoice::get(viewchoice::PitchLock)==1);
        CHECK(first.angle()==(kept?0:L::over) && first.lamp()==float(kept) && first.by<0 && first.take()<0);
    }
    viewchoice::choose(viewchoice::PitchLock,1);
    CHECK(options::choiceOf(options::PitchLock)==viewchoice::PitchLock && std::string(options::name(options::PitchLock))=="PITCH_LOCK");
    CHECK(std::find(options::kPad.begin(),options::kPad.end(),options::PitchLock)==options::kPad.end());
    // Its line on the centre display: there, and with room between the name and the value.
    for(const bool ja:{false,true}) for(int on:{0,1}){
        const auto t=options::told(options::PitchLock,on,ja);
        CHECK(bool(t) && t.count==2 && t.at==on);
        if(ja) CHECK(t.what==L"ピッチロック" && t.value==(on?L"入":L"切"));
        else for(const auto line:{t.code,t.what,t.value}) for(const wchar_t c:line) CHECK(OptionWords::Letters::find(c)>-2);
        std::wstring text=std::wstring(t.code)+L'\n'+std::wstring(t.what)+L'\n'+std::wstring(t.value)+L'\n';
        text+=wchar_t(L'0'+t.count);
        text+=wchar_t(L'0'+t.at);
        float say[2]{-1,-1};
        CHECK(OptionWords::draw(text,say).size()==size_t(OptionWords::w)*OptionWords::h && say[0]==2 && say[1]==float(on));
    }
    std::puts("PASS it stands as the setting does, on at the first start, and says what it did");
}
void asset(const char* file){
    std::ifstream in(file,std::ios::binary);
    char tag[8]{};
    unsigned n{};
    CHECK(in.read(tag,8) && in.read(reinterpret_cast<char*>(&n),4) && n==PurgeMount::stockVertices);
    std::vector<PurgeMount::Vertex> raw(n);
    CHECK(in.read(reinterpret_cast<char*>(raw.data()),std::streamsize(n*sizeof(raw[0]))));
    auto other=raw;
    other[3*34300+5].pos.x+=.02f;
    CHECK(!L::map(other) && other[3*34254].part==0);
    auto mapped=raw;
    CHECK(OptionPad::map(mapped) && PanelButtons::map(mapped) && L::map(mapped));
    int corners=0;
    float front=-1,left=1,right=-1;
    for(unsigned i=0;i<n;++i) if(mapped[i].part==float(L::part)){
        ++corners;
        CHECK(raw[i].part==0);
        front=std::max(front,dot(minus(raw[i].pos,L::hinge),L::out));
        left=std::min(left,raw[i].pos.x);right=std::max(right,raw[i].pos.x);
    }
    CHECK(corners==3*106 && std::abs(front-dot(minus(L{}.tip(),L::hinge),L::out))<.0003f);
    CHECK(std::abs(.5f*(left+right)-L::hinge.x)<.0004f && std::abs(.5f*(right-left)-L::half)<.0003f);
    std::puts("PASS CAB03: the lever, 106 triangles");
}
}
int main(int n,char** args){
    moves();
    letgo();
    untouched();
    stands();
    if(n>1) asset(args[1]);
}
