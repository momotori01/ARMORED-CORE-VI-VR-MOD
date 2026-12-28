// ACCESS, AUTO SCAN and REPAIR KIT stand right before the right stick (BACKLOG 144). A hand that comes to the stick from anywhere, takes it, throws it
// over, lets go, takes it anew and goes away pushes none of them; a finger that means one does, though the hand is by the stick. With
// the finger that points by itself in front of a switch (finger_point.hpp). CPU only.
#include "finger_point.hpp"
#include "stick_keys.hpp"
#include "stick_leave.hpp"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <vector>
using namespace ac6;
namespace {
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"stick_keys:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float degree=.0174532925f;
Rot times(Rot a,Rot b){
    const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
    return {w.x,w.y,w.z,a.w*b.w-dot(u,v)};
}
Rot spin(Vec axis,float angle){const float s=std::sin(angle/2);return {axis.x*s,axis.y*s,axis.z*s,std::cos(angle/2)};}    // the headset's axes
float length(Vec v){return std::sqrt(dot(v,v));}
constexpr int keys[]{AuxSwitches::DeskAccess,AuxSwitches::Auto,AuxSwitches::Repair};
constexpr const char* names[]{"ACCESS","AUTO SCAN","REPAIR KIT"};
// What a hand holds a controller like: its grip turned up by `nod`, to the side by `yaw`, rolled by `roll`, degrees.
struct Hold {float nod=55,yaw=0,roll=0;};
Hold mix(Hold a,Hold b,float t){return {a.nod+(b.nod-a.nod)*t,a.yaw+(b.yaw-a.yaw)*t,a.roll+(b.roll-a.roll)*t};}
bool guarded=true;
struct Pilot_ {
    StickKeys keep;
    Pair pair{};
    Levers levers{};
    StickLeave leave;
    FingerPoint point;
    AuxSwitches aux;
    bool opened{};              // ACCESS is down
    HandInput raw[2]{};
    float dt=1/90.f,nearest=1;
    int pushed=0,kits=0,which=-1,pointing=0,frames=0;
    bool free=true;
    const char* doing="";      // for the one line that a wrong push gets
    Vec before{};
    bool tells{};
    DeckSlide decks{};
    // k: the deck as it was, pushed in, pulled out (BACKLOG 141)
    explicit Pilot_(int k=0){
        pair.panel={{0,0,0,1},{0,0,0}};
        if(k%3==1) decks.place({DeckSlide::in,-DeckSlide::in});
        if(k%3==2) decks.place({-DeckSlide::out,DeckSlide::out});
    }
    Vec stick() const {return plus(grips[1],{decks.off[1],0,0});}
    void step(Vec p,Hold how,float squeeze,float fingers,float trigger=0){
        auto& h=raw[1];
        h={};
        h.tracked=h.oriented=h.force=true;
        h.hold=handhold::of("/interaction_profiles/valve/index_controller",1);
        h.rotation=times(times(spin({0,1,0},-how.yaw*degree),spin({1,0,0},how.nod*degree)),spin({0,0,1},-how.roll*degree));
        const Vec d=minus(p,eyePoint);
        h.position={d.x,d.y,2-d.z};
        h.pressure=squeeze;h.fingers=fingers;h.trigger=trigger;
        const auto anchor=pair.anchor();
        // As Cockpit::track has them, one after the other.
        if(!levers.side[1].latched && DeskKeys::meant(h,anchor,decks.off[1])) levers.side[1].clear(true);
        if(leave.update(1,levers.side[1],h,anchor,false,false,true,dt,decks)) levers.side[1].clear(true);
        HandInput onDeck[2]{raw[0],raw[1]};
        onDeck[1].position=plus(onDeck[1].position,rotate(anchor.orientation,{-decks.off[1],0,0}));
        levers.update(onDeck,pair);
        GlovePose g;
        g.update(h,anchor);
        const bool holds=levers.side[1].latched;
        if(holds) g.onHandle(1,levers.side[1].lean(),false,0);
        float slid=0;
        if(!holds){slid=decks.at(Ignition::fingertip(g,1));g.basis.position.x-=slid;}
        g.close(holds,dt);
        // Closed it would take the stick: Cockpit::leverHas is about PITCH LOCK, which is far from here.
        point.update(1,g,h,anchor,!holds,false,dt,decks);
        if(point.amount[1]>0){
            g.basis.position.x+=slid;
            slid=decks.at(Ignition::fingertip(g,1));
            g.basis.position.x-=slid;
        }
        const GlovePose both[2]{GlovePose{},g};
        const auto& seen=keep.only(both,levers,dt);
        aux.update(guarded?seen:both,dt);
        const bool open=aux.access();
        const int what=aux.repairHand>=0?2:aux.autoHand>=0?1:open && !opened?0:-1;
        opened=open;
        const Vec tip=Ignition::fingertip(g,1);
        if(what>=0){
            ++pushed;which=what;kits+=what==2;
            if(tells){
                const Vec v=scale(minus(tip,before),1/dt),far_=minus(p,stick());
                std::printf("    %s while %s: the tip at %.2f %.2f %.2f m/s, the hand %.0f mm from the stick, its finger down by %.0f\n",names[what],doing,double(v.x),double(v.y),double(v.z),
                            double(length(far_)*1000),double(-how.nod));
            }
        }
        before=tip;
        if(!holds) for(const int k:keys) nearest=std::min(nearest,length(minus(Ignition::fingertip(g,1),AuxSwitches::keyFace[k])));
        pointing+=point.on[1];++frames;
        free=!holds;
    }
};
// Where a hand comes from and goes to.
struct Place {const char* name;Vec at;Hold how;};
const Place places[]{
    {"the lap",{.17f,.50f,-.12f},{25,-10,0}},{"beside the seat",{.44f,.40f,-.10f},{20,0,20}},{"the chest",{.12f,.80f,.02f},{45,-15,-10}},
    {"the head",{.16f,1.05f,-.02f},{80,-10,0}},{"the nine keys",{.40f,.62f,.30f},{35,0,0}},{"the switches of the start",{.36f,.62f,.24f},{25,0,0}},
    {"PITCH LOCK",{.32f,.60f,.28f},{40,0,-10}},{"the middle of the panel",{.05f,.72f,.30f},{35,10,0}},{"high at the right",{.55f,.85f,.12f},{50,15,10}},
};
int hands=240;
// There and away again, with a stick thrown over and taken anew in between.
bool passing(){
    int all=0,bad=0,kits=0,held=0,points=0;
    float nearest=1;
    for(const auto& from:places){
        int mine=0,pointed=0;
        float close=1;
        for(int k=0;k<hands;++k){
            std::mt19937 dice{unsigned(k*131+int(&from-places)*7919)};
            std::uniform_real_distribution<float> some(-1,1);
            Pilot_ pilot(k/3);
            pilot.dt=k%3==0?1/45.f:k%3==1?1/90.f:1/144.f;
            const Vec grip=pilot.stick();
            // Nobody takes it in the middle: 4 cm beside, 5 lower or higher, 4 ahead or behind.
            const auto spot=[&]{return plus(grip,{.04f*some(dice),.05f*some(dice),.04f*some(dice)});};
            const auto how=[&]{return Hold{55+18*some(dice),12*some(dice),14*some(dice)};};
            Vec at=plus(from.at,{.04f*some(dice),.04f*some(dice),.04f*some(dice)});
            Hold turned=from.how;
            float open=.15f+.15f*some(dice);
            const float shake=9+2*some(dice);
            float t=0;
            // A stroke of an arm with a bow in it; the fingers close at `closes` of it, or open.
            pilot.tells=bad+mine<16;
            const auto go=[&](const char* what,Vec to,Hold end,float seconds,float squeeze0,float squeeze1,float closes){
                pilot.doing=what;
                const Vec was=at,bow{.03f*some(dice),.05f*some(dice),.03f*some(dice)};
                const Hold before=turned;
                const int n=std::max(2,int(seconds/pilot.dt));
                for(int j=1;j<=n;++j){
                    const float x=float(j)/n,s=x*x*x*(10-15*x+6*x*x),b=16*x*x*(1-x)*(1-x);
                    t+=pilot.dt;
                    at=plus(plus(was,scale(minus(to,was),s)),scale(bow,b));
                    turned=mix(before,end,s);
                    const float q=x<closes?squeeze0:squeeze1;
                    const Vec tremble{.0015f*std::sin(6.283f*shake*t),.0012f*std::sin(6.283f*shake*t+1),.0015f*std::sin(6.283f*shake*t+2)};
                    pilot.step(plus(at,tremble),turned,q,q>0?1.f:open);
                }
            };
            go("coming",spot(),how(),.45f+.25f*some(dice),0,.5f,.92f+.07f*some(dice));
            held+=pilot.levers.side[1].latched;
            for(int stroke=0;stroke<4;++stroke){
                // Over to the end: 8 cm by the arm, or 25 degrees about the foot.
                const float a=3.1416f*some(dice);
                Hold over=turned;over.nod-=20*std::cos(a);over.roll+=20*std::sin(a);
                const Vec to=plus(at,{.08f*std::sin(a),-.015f,.08f*std::cos(a)}),back=at;
                const Hold upright=turned;
                go("throwing it over",to,over,.25f,.5f,.5f,1);
                if(stroke==1){           // lets go there, shifts its hand, takes it anew
                    go("letting go",plus(at,{.03f*some(dice),.03f*some(dice),.03f*some(dice)}),over,.15f,0,0,1);
                    go("taking it anew",spot(),how(),.25f,0,.5f,.85f);
                }else go("bringing it back",back,upright,.25f,.5f,.5f,1);
            }
            const auto& away=places[size_t(dice()%std::size(places))];
            go("going away",plus(away.at,{.04f*some(dice),.04f*some(dice),.04f*some(dice)}),away.how,.45f+.25f*some(dice),0,0,1);
            ++all;mine+=pilot.pushed>0;kits+=pilot.kits;pointed+=pilot.pointing>0;
            close=std::min(close,pilot.nearest);
        }
        bad+=mine;points+=pointed;nearest=std::min(nearest,close);
        std::printf("  from %-26s %3d of %d pushed a key; the tip %.0f mm from one at the nearest, pointing in %d\n",from.name,mine,hands,double(close*1000),pointed);
    }
    std::printf("  %d hands, %d took the stick, %d pushed something that they did not mean, %d of it the repair kit\n",all,held,bad,kits);
    REQUIRE(held*100>=all*97 && !bad);
    return true;
}
// A finger that means it: from the stick, and from elsewhere, down on each of the keys, and back up. With the other fingers open or closed
// round the grip, which is all that Touch and Vive know of pointing. A hand that closes within 7 cm of the stick takes the stick, as ever
// (DeskKeys::atStick), but for one that has its finger straight down over a cap (DeskKeys::down). Every other one has to push its key.
bool meant(){
    int all=0,come=0,other=0,kits=0,twice=0,taken=0,rule=0,by[3][2][2]{},ways[3][2][2]{};
    float nearest[2]{1,1};      // of a hand to the stick as it closes: of those that take it, and of those that push
    for(int key=0;key<int(std::size(keys));++key) for(int k=0;k<hands*2;++k){
        std::mt19937 dice{unsigned(k*197+key*104729)};
        std::uniform_real_distribution<float> some(-1,1);
        Pilot_ pilot(k/3);
        pilot.dt=k%3==0?1/45.f:k%3==1?1/90.f:1/144.f;
        const Vec face=plus(AuxSwitches::keyFace[keys[key]],{pilot.decks.off[1],0,0});
        const bool closed=k&1;              // points with the other fingers closed, or with an open hand
        const Hold how{-15+15*some(dice),12*some(dice),10*some(dice)};      // the finger goes down at it
        // The grip that puts the fingertip there.
        pilot.step({},how,0,0);
        GlovePose g;g.update(pilot.raw[1],pilot.pair.anchor());
        g.index=FingerPoint::straight;g.grip=FingerPoint::bent;
        const Vec tip=Ignition::fingertip(g,1);
        pilot=Pilot_(k/3);pilot.dt=k%3==0?1/45.f:k%3==1?1/90.f:1/144.f;
        const Vec aim=plus(minus(face,tip),{.008f*some(dice),0,.008f*some(dice)});
        const Vec start=k&2?plus(pilot.stick(),{.03f*some(dice),.02f*some(dice),.02f*some(dice)}):plus(places[k/4%std::size(places)].at,{});
        const Hold first=k&2?Hold{55,0,0}:places[k/4%std::size(places)].how;
        const bool near_=k&2;               // it was at the stick
        float squeeze=closed && !near_?.2f:0.f,shut=closed && !near_?1.f:.2f;
        const auto line=[&](Vec a,Hold x,Vec b,Hold y,float seconds){
            const int n=std::max(2,int(seconds/pilot.dt));
            for(int j=1;j<=n;++j){const float u=float(j)/n,e=u*u*u*(10-15*u+6*u*u);pilot.step(plus(a,scale(minus(b,a),e)),mix(x,y,e),squeeze,shut);}
        };
        if(near_) for(int j=0;j<5;++j) pilot.step(start,first,0,.2f);
        else line(plus(start,{-.10f,.25f,-.25f}),first,start,first,.4f);
        const Vec above=plus(aim,{0,.07f,0}),in=plus(aim,{0,-.012f-.010f*std::abs(some(dice)),0});
        line(start,first,above,how,.35f+.1f*some(dice));
        // 5 cm before the key the fingers of a hand from the stick are closed as well.
        const Vec before=plus(aim,{0,.045f,0});
        const float to=length(minus(before,pilot.stick()));
        if(closed && near_){line(above,how,before,how,.08f);squeeze=.2f;shut=1;}
        line(closed && near_?before:above,how,in,how,.16f+.06f*some(dice));
        const int now=pilot.pushed,what=pilot.which;
        line(in,how,above,how,.2f);
        ++all;come+=now==1 && what==key;other+=now==1 && what!=key;kits+=key!=2 && pilot.kits>0;twice+=pilot.pushed>1;taken+=pilot.levers.side[1].latched;
        ++ways[key][closed][near_];by[key][closed][near_]+=pilot.levers.side[1].latched;
        rule+=closed && near_ && to<=DeskKeys::atStick+.001f && pilot.levers.side[1].latched;
        if(closed && near_){float& f=nearest[pilot.levers.side[1].latched?0:1];f=pilot.levers.side[1].latched?std::max(f==1?0.f:f,to):std::min(f,to);}
    }
    for(int key=0;key<3;++key) for(int closed:{0,1}) for(int near_:{0,1}) if(by[key][closed][near_])
        std::printf("    %s, %s hand from %s: %d of %d took the stick\n",names[key],closed?"closed":"open",near_?"the stick":"elsewhere",by[key][closed][near_],ways[key][closed][near_]);
    std::printf("    a hand that closes before the key takes the stick up to %.0f mm from it, and pushes from %.0f mm\n",double(nearest[0]*1000),double(nearest[1]*1000));
    std::printf("  %d fingers that meant a key: %d pushed it, %d another (%d of them the repair kit), %d twice; %d hands took the stick instead, %d of them by the rule of 7 cm\n",all,come,other,kits,twice,taken,rule);
    REQUIRE(come*100>=(all-rule)*97 && other*200<=all && !kits && twice*200<=all && (taken-rule)*100<=all && rule*10<=all);
    return true;
}
// A hand that stands still over the keys with its finger on the trigger: the finger that goes out by itself pushes none (FingerPoint::pushes).
bool rests(){
    int all=0,pushed=0,kits=0,points=0;
    for(int k=0;k<hands*40;++k){
        std::mt19937 dice{unsigned(k*211+5)};
        std::uniform_real_distribution<float> some(-1,1);
        const int key=k%int(std::size(keys));
        Pilot_ pilot(k/3);
        const Vec face=plus(AuxSwitches::keyFace[keys[key]],{pilot.decks.off[1],0,0});
        const Hold how{10+45*some(dice),35*some(dice),35*some(dice)};
        pilot.step({},how,0,1,1);
        GlovePose g;g.update(pilot.raw[1],pilot.pair.anchor());
        g.index=FingerPoint::straight;
        const Vec off=Ignition::fingertip(g,1);
        const Vec at=minus(plus(face,{.011f*some(dice),.005f-.025f*(1+some(dice)),.011f*some(dice)}),off);
        // The hand itself is above the deck, and off the stick.
        g.basis.position=plus(g.basis.position,at);
        if(g.basis.position.y<face.y+.02f || length(minus(at,pilot.stick()))<StickKeys::clear) continue;
        pilot=Pilot_(k/3);
        for(int n=0;n<70;++n) pilot.step(at,how,0,1,1);
        ++all;pushed+=pilot.pushed>0;kits+=pilot.kits>0;points+=pilot.pointing>0;
    }
    std::printf("  %d hands that stand still over a key: %d point, %d pushed one, %d of them the repair kit\n",all,points,pushed,kits);
    REQUIRE(all>=500 && !pushed);
    return true;
}
}
int main(int argc,char** argv){
    if(argc>1) hands=std::atoi(argv[1]);
    if(hands<1) return 2;
    if(argc>2) guarded=std::atoi(argv[2])!=0;       // 0: how it would be without stick_keys.hpp
    const bool a=passing(),b=meant(),c=rests();
    std::printf("stick keys: passing %s, meant %s, standing still %s\n",a?"ok":"FAILED",b?"ok":"FAILED",c?"ok":"FAILED");
    return a && b && c?0:1;
}
