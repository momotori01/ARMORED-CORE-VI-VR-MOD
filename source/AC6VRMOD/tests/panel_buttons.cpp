// MUTE, SYSTEM and REBOOT on the left panel (docs/cabin_functions.md): the finger, the neighbours, the caps of the mesh.
// What they do in the cabin, the lamp and the ticks: deck_runtime. The voice behind MUTE: voice_lobby.
// panel_buttons_test [cockpit.ac6mesh]
#include "panel_buttons.hpp"
#include "cabin_eject.hpp"
#include "hand_stop.hpp"
#include "pilot.hpp"
#include "option_pad.hpp"
#include "ally_button.hpp"
#include "voice_panel.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>
#include <set>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"panel_buttons line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace ac6;
using P=PanelButtons;
namespace {
constexpr float deep=.0165f;     // the finger goes on when the cap has stopped
struct Rig {
    P b;
    GlovePose raw[2]{},shown[2]{};
    float dt=1/90.f;
    int count[P::Count]{},hand=-1;
    int sum() const {int n=0;for(int c:count) n+=c;return n;}
    static GlovePose at(Vec tip,int hand,float index=.15f){
        GlovePose g{};
        g.visible=true;g.index=index;
        g.basis.position=minus(tip,Ignition::fingertip(g,hand));
        return g;
    }
    void on(int h,int k,float depth,float side=0,float up=0,float index=.15f){
        raw[h]=at(plus(plus(plus(P::face(k),scale(P::push,depth)),{side,0,0}),scale(P::up,up)),h,index);
    }
    void frame(bool live=true){
        shown[0]=raw[0];shown[1]=raw[1];
        for(int k=0;k<P::Count;++k){
            const bool fired=b.update(k,shown,dt,live);
            CHECK(fired==(b.by[k]>=0));
            if(fired){++count[k];hand=b.by[k];}
        }
    }
    void push(int h,int k,float speed=.3f,float from=.05f,float side=0,float up=0){
        for(float z=-from;z<deep;z+=speed*dt){on(h,k,z,side,up);frame();}
        on(h,k,deep,side,up);frame();
        for(float z=deep;z>-from;z-=speed*dt){on(h,k,z,side,up);frame();}
        on(h,k,-from,side,up);frame();
    }
};
void presses(){
    for(int hz:{45,60,72,90,120,144}) for(float speed:{.1f,.3f,.6f}) for(int h:{0,1}) for(int k=0;k<P::Count;++k){
        Rig r;
        r.dt=1.f/hz;
        for(int n=1;n<=4;++n){r.push(h,k,speed);CHECK(r.count[k]==n && r.sum()==n && r.hand==h);}
        // Off the middle, as far as a fingertip that means this one.
        int n=4;
        for(auto [x,y]:{std::pair{.006f,0.f},{-.006f,0.f},{0.f,.006f},{.004f,-.005f}}){r.push(h,k,speed,.05f,x,y);CHECK(r.count[k]==++n);}
        CHECK(r.sum()==n);
    }
    for(int k=0;k<P::Count;++k){
        // Held down: once, however long. Half way and back: nothing.
        Rig r;
        r.on(0,k,-.05f);r.frame();r.on(0,k,-.01f);r.frame();
        for(int n=0;n<900;++n){r.on(0,k,deep);r.frame();}
        CHECK(r.count[k]==1 && r.b.travel[k]==1);
        for(int n=0;n<20;++n){r.on(0,k,n%2?.004f:deep);r.frame();}
        CHECK(r.count[k]==1);
        r=Rig{};
        r.on(0,k,-.05f);r.frame();
        for(int n=0;n<20;++n){r.on(0,k,n%2?.0025f:-.009f);r.frame();}
        CHECK(!r.count[k] && r.b.travel[k]<1);
    }
    std::puts("PASS all three, both hands, 45 to 144 Hz, once a full push");
}
void strays(){
    for(int k=0;k<P::Count;++k) for(int h:{0,1}){
        // Low over the panel from any side.
        for(float depth:{-.004f,.004f,.012f,deep}) for(int way=0;way<4;++way){
            Rig r;
            for(int n=0;n<=200;++n){
                const float s=-.1f+n*.001f;
                const Vec off=way==0?Vec{s,0,0}:way==1?Vec{-s,0,0}:scale(P::up,way==2?s:-s);
                r.raw[h]=Rig::at(plus(plus(P::face(k),off),scale(P::push,depth)),h);
                r.frame();
            }
            CHECK(!r.sum());
        }
        // From behind, a fist, two fingers, a pause in the middle, a hand that is lost.
        Rig r;
        for(float z=.08f;z>-.05f;z-=.002f){r.on(h,k,z);r.frame();}
        for(float z=-.05f;z<deep;z+=.003f){r.on(h,k,z,0,0,1);r.frame();}
        CHECK(!r.count[k]);
        r=Rig{};
        // Both hands on it: one push.
        for(float z=-.05f;z<deep;z+=.003f){r.on(0,k,z);r.on(1,k,z-.006f,.004f);r.frame();}
        for(int n=0;n<20;++n) r.frame();
        CHECK(r.count[k]==1 && r.hand==0);
        r=Rig{};
        for(float z=-.05f;z<.003f;z+=.003f){r.on(h,k,z);r.frame();}
        r.frame(false);
        CHECK(!r.b.travel[k]);
        for(int n=0;n<20;++n){r.on(h,k,deep);r.frame();}
        CHECK(!r.count[k]);
        r=Rig{};
        for(float z=-.05f;z<.003f;z+=.003f){r.on(h,k,z);r.frame();}
        r.raw[h]={};r.frame();
        for(int n=0;n<20;++n){r.on(h,k,deep);r.frame();}
        CHECK(!r.count[k]);
    }
    std::puts("PASS strays: sideways, from behind, two fingers, a fist, a pause, a lost hand");
}
// A hand turned as a pilot's may be when it points at the panel. Row by row the axes of the seat.
void turn(GlovePose& g,float yaw,float pitch,float roll){
    const float d=.0174533f,cy=std::cos(yaw*d),sy=std::sin(yaw*d),cp=std::cos(pitch*d),sp=std::sin(pitch*d),cr=std::cos(roll*d),sr=std::sin(roll*d);
    const Vec f{sy*cp,sp,cy*cp},side{cy,0,-sy},over{-sy*sp,cp,-cy*sp};
    g.basis.forward=f;
    g.basis.right=plus(scale(side,cr),scale(over,sr));
    g.basis.up=minus(scale(over,cr),scale(side,sr));
}
void neighbours(){
    // A finger that works OVRD, the VOL knob or COM never touches one of these.
    for(const Vec other:{AllyButton::face,VoicePanel::knob,VoicePanel{}.tip()}) for(int h:{0,1}) for(float side:{-.01f,0.f,.01f}) for(float up:{-.01f,0.f,.01f}){
        Rig r;
        for(float z=-.06f;z<.03f;z+=.002f){r.raw[h]=Rig::at(plus(plus(plus(other,scale(P::push,z)),{side,0,0}),scale(P::up,up)),h);r.frame();}
        CHECK(!r.sum());
    }
    // And a push here does nothing to those, however the hand is held: neither the finger nor the thumb beside it.
    int tried=0;
    for(int k=0;k<P::Count;++k) for(int h:{0,1}) for(int yaw=-45;yaw<=45;yaw+=15) for(int pitch=-60;pitch<=30;pitch+=15) for(int roll=-90;roll<=90;roll+=15) for(float grip:{0.f,.5f,1.f}){
        P b;AllyButton ally;VoicePanel voice;OptionPad pad;
        GlovePose g[2]{};
        g[h].visible=true;g[h].index=.15f;g[h].grip=grip;
        turn(g[h],float(yaw),float(pitch),float(roll));
        const Vec tip=Ignition::fingertip(g[h],h);
        int pushed=0;
        const auto to=[&](float z){
            g[h].basis.position=minus(plus(P::face(k),scale(P::push,z)),tip);
            GlovePose a[2]{g[0],g[1]};
            const float volume=voice.volume;
            voice.update(a,.011f,true);
            CHECK(!ally.update(a,.011f,true));
            pad.update(a,.011f,true);
            CHECK(!voice.enabled && voice.volume==volume && pad.pressed<0);
            for(int n=0;n<P::Count;++n) if(b.update(n,a,.011f,true)){CHECK(n==k);++pushed;}
        };
        for(float z=-.09f;z<deep;z+=.003f) to(z);
        to(deep);
        for(float z=deep;z>-.09f;z-=.003f) to(z);
        CHECK(pushed==1);
        ++tried;
    }
    std::printf("PASS neighbours: OVRD, VOL, COM, and %d ways to hold the hand\n",tried);
}
// MUTE lies right below SYSTEM, 2.7 mm of plate between the caps. One finger, wherever it goes in on the two and between them, up to 40
// degrees askew, from 6 mm to 8 cm deep, slid on behind the panel and out again: one push of one of the two, or none.
void pair(){
    std::mt19937 g{145};
    const auto in=[&](float a,float b){return std::uniform_real_distribution<float>(a,b)(g);};
    int both=0,none=0,other=0;
    constexpr int pushes=60000;
    for(int n=0;n<pushes;++n){
        Rig r;
        const float rates[]={45,60,72,75,80,90,120};
        r.dt=1/rates[g()%7];
        const int h=int(g()&1);
        const float tilt=in(0,.70f),lean=in(0,6.2831853f),speed=in(.15f,1.5f),at=in(-.0110f,.0358f);        // from the low edge of MUTE to the upper one of SYSTEM
        const Vec way=plus(scale(P::push,std::cos(tilt)),plus({std::sin(tilt)*std::cos(lean),0,0},scale(P::up,std::sin(tilt)*std::sin(lean))));
        const Vec through=plus(plus(P::face(P::Mute),scale(P::up,at)),{in(-.013f,.013f),0,0}),from=minus(through,scale(way,.045f)),to=plus(through,scale(way,in(.006f,.08f)));
        const Vec out=plus(to,plus(scale(P::up,in(-.03f,.03f)),{in(-.02f,.02f),0,0}));
        const auto go=[&](Vec a,Vec b){
            const Vec d=minus(b,a);
            const int steps=std::max(2,int(std::sqrt(dot(d,d))/speed/r.dt)+1);
            for(int k=1;k<=steps;++k){r.raw[h]=Rig::at(plus(a,scale(d,float(k)/float(steps))),h);r.frame();}
        };
        r.raw[h]=Rig::at(from,h);r.frame();
        go(from,to);if(n%3==0) go(to,out);
        go(n%3==0?out:to,minus(n%3==0?out:to,scale(P::push,.13f)));
        both+=r.count[P::Mute]>0 && r.count[P::System]>0;
        other+=r.count[P::Reboot]>0 || r.sum()>1;
        const float off=std::abs(at-.0124f);
        none+=off>.004f && !r.sum();                            // on a cap it is always one
        if(off>.004f && r.sum()==1) CHECK(r.count[at>.0124f?P::System:P::Mute]==1);
    }
    std::printf("PASS SYSTEM and MUTE: %d pushes over both, %d pushed both, %d more than once, %d on a cap that did nothing\n",pushes,both,other,none);
    CHECK(!both && !other && !none);
}
// The left hand lets go of the stick, or reaches for the ring of the seat, or comes back from it, with a finger that points all the while.
void passing(){
    std::mt19937 g{7};
    const auto in=[&](float a,float b){return std::uniform_real_distribution<float>(a,b)(g);};
    const int was=bodysize::step;
    int ways=0,reboots=0,others=0;
    for(int size:{0,3,int(bodysize::kCm.size())-1}){
        bodysize::step=size;
        const Vec ring=plus(EjectHandle::grip,Pilot::seated({},bodysize::scale()).seat);
        for(int n=0;n<40000;++n){
            const float a=in(0,6.2831853f),lean=in(0,1);
            GlovePose held{};
            held.visible=true;held.onHandle(0,{lean*std::cos(a),lean*std::sin(a)},false,0);
            const Vec on=plus(held.basis.position,{in(-.03f,.03f),in(-.03f,.03f),in(-.03f,.03f)});
            const Vec places[]{ring,ring,{-.10f,.45f,.10f},{-.25f,.50f,-.05f},{-.35f,.80f,.05f},{-.17f,1.05f,-.02f}};
            const Vec to=plus(places[g()%std::size(places)],{in(-.05f,.05f),in(-.05f,.05f),in(-.05f,.05f)});
            const Vec turned_{in(-.7f,.7f),in(-.7f,.7f),in(-.7f,.7f)};
            const float time=in(.18f,.9f),bow=in(-.06f,.06f);
            Rig r;
            const float rates[]={45,60,75,90,120};
            r.dt=1/rates[g()%5];
            const int steps=std::max(3,int(time/r.dt));
            for(const bool back:{false,true}) for(int i=0;i<=steps;++i){
                float t=float(i)/float(steps);
                if(back) t=1-t;
                const float s=t*t*(3-2*t);
                GlovePose h=held;
                h.actuator={};h.index=.15f;h.grip=.3f;
                for(Vec* v:{&h.basis.right,&h.basis.up,&h.basis.forward}){*v=turned(*v,{0,0,1},turned_.z*s);*v=turned(*v,{1,0,0},turned_.x*s);*v=turned(*v,{0,1,0},turned_.y*s);}
                h.basis.position=plus(plus(on,scale(minus(to,on),s)),{0,bow*4*s*(1-s),0});
                r.raw[0]=h;r.frame();
            }
            ++ways;reboots+=r.count[P::Reboot]>0;others+=r.sum()-r.count[P::Reboot]>0;
        }
    }
    bodysize::step=was;
    std::printf("PASS from the stick and the ring and back with a finger that points, %d times: REBOOT %d, SYSTEM or MUTE %d\n",ways,reboots,others);
    CHECK(!reboots && !others);
}
void number(){
    for(float a:{0.f,.31f,1.f}) for(float b:{0.f,.72f,1.f}){
        P p;
        p.travel[P::System]=a;p.travel[P::Reboot]=b;
        const float z=p.packed();
        CHECK(z==std::floor(z) && z<65536 && std::abs(std::fmod(z,256.f)/255-a)<.0021f && std::abs(std::floor(z/256)/255-b)<.0021f);
    }
    std::set<int> parts;
    for(int k=0;k<P::Count;++k) parts.insert(P::part(k));
    CHECK(parts==(std::set<int>{79,80,81}) && P::part(P::Reboot)==80);
    // The drawn hand stays outside them, but for the fingertip that pushes one.
    for(int part:parts) CHECK(HandSolidParts::stops(part) && HandSolidParts::cap(part));
}
void asset(const char* file){
    std::ifstream in(file,std::ios::binary);
    char tag[8]{};
    unsigned n{};
    CHECK(in.read(tag,8) && in.read(reinterpret_cast<char*>(&n),4) && n==PurgeMount::stockVertices);
    std::vector<PurgeMount::Vertex> raw(n);
    CHECK(in.read(reinterpret_cast<char*>(raw.data()),std::streamsize(n*sizeof(raw[0]))));
    auto other=raw;
    other[3*32350+1].pos.x+=.02f;
    CHECK(!P::map(other) && other[3*32502].part==0);
    auto mapped=raw;
    mapped.resize(n+300);                                                           // the covers of the core behind it
    CHECK(P::map(mapped) && OptionPad::map(mapped));
    Vec low[3],high[3];
    int corners[3]{},pad=0;
    for(unsigned i=0;i<n;++i) if(mapped[i].part!=raw[i].part){
        const int at=int(mapped[i].part)-P::firstPart;
        if(at<0){CHECK(at>=-OptionPad::Count);++pad;continue;}
        CHECK(at<3);
        const int k=at==0?P::Mute:at==1?P::Reboot:P::System;
        if(!corners[k]++) low[k]=high[k]=raw[i].pos;
        low[k]={std::min(low[k].x,raw[i].pos.x),std::min(low[k].y,raw[i].pos.y),std::min(low[k].z,raw[i].pos.z)};
        high[k]={std::max(high[k].x,raw[i].pos.x),std::max(high[k].y,raw[i].pos.y),std::max(high[k].z,raw[i].pos.z)};
    }
    CHECK(corners[P::Mute]==114 && corners[P::Reboot]==102 && corners[P::System]==114 && pad==9*114);
    for(int k:{0,1,2}) CHECK(std::abs(.5f*(low[k].x+high[k].x)-P::face(k).x)<.0002f);
    CHECK(std::abs(high[P::System].y-low[P::System].y-(high[P::Mute].y-low[P::Mute].y))<.0002f);     // SYSTEM is the cap of MUTE once more
    CHECK(low[P::System].y>high[P::Mute].y-.004f);
    std::puts("PASS CAB03: the caps of MUTE and SYSTEM, 38 triangles each, and the knob of REBOOT, 34");
}
}
int main(int argc,char** argv){
    presses();strays();neighbours();pair();passing();number();
    if(argc>1) asset(argv[1]);
}
