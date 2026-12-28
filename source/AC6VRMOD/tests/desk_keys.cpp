// ACCESS, REPAIR KIT and AUTO SCAN before the right stick (docs/cabin_functions.md, BACKLOG 144 and 162): the finger, the neighbours, the hand that
// holds the stick beside them, leaves it and comes back, the hand that points with its other fingers closed, the side deck and the caps
// of the mesh. There are few repair kits: nothing but a finger that comes down on that key may use one. CPU only.
// desk_keys_test [cockpit.ac6mesh]
#include "aux_switches.hpp"
#include "deck_mesh.hpp"
#include "hand_stop.hpp"
#include "option_pad.hpp"
#include "panel_buttons.hpp"
#include "start_deck.hpp"
#include "stick_leave.hpp"
#include "switch_near.hpp"
#include <vector>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"desk_keys line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace ac6;
using A=AuxSwitches;
using K=DeskKeys;
namespace {
constexpr float deep=.0165f;        // the finger goes on when the cap has stopped
constexpr int three[]{A::DeskAccess,A::Auto,A::Repair};
struct Dice {
    std::mt19937 g;
    float in(float a,float b){return std::uniform_real_distribution<float>(a,b)(g);}
};
float length(Vec v){return std::sqrt(dot(v,v));}
GlovePose at(Vec tip,int hand,float index=.15f){
    GlovePose g{};
    g.visible=true;g.index=index;
    g.basis.position=minus(tip,Ignition::fingertip(g,hand));
    return g;
}
struct Rig {
    A keys;
    GlovePose raw[2]{};
    float dt=1/90.f;
    float under=0,late=0;               // seconds that a finger is as deep as another key clicks; that REPAIR KIT has taken longer
    int count[A::Keys]{},opens=0,kits=0,rockers=0;      // opens, kits: how often the game would see the button go down
    bool open=false,kit=false;
    void frame(bool live=true){
        keys.update(raw,dt,live);
        bool deep_=false;
        for(int i=0;i<2;++i) deep_|=raw[i].visible && A::keyFace[A::Repair].y-Ignition::fingertip(raw[i],i).y>fingerfeel::now().fires;
        if(keys.repairHand>=0) late=under;
        under=deep_?under+dt:0;
        if(keys.pulse==A::Scan) ++count[A::DeskAccess];
        else rockers+=keys.pulse!=A::None;
        count[A::Tag]+=keys.tagHand>=0;count[A::Auto]+=keys.autoHand>=0;count[A::Repair]+=keys.repairHand>=0;
        opens+=keys.access() && !open;open=keys.access();
        kits+=keys.repair() && !kit;kit=keys.repair();
    }
    void on(int h,int k,float depth,float side=0,float ahead=0,float index=.15f){raw[h]=at(plus(A::keyFace[k],{side,-depth,ahead}),h,index);}
    // From `high` above it down through the face and back.
    void push(int h,int k,float speed=.3f,float side=0,float ahead=0,float high=.05f){
        for(float z=-high;z<deep;z+=speed*dt){on(h,k,z,side,ahead);frame();}
        on(h,k,deep,side,ahead);frame();
        for(float z=deep;z>-high;z-=speed*dt){on(h,k,z,side,ahead);frame();}
        on(h,k,-high,side,ahead);frame();
    }
    // Drawn up, until the game has its button back: REPAIR KIT is down for .15 s.
    void rest(int h,int k){while(kit){on(h,k,-.05f);frame();}}
    int sum() const {int n=rockers;for(int c:count) n+=c;return n;}
};
void presses(){
    for(int hz:{45,60,72,75,90,120,144}) for(float speed:{.1f,.3f,.6f,1.f}) for(int h:{0,1}) for(int k:three){
        Rig r;
        r.dt=1.f/hz;
        int n=0;
        const auto counts=[&](int all){return r.count[k]==all && r.sum()==all && r.kits==(k==A::Repair?all:0);};
        for(int i=0;i<6;++i){r.push(h,k,speed);CHECK(counts(++n));r.rest(h,k);}
        // Anywhere on what is drawn of it; of the two others also with the edge of the fingertip.
        const float edge=k==A::Repair?.0117f:.0152f;
        for(float x:{-edge,0.f,edge}) for(float z:{-edge,0.f,edge}){r.push(h,k,speed,x,z);CHECK(counts(++n));r.rest(h,k);}
        // Beside it: nothing.
        const float off=k==A::Repair?.0168f:.0202f;
        for(auto [x,z]:{std::pair{-off,0.f},{off,0.f},{0.f,off},{0.f,-off}}){
            if((k==A::DeskAccess && x>0) || (k==A::Auto && x!=0) || (k==A::Repair && x<0)) continue;    // there is the next one
            r.push(h,k,speed,x,z);CHECK(counts(n));
        }
    }
    for(int h:{0,1}) for(int k:three){
        // Held for ten seconds by a hand that trembles: one. REPAIR KIT is one press of the game's button, .15 s long.
        Rig r;
        float asked=0;
        for(float z=-.05f;z<deep;z+=.003f){r.on(h,k,z);r.frame();asked+=r.keys.repair()*r.dt;}
        for(int n=0;n<900;++n){r.on(h,k,deep+.001f*std::sin(n*.7f));r.frame();asked+=r.keys.repair()*r.dt;}
        CHECK(r.count[k]==1 && r.sum()==1 && r.keys.in(k)==1 && r.kits==(k==A::Repair) && r.keys.access()==(k==A::DeskAccess));
        if(k==A::Repair) CHECK(asked>.12f && asked<.17f);
        // Both hands on the same one: one push.
        r=Rig{};
        for(float z=-.05f;z<deep;z+=.003f){r.on(1,k,z);r.on(0,k,z-.006f);r.frame();}
        for(int n=0;n<20;++n) r.frame();
        CHECK(r.sum()==1);
        // From below, a fist, and a menu in the middle of it.
        r=Rig{};
        for(float z=.08f;z>-.05f;z-=.002f){r.on(h,k,z);r.frame();}
        for(float z=-.05f;z<deep;z+=.003f){r.on(h,k,z,0,0,1);r.frame();}
        CHECK(!r.sum());
        r=Rig{};
        for(float z=-.05f;z<.003f;z+=.003f){r.on(h,k,z);r.frame();}
        r.frame(false);
        for(int n=0;n<20;++n){r.on(h,k,deep);r.frame();}
        CHECK(!r.sum() && !r.keys.packed());
        // Low over the deck and through it, across the cap any way.
        for(float depth:{-.004f,.004f,.012f,deep}) for(int way=0;way<8;++way){
            r=Rig{};
            const float a=way*.785398f;
            for(int n=0;n<=200;++n){const float s=-.1f+n*.001f;r.on(h,k,depth,s*std::cos(a),s*std::sin(a));r.frame();}
            CHECK(!r.sum());
        }
    }
    // Two pushes of REPAIR KIT within its .15 s: the game sees one.
    for(int h:{0,1}){
        Rig r;
        r.dt=1/90.f;
        r.push(h,A::Repair,1.6f);r.push(h,A::Repair,1.6f);
        CHECK(r.count[A::Repair]==2 && r.kits==1);
        r.rest(h,A::Repair);r.push(h,A::Repair,1.6f);
        CHECK(r.count[A::Repair]==3 && r.kits==2);
    }
    // REPAIR KIT: drawn up by less than 18 mm the finger pushes it no second time, and one that comes along the deck more than down does nothing.
    for(int h:{0,1}){
        Rig r;
        for(float z=-.05f;z<deep;z+=.003f){r.on(h,A::Repair,z);r.frame();}
        for(int n=0;n<9;++n) r.push(h,A::Repair,.3f,0,0,.015f);
        CHECK(r.count[A::Repair]==1 && r.kits==1);
        r.push(h,A::Repair,.3f,0,0,.022f);r.push(h,A::Repair,.3f,0,0,.022f);
        CHECK(r.count[A::Repair]==3 && r.kits==3);
        for(int degrees:{50,60,70,80}) for(int way=0;way<16;++way) for(float speed:{.1f,.4f,1.2f}){
            Rig s;
            const float t=degrees*.0174533f,a=way*.3926991f;
            for(float d=-.12f;d<.06f;d+=speed*s.dt){s.on(h,A::Repair,d*std::cos(t),d*std::sin(t)*std::cos(a),d*std::sin(t)*std::sin(a));s.frame();}
            CHECK(!s.kits && !s.count[A::Repair]);
        }
    }
    std::puts("PASS both hands, 45 to 144 Hz, once a push, not from below, not sideways, not by a fist");
}
// As a hand really comes: any way it is held, up to 40 degrees askew, from rest to rest, .2 to 2 m/s, 45 to 120 pictures.
struct Hand {
    Rig r;
    int side;
    Vec held;
    float rest;
    Hand(Dice& d):side(int(d.g()&1)),held{d.in(-1.4f,1.4f),d.in(-.9f,.9f),d.in(-1.6f,1.6f)}{
        const float rates[]={45,60,72,75,80,90,120};
        r.dt=1/rates[d.g()%7];rest=d.in(0,r.dt);
    }
    GlovePose pose(Vec tip) const {
        GlovePose h;
        h.visible=true;h.index=.15f;h.grip=.9f;
        for(Vec* v:{&h.basis.right,&h.basis.up,&h.basis.forward}){*v=turned(*v,{0,0,1},held.z);*v=turned(*v,{1,0,0},held.x);*v=turned(*v,{0,1,0},held.y);}
        h.basis.position=minus(tip,Ignition::fingertip(h,side));
        return h;
    }
    void go(Vec a,Vec b,float speed){
        const Vec d=minus(b,a);
        const float time=std::max(.02f,1.875f*length(d)/speed);
        for(;rest<time;rest+=r.dt){
            const float u=rest/time,s=u*u*u*(10+u*(6*u-15));
            r.raw[side]=pose(plus(a,scale(d,s)));r.frame();
        }
        rest-=time;
    }
};
void quick(){
    Dice d{std::mt19937(144)};
    int bad=0,kits=0,opens=0,slid=0,none=0,of=0;
    std::vector<float> late[2];         // slower than .6 m/s, and faster
    constexpr int pushes=30000;
    for(int n=0;n<pushes;++n){
        Hand h(d);
        const int k=three[n%3];
        const float tilt=d.in(0,.70f),lean=d.in(0,6.2831853f),speed=d.in(.2f,2),past=d.in(.010f,.080f);
        const Vec way{std::sin(tilt)*std::cos(lean),-std::cos(tilt),std::sin(tilt)*std::sin(lean)};
        const Vec through=plus(A::keyFace[k],{d.in(-.010f,.010f),0,d.in(-.010f,.010f)}),from=minus(through,scale(way,.045f)),to=plus(through,scale(way,past));
        h.go(plus(from,{0,.04f,0}),from,speed);
        h.go(from,to,speed);
        h.go(to,from,speed);
        // Of REPAIR KIT who has slid off it by 3 cm at the end of the way has not pushed it; nor who ends on the left of it and deep, under ACCESS.
        const float side=std::max(std::abs(to.x-A::keyFace[k].x)-.0122f,std::abs(to.z-A::keyFace[k].z)-.0120f);
        const float left=A::keyFace[k].x-.0122f-to.x,down=A::keyFace[k].y-to.y;
        const bool under=left>std::clamp(.030f-(down-.015f),.005f,.030f)-.002f;
        CHECK(!under || side>.028f || down>.015f);
        const bool off=k==A::Repair && (side>.028f || under);
        const bool good=h.r.sum()==h.r.count[k] && (h.r.count[k]==1 || (off && !h.r.count[k]));
        slid+=off;none+=off && !h.r.count[k];of+=k==A::Repair?h.r.count[k]:0;
        if(k==A::Repair && h.r.count[k]) late[speed>.6f].push_back(h.r.late);
        if(!good && bad<4) std::printf("  key %d: %d, all %d; %.2f m/s, %.0f degrees\n",k,h.r.count[k],h.r.sum(),double(speed),double(tilt*57.3f));
        bad+=!good;
        kits+=h.r.kits;opens+=h.r.opens;
    }
    std::printf("PASS %d quick pushes: %d not once on the one that is meant\n",pushes,bad);
    std::printf("PASS REPAIR KIT, off its side at the end %d times: %d of them nothing\n",slid,none);
    CHECK(!bad && kits==of && of==pushes/3-none && slid<pushes/3/8 && opens==pushes/3);
    for(auto& v:late) std::sort(v.begin(),v.end());
    const auto ms=[&](int i,double part){return double(late[i][size_t(double(late[i].size()-1)*part)]*1000);};
    std::printf("PASS REPAIR KIT clicks so long after another key would, in the middle and of nine in ten: %.0f and %.0f ms, slower than .6 m/s %.0f and %.0f ms\n",ms(1,.5),ms(1,.9),ms(0,.5),ms(0,.9));
    CHECK(ms(1,.9)<.12*1000);
}
// ACCESS and AUTO SCAN, 32.5 mm to the left and to the right of REPAIR KIT, pushed as badly as it can be: up to 3 mm past the edge of the cap,
// askew, again and again without coming up properly, away over the neighbour, and slid off it behind the deck.
void beside(int which){
    Dice d{std::mt19937(33+unsigned(which))};
    const float over=which==A::Auto?-1.f:1.f;           // that way REPAIR KIT lies
    int kits=0,scans=0,pushes=0;
    for(int n=0;n<20000;++n){
        Hand h(d);
        Vec last=plus(A::keyFace[which],{d.in(-.03f,.03f),d.in(.03f,.08f),d.in(-.03f,.03f)});
        for(int again=0;again<3;++again){
            const float tilt=d.in(0,.70f),lean=d.in(0,6.2831853f),speed=d.in(.2f,2);
            const Vec way{std::sin(tilt)*std::cos(lean),-std::cos(tilt),std::sin(tilt)*std::sin(lean)};
            const Vec through=plus(A::keyFace[which],{d.in(-.0135f,.0135f),0,d.in(-.0135f,.0135f)}),from=minus(through,scale(way,d.in(.006f,.045f))),to=plus(through,scale(way,d.in(.006f,.06f)));
            h.go(last,from,speed);h.go(from,to,speed);
            Vec out=to;
            if(d.in(0,1)<.3f){out=plus(to,{over*d.in(0,.05f),0,d.in(-.02f,.02f)});h.go(to,out,.5f);}       // along behind the deck, towards the next
            last=plus({out.x,A::keyFace[which].y,out.z},{over*d.in(-.01f,.04f),d.in(.004f,.04f),d.in(-.02f,.02f)});
            h.go(out,last,speed);
            ++pushes;
        }
        kits+=h.r.kits+h.r.count[A::Repair];scans+=h.r.count[which];
    }
    std::printf("PASS %s pushed %d times, badly: it answered %d times, REPAIR KIT %d\n",which==A::Auto?"AUTO SCAN":"ACCESS",pushes,scans,kits);
    CHECK(!kits && scans>pushes/2);
}
// The other switches keep to themselves, and the three keep out of them.
void neighbours(){
    std::vector<std::pair<Vec,Vec>> all;
    for(const auto& s:Ignition::spots) all.push_back({s.face,s.push});
    for(int k=0;k<OptionPad::Count;++k) all.push_back({OptionPad::face(k),OptionPad::push});
    for(int k=0;k<PanelButtons::Count;++k) all.push_back({PanelButtons::face(k),PanelButtons::push});
    for(const auto& [face,push]:all) for(int h:{0,1}){
        Rig r;
        const auto to=[&](float z){r.raw[h]=at(plus(face,scale(push,z)),h);r.frame();};
        for(float z=-.05f;z<deep;z+=.003f) to(z);
        for(float z=deep;z>-.05f;z-=.003f) to(z);
        CHECK(!r.sum());
    }
    for(int h:{0,1}) for(int k:three){
        Ignition start;start.running();
        OptionPad pad;
        Rig r;
        const auto to=[&](float z){r.on(h,k,z);r.frame();start.update(r.raw,r.dt);pad.update(r.raw,r.dt,true);CHECK((start.slot(h)<0 || start.toggled(h)) && (!start.touch(h).on || r.keys.atDesk(h)) && start.worked[h]<0 && pad.pressed<0);};
        for(float z=-.05f;z<deep;z+=.003f) to(z);
        for(int n=0;n<120;++n) to(deep);
        for(float z=deep;z>-.05f;z-=.003f) to(z);
        CHECK(r.sum()==1);
        CHECK(SwitchNear::of(A::keyFace[k])==1);
    }
    std::puts("PASS the neighbours");
}
// The hand that holds the stick, all the way round and twisted, for every size of the body: it pushes nothing, and neither the glove nor the
// sleeve comes near the caps.
void stick(){
    const int was=bodysize::step;
    float all_=9;
    for(int size=0;size<int(bodysize::kCm.size());++size){
        bodysize::step=size;
        float least=9;
        int which=0;
        for(int w=0;w<=32;++w) for(const float twist:{-twistFull,0.f,twistFull}){
            const float a=w*.19634954f,r=w==32?0.f:1.f,x=twist!=0?0.f:r*std::cos(a),y=r*std::sin(a);
            Pair pair{1};pair.home=SeatTravel::rest;for(auto& e:pair.eye) e.cabin.position=pair.home;
            GlovePose g[2]{};
            for(int i=0;i<2;++i){g[i].visible=true;g[i].onHandle(i,{i?x:0,i?y:0},false,i?twist:0);}
            Rig rig;
            rig.raw[0]=g[0];rig.raw[1]=g[1];
            for(int n=0;n<3;++n){rig.frame();CHECK(!rig.keys.touch(1).on && !rig.keys.packed());}
            CHECK(!rig.sum());
            Pilot body;
            body.nativeHands=body.newStick=true;
            body.update(pair,g);
            for(const auto& ball:HandStop::balls){
                const auto& joint=body.fingers[16+ball.bone];
                const Vec p=joint.at(ball.at);
                for(int k=0;k<K::Count;++k){
                    const Vec d{std::max(0.f,std::abs(p.x-K::at[k])-.0122f),std::max(0.f,p.y-K::y),std::max(0.f,std::abs(p.z-K::z)-.0120f)};
                    if(const float gap=length(d)-ball.r*Pilot::norm(joint.x);gap<least){least=gap;which=k;}
                }
            }
        }
        std::printf("  %d cm: the glove on the stick, thrown over any way, stays %.0f mm from the nearest of the three (%s)\n",bodysize::kCm[size_t(size)],double(least*1000),which==0?"ACCESS":which==1?"AUTO SCAN":"REPAIR KIT");
        all_=std::min(all_,least);
    }
    bodysize::step=was;
    CHECK(all_>.030f);
    std::puts("PASS the hand on the stick");
}
Rot about(Vec axis,float angle){            // of the seat, turned into the headset's axes (stick_hold.cpp)
    axis=scale(axis,1/length(axis));
    const float s=-std::sin(angle/2);
    return {axis.x*s,axis.y*s,-axis.z*s,std::cos(angle/2)};
}
Rot times(Rot a,Rot b){
    const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
    return {w.x,w.y,w.z,a.w*b.w-dot(u,v)};
}
struct Real {
    Pair pair{};
    Levers levers{};
    HandInput h[2]{};
    float slide=0;
    Real(){pair.panel={{0,0,0,1},{0,0,-2}};for(int i=0;i<2;++i) h[i].hold=handhold::of({},i);}
    XrPosef anchor() const {return pair.anchor();}
    void place(Vec seat,Rot r){
        const Vec s=minus(seat,eyePoint);
        const auto a=anchor();
        h[1].position=plus(a.position,rotate(a.orientation,{s.x,s.y,2-s.z}));
        h[1].rotation=times(a.orientation,r);
        h[1].tracked=h[1].oriented=true;
    }
    GlovePose glove(){GlovePose g;g.update(h[1],anchor());return g;}
    // As Cockpit::track, in flight.
    void step(){
        if(!levers.side[1].latched && K::meant(h[1],anchor(),slide)) levers.side[1].clear(true);
        levers.update(h,pair);
    }
};
// A hand lets go of the stick wherever that stands, goes away or to another switch, comes back and takes it: with a finger that points all
// the while, the worst that there is, no repair kit goes. Of the two others the same, once stick_keys.hpp has the hands first; here they are counted.
void leaves(int seed){
    Dice d{std::mt19937(unsigned(seed))};
    const Vec places[]{{.10f,.45f,.10f},{.20f,.42f,.20f},{.25f,.50f,-.05f},{.30f,.40f,-.10f},{.35f,.80f,.05f},{.15f,.90f,.20f},{.44f,.40f,-.10f},{.36f,.62f,.44f},{.36f,.56f,.30f},{.0f,.70f,.40f},{.17f,1.05f,-.02f}};
    const int was=bodysize::step;
    int ways=0,kits=0,others=0;
    for(int size:{0,3,int(bodysize::kCm.size())-1}){
        bodysize::step=size;
        for(int n=0;n<40000;++n){
            const float a=d.in(0,6.2831853f),lean=d.in(0,1);
            GlovePose held{};
            held.visible=true;held.onHandle(1,{lean*std::cos(a),lean*std::sin(a)},false,0);
            const Vec on=plus(held.basis.position,{d.in(-.03f,.03f),d.in(-.03f,.03f),d.in(-.03f,.03f)});
            const Vec to=plus(places[d.g()%std::size(places)],{d.in(-.05f,.05f),d.in(-.05f,.05f),d.in(-.05f,.05f)});
            // The fingers open and turn on the way: up to 40 degrees over to every side.
            const Vec turn{d.in(-.7f,.7f),d.in(-.7f,.7f),d.in(-.7f,.7f)};
            const float time=d.in(.18f,.9f),grip=d.in(.1f,1.f),bow=d.in(-.06f,.06f);
            Rig r;
            const float rates[]={45,60,75,90,120};
            r.dt=1/rates[d.g()%5];
            const auto go=[&](bool back){
                const int steps=std::max(3,int(time/r.dt));
                for(int i=0;i<=steps;++i){
                    float t=float(i)/float(steps);
                    if(back) t=1-t;
                    const float s=t*t*(3-2*t);
                    GlovePose h=held;
                    h.actuator={};h.index=.15f;h.grip=grip;
                    for(Vec* v:{&h.basis.right,&h.basis.up,&h.basis.forward}){*v=turned(*v,{0,0,1},turn.z*s);*v=turned(*v,{1,0,0},turn.x*s);*v=turned(*v,{0,1,0},turn.y*s);}
                    h.basis.position=plus(plus(on,scale(minus(to,on),s)),{0,bow*4*s*(1-s),0});
                    r.raw[1]=h;r.frame();
                }
            };
            go(false);
            r.raw[1]=held;                  // and it is there again
            go(true);
            ++ways;kits+=r.count[A::Repair]>0;others+=r.sum()-r.count[A::Repair]>0;
        }
    }
    bodysize::step=was;
    std::printf("leaving the stick and coming back with a finger that points, %d times: REPAIR KIT %d, ACCESS or AUTO SCAN %d\n",ways,kits,others);
    CHECK(kits==0);
}
// Who points at one of them with a controller that knows only open and shut has the grip pressed, closer to the stick than the 15 cm from where
// that is taken. The stick stays, and is there again for a hand that opens and takes it. A hand that reaches for the stick gets it.
void pointing(){
    Dice d{std::mt19937(11)};
    const auto some=[&]{return d.in(-1,1);};
    int pointed=0,close=0,taken=0;
    for(int n=0;n<15000;++n){
        Real r;
        r.slide=n%2?d.in(DeckSlide::low(1),DeckSlide::high(1)):0;
        const Rot turn=times(about({0,1,0},.5f*some()),times(about({1,0,0},.9f+.55f*some()),about({0,0,1},.6f*some())));
        r.place({.4f,.6f,.1f},turn);
        const auto g=r.glove();
        CHECK(g.visible);
        if(g.basis.forward.y>-.35f) continue;
        const Vec stick=plus(grips[1],{r.slide,0,0});
        const Vec off=minus(g.basis.position,Ignition::fingertip(g,1)),hand=minus(r.h[1].inSeat(r.anchor()),g.basis.position);
        // 25 mm round the middle of the cap, up to 4 cm above it.
        const Vec tip=plus(plus(K::face(n%3),{r.slide,0,0}),{.025f*some(),.02f+.02f*some(),.025f*some()}),seat=plus(plus(tip,off),hand);
        const float far_=length(minus(seat,stick));
        if(far_<.075f) continue;        // no wrist bends so: the hand would be on the stick
        r.h[1].pressure=0;r.place(seat,turn);r.step();
        r.h[1].pressure=1;for(int k=0;k<5;++k) r.step();
        if(r.levers.side[1].latched) std::printf("  key %d: the hand %.0f mm from the stick took it\n",n%3,double(far_*1000));
        CHECK(!r.levers.side[1].latched || far_>=.15f);
        ++pointed;close+=far_<.15f;
        // And it does not come along on the way back, before the hand has opened.
        for(int k=0;k<=20;++k){r.place(plus(scale(seat,1-k/20.f),scale(stick,k/20.f)),turn);r.step();}
        if(!r.slide) CHECK(!r.levers.side[1].latched);
    }
    CHECK(pointed>3000 && close>1500);
    int refused=0,wide=0,down=0,within=0;
    for(int n=0;n<40000;++n){
        Real r;
        Vec by{some(),some(),some()};
        if(dot(by,by)>1) continue;
        by=scale(by,.10f);
        const Rot turn=times(about({0,1,0},.5f*some()),times(about({1,0,0},.25f+.55f*some()),about({0,0,1},.6f*some())));
        r.place(plus(grips[1],by),turn);
        r.h[1].trigger=some()>0?0.f:.6f;
        const float miss=length(by);
        r.step();r.h[1].pressure=1;r.step();
        // Straight down over a cap, 5 cm and less above it: that hand is at the key, wherever the stick is.
        const auto g=r.glove();
        bool at_key=false;
        for(int k=0;k<K::Count;++k){const Vec d=minus(Ignition::fingertip(g,1),K::face(k));at_key|=g.index<.45f && g.basis.forward.y<-.88f && std::abs(d.x)<.020f && std::abs(d.z)<.020f && d.y>-.02f && d.y<.052f;}
        if(at_key && miss>.035f){CHECK(!r.levers.side[1].latched);++down;within+=miss<.07f;}
        else if(miss<.07f){CHECK(r.levers.side[1].latched);++taken;}
        else{++wide;refused+=!r.levers.side[1].latched;}
    }
    std::printf("PASS pointing at them with a closed hand %d times, %d of them within reach of the stick: not taken. Reaching for the stick: %d of %d up to 7 cm off, %d of %d further off; %d were straight down over a key, %d of them within the 7 cm\n",
                pointed,close,taken,taken,wide-refused,wide,down,within);
    CHECK(taken>4000 && refused*20<wide && within*50<taken);
}
// The side deck has moved: the whole shift for a finger that comes to any of them, so that the places that it is measured by are the same.
void deck(){
    for(float x:{DeckSlide::low(1),-.02f,DeckSlide::high(1)}){
        DeckSlide decks;decks.off[1]=x;
        for(int k:three) for(float up:{-.02f,0.f,.03f,.08f}) for(float to:{-.015f,.015f}) for(float ahead:{-.02f,.015f})
            CHECK(std::abs(decks.at(plus(A::keyFace[k],{x+to,up,ahead}))-x)<.0005f);
    }
    std::puts("PASS they go with the side deck");
}
void asset(const char* file){
    std::ifstream in(file,std::ios::binary);
    char tag[8]{};
    unsigned n{};
    CHECK(in.read(tag,8) && in.read(reinterpret_cast<char*>(&n),4) && n==PurgeMount::stockVertices);
    std::vector<PurgeMount::Vertex> raw(n);
    CHECK(in.read(reinterpret_cast<char*>(raw.data()),std::streamsize(n*sizeof(raw[0]))));
    auto other=raw;
    other[3*32880].pos.x+=.02f;                     // the lid is not where it was: nothing is touched
    CHECK(!K::map(other) && other[3*32912].part==0 && other[3*32912].pos.x==raw[3*32912].pos.x);
    auto mapped=raw;
    CHECK(OptionPad::map(mapped) && K::map(mapped) && !K::map(mapped) && StartDeck::move(mapped.data(),mapped.size()));
    unsigned moved=0;
    for(int k=0;k<K::Count;++k){
        Vec low{9,9,9},high{-9,-9,-9};
        int corners=0;
        for(unsigned i=3*32836;i<3*32988;++i){
            const auto& v=mapped[i];
            if(v.part!=K::part+k) continue;
            ++corners;
            low={std::min(low.x,v.pos.x),std::min(low.y,v.pos.y),std::min(low.z,v.pos.z)};
            high={std::max(high.x,v.pos.x),std::max(high.y,v.pos.y),std::max(high.z,v.pos.z)};
        }
        moved+=unsigned(corners);
        CHECK(corners==114 && std::abs(.5f*(low.x+high.x)-K::at[k])<.0002f && std::abs(.5f*(low.z+high.z)-K::z)<.0002f && std::abs(high.y-K::y)<.00001f);
        std::printf("  cap %d: x %.1f to %.1f, z %.1f to %.1f mm\n",k,double(low.x*1000),double(high.x*1000),double(low.z*1000),double(high.z*1000));
        // Clear of the sockets of MAIN POWER ahead of it, and on the plate.
        for(const auto& p:StartDeck::pieces) for(unsigned i=3*p.first;i<3*p.end;++i){
            const Vec v=mapped[i].pos;
            CHECK(!(v.x>low.x-.004f && v.x<high.x+.004f && v.z>low.z-.004f && v.z<high.z+.004f));
        }
        CHECK(HandSolidParts::stops(K::part+k) && HandSolidParts::cap(K::part+k));
        // On the black panel, 4 mm from its edges at least, under its switch.
        CHECK(low.x>K::panel[0]+.004f && high.x<K::panel[1]-.004f && low.z>K::panel[2]+.004f && high.z<K::panel[3]-.004f);
        CHECK(std::abs(K::at[k]-StartDeck::at[k==K::Access?0:k==K::Repair?1:2])<.0001f);
    }
    for(unsigned i=0;i<n;++i) if(i<3*32836 || i>=3*32988) CHECK(mapped[i].part<K::part || mapped[i].part>=K::part+K::Count);
    CHECK(moved==3*114);
    // The lid is a point: nothing is drawn of it, and no hand stops at it.
    for(unsigned i=3*32874;i<3*32912;++i) CHECK(length(minus(mapped[i].pos,mapped[3*32874].pos))==0 && mapped[i].part==0);
    // They go with the side deck, all of them.
    unsigned shell=PurgeMount::stockVertices;
    CHECK(DeckMesh::split(mapped,shell));
    for(unsigned i=3*32836;i<3*32988;++i) CHECK(mapped[i].u>=DeckMesh::mark);
    std::puts("PASS CAB03: three caps of 38 triangles, moved, on the black panel of the right deck, and no fourth");
}
}
int main(int argc,char** argv){
    const int was=bodysize::step;
    for(int size:{0,was,int(bodysize::kCm.size())-1}){
        bodysize::step=size;
        std::printf("%d cm\n",bodysize::kCm[size_t(size)]);
        presses();quick();beside(A::DeskAccess);beside(A::Auto);neighbours();pointing();
    }
    bodysize::step=was;
    stick();deck();
    for(int n=7;n<10;++n) leaves(n);
    if(argc>1) asset(argv[1]);
}
