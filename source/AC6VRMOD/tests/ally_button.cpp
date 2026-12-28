// IFF OVERRIDE (docs/ally_lock.md): the button in the stripes, the switch behind it, the words of the display and of the alert.
#include "ally_button.hpp"
#include "ally_lock.hpp"
#include "ally_notice.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"ally_button line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
#pragma comment(lib,"gdi32")
#pragma comment(lib,"d3d12")
#pragma comment(lib,"d3dcompiler")
namespace ervr {
void Log(LogLevel,const char* text,...){std::fprintf(stderr,"%s\n",text);}
}
using namespace ac6;
using B=AllyButton;
namespace {
constexpr float dt=1/90.f,deep=.0165f;     // the finger goes on when the cap has stopped
struct Rig {
    B button;
    allylock::Board board;
    GlovePose raw[2]{},shown[2]{};
    int pushes{};
    // The fingertip `depth` metres past the face of the cap, `side` metres to the right of its middle.
    void at(int hand,float depth,float side=0,float index=.15f){
        auto& g=raw[hand];
        g={};
        g.visible=true;g.index=index;
        g.basis.position=minus(plus(plus(B::face,scale(B::push,depth)),{side,0,0}),Ignition::fingertip(g,hand));
    }
    void away(int hand){raw[hand]={};}
    bool frame(bool live=true){
        shown[0]=raw[0];shown[1]=raw[1];
        const bool hit=button.update(shown,dt,live);
        if(hit){++pushes;board.press();}
        button.show(dt,board.view().on);
        return hit;
    }
    // From outside down to the stop and back, at 0.3 m/s.
    void push(int hand,bool live=true){
        for(float z=-.06f;z<=deep;z+=.0033f){at(hand,z);frame(live);}
        for(float z=deep;z>=-.06f;z-=.0033f){at(hand,z);frame(live);}
        away(hand);frame(live);
    }
    void wait(int frames){for(int i=0;i<frames;++i) frame();}
};

void twice(){
    // Pushed: the switch, the lamp and the display. Pushed again: all three back, and the friend is no target any more.
    for(int hand=0;hand<2;++hand){
        Rig r;
        r.frame();
        CHECK(r.button.packed()==0 && !r.board.view().on);
        r.push(hand);
        CHECK(r.pushes==1 && r.board.on() && r.board.view().turn==1);
        r.wait(30);
        CHECK(r.button.field==1 && r.button.travel==0 && r.button.packed()==255);
        r.board.locked(true);
        CHECK(r.board.view().ally);
        // The very frame of the second push.
        float z=-.06f;
        for(;r.pushes<2 && z<.03f;z+=.0033f){r.at(hand,z);r.frame();}
        CHECK(r.pushes==2 && r.button.by==hand);
        const auto v=r.board.view();
        CHECK(!v.on && !v.ally && v.turn==2);
        CHECK(r.button.field<1);                                   // the lamp and the display have begun to go in the same frame
        for(int i=0;i<9;++i) r.frame();                            // and are gone after a tenth of a second
        CHECK(r.button.field==0 && r.pushes==2);
        r.away(hand);r.frame();
        CHECK(r.button.packed()==0);                               // to the shader nothing has ever happened
        r.push(hand);
        CHECK(r.pushes==3 && r.board.on());
        // The co-op takes the switch back (sortie, shutdown): lamp and display follow without a push.
        r.board.off();
        r.wait(10);
        CHECK(r.button.packed()==0 && r.pushes==3);
    }
}
void careful(){
    Rig r;
    r.frame();
    // Held down for a second: one push. Trembling at the bottom: still one.
    for(float z=-.06f;z<=deep;z+=.0033f){r.at(0,z);r.frame();}
    for(int i=0;i<90;++i){r.at(0,deep+(i&1?.002f:-.002f));r.frame();}
    CHECK(r.pushes==1 && r.button.travel>.5f && r.button.packed()>=255);
    r.away(0);r.wait(3);
    CHECK(r.pushes==1);
    // Brushing past from the side, at the height of the cap and pressed in.
    for(float depth:{-.003f,.002f,.012f}){
        for(float x=-.08f;x<=.08f;x+=.004f){r.at(1,depth,x);r.frame();}
        r.away(1);r.wait(3);
    }
    CHECK(r.pushes==1);
    // Out of the panel, from behind.
    for(float z=.05f;z>=-.06f;z-=.0033f){r.at(1,z);r.frame();}
    r.away(1);r.wait(3);
    CHECK(r.pushes==1);
    // Both hands at once: one push.
    for(float z=-.06f;z<=deep;z+=.0033f){r.at(0,z);r.at(1,z,.004f);r.frame();}
    r.away(0);r.away(1);r.wait(3);
    CHECK(r.pushes==2);
    r.pushes=1;r.board.press();
    // A fist, or a hand that is not there.
    for(float z=-.06f;z<=deep;z+=.0033f){r.at(0,z,0,.9f);r.frame();}
    r.away(0);r.wait(3);
    CHECK(r.pushes==1);
    // Before the start, down, in the menu: dead.
    r.push(0,false);
    CHECK(r.pushes==1 && r.button.travel==0 && !r.button.hover);
    // A finger that is on it when the controls come alive does not count before it has been away.
    for(int i=0;i<5;++i){r.at(0,.003f);r.frame(false);}
    for(float z=.003f;z<=deep;z+=.0016f){r.at(0,z);r.frame();}
    CHECK(r.pushes==1);
    r.away(0);r.wait(2);
    r.push(0);
    CHECK(r.pushes==2);
    // The finger in the picture stays on the cap: never more than 9 mm sideways, and the depth is that of the cap.
    for(float z=-.06f;z<=.03f;z+=.002f){
        r.at(0,z,.010f);r.frame();
        const Vec d=r.button.aside(0);
        const auto t=r.button.touch(0);
        CHECK(dot(d,d)<=.00901f*.00901f && d.x<=0 && std::abs(dot(d,B::push))<1e-6f && t.on==(z>=0));
        CHECK(!t.on || std::abs(dot(minus(t.face,B::face),B::push)-B::cap*r.button.travel)<1e-6f);
    }
}
// A quick stab counts as a slow push does, wherever the pictures catch the finger: up to 2.5 m/s, at 72 and at 90 pictures a second.
void quick(){
    for(float rate:{72.f,90.f}) for(float speed=.2f;speed<=2.51f;speed+=.1f) for(int phase=0;phase<8;++phase){
        Rig r;
        r.frame();
        for(float z=-.10f+speed/rate*float(phase)/8;z<deep;z+=speed/rate){r.at(0,z);r.frame();}
        for(int i=0;i<3;++i){r.at(0,deep);r.frame();}
        for(float z=deep;z>-.10f;z-=speed/rate){r.at(0,z);r.frame();}
        r.away(0);r.wait(2);
        CHECK(r.pushes==1);
    }
}
void trial(){
    AllyTrial t;
    for(int i=0;i<2000;++i) CHECK(t.step(dt,true)==AllyTrial::None);   // off as shipped
    t.wanted=true;
    int push=0,warn=0;
    for(int i=0;i<300;++i) CHECK(t.step(dt,false)==AllyTrial::None);
    for(int i=0;i<3000;++i){const auto a=t.step(dt,true);push+=a==AllyTrial::Push;warn+=a==AllyTrial::Warn;}
    CHECK(push==2 && warn==1);
}
void warning(){
    allylock::Board b;
    using ns=long long;
    const ns t=1'000'000'000'000;
    CHECK(b.view(t).left==0 && !b.view(t).warning);
    b.warn(L"RAVEN",t);
    CHECK(b.view(t).left==5 && b.view(t).name==L"RAVEN" && b.view(t).warning==1 && !b.view(t).on);
    CHECK(b.view(t+4'900'000'000).left>.09f && b.view(t+5'000'000'000).left==0);
}
// The words as the shaders spell them.
std::string spelled(std::string_view shader,const char* table){
    constexpr std::string_view alphabet="STANDBYREOLICFPGHMUWKVX";
    auto at=shader.find(table);
    CHECK(at!=std::string_view::npos);
    at=shader.find('{',at);
    const auto end=shader.find("};",at);
    std::string out;
    int number=-1;
    bool remark=false;
    for(;at<=end;++at){
        const char c=shader[at];
        if(c=='/') remark=true;
        if(c=='\n') remark=false;
        if(remark) continue;
        if(c>='0' && c<='9'){number=(number<0?0:number*10)+c-'0';continue;}
        if(number<0) continue;
        CHECK(number==99 || number<int(alphabet.size()));
        out+=number==99?' ':alphabet[size_t(number)];
        number=-1;
    }
    return out;
}
void words(){
    const auto panel=spelled(allyPanelShader,"uint allyText[");
    CHECK(panel=="IFFOVERRIDEOVRDSYSTEMMUTEFRIENDLY LOCK ENABLEDFIRE"
                 "ACTUATORCOOLANTEN SUPPLYDROPPULLPUSHLATCHTO RELTO LOCKHOLD");
    const auto alert=spelled(allyAlertShader,"uint alertText[");
    CHECK(alert=="WARNINGFRIENDLY PROTECTION LOSTIFF OVERRIDE");
    // The name of the pilot, in either script, fits its picture; no name at all has words, too.
    for(const wchar_t* name:{L"RAVEN",L"\u30ec\u30a4\u30f4\u30f3 621",L"",L"WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW"}){
        float width=0;
        const auto ink=AllyWords::draw(name,width);
        CHECK(ink.size()==size_t(AllyWords::w)*AllyWords::h && width>20 && width<=AllyWords::w);
        CHECK(std::count_if(ink.begin(),ink.end(),[](unsigned char c){return c>200;})>300);
    }
    // Both shaders compile.
    const auto text=AllyNotice::source();
    for(auto [entry,target]:{std::pair{"alertVs","vs_5_0"},std::pair{"alertPs","ps_5_0"}}){
        Microsoft::WRL::ComPtr<ID3DBlob> code,error;
        const auto hr=D3DCompile(text.data(),text.size(),"alert",nullptr,nullptr,entry,target,0,0,&code,&error);
        if(FAILED(hr) && error) std::fprintf(stderr,"%s\n",static_cast<char*>(error->GetBufferPointer()));
        CHECK(SUCCEEDED(hr));
    }
}
}
// Warnings on top of each other, as somebody makes them who pushes over and over: the plate opens once.
static void steady(){
    allylock::Board b;
    AllyStand s;
    const float whole=allylock::Board::kStands*1e-9f;
    int opened=0;
    float last=0;
    for(int frame=0;frame<90*12;++frame){
        const auto ns=std::int64_t(frame)*1'000'000'000/90+1;
        if(frame<90*3 && frame%27==0) b.warn(frame%2?L"RAVEN":L"RUSTY",ns);            // every .3 s for 3 s
        const bool was=s.open;
        s.step(1.f/90,b.view(ns).left>0);
        opened+=s.open && !was;
        if(s.open && was) CHECK(s.age>last && s.age<last+.02f);
        last=s.age;
        CHECK(s.open==(frame/90.f<2.7f+whole-.001f) || std::abs(frame/90.f-2.7f-whole)<.02f);
    }
    CHECK(opened==1);
    // Something else had its place meanwhile (the notice of a lost host): it opens from its beginning when it can be seen again.
    s.step(1.f/90,true);s.step(1.f,true);
    CHECK(s.age==1.f);
    s.step(1.f/90,false);s.step(1.f/90,true);
    CHECK(s.open && s.age==0);
}
int main(){
    steady();
    twice();quick();
    careful();trial();warning();words();
    std::puts("ally_button ok");
}
