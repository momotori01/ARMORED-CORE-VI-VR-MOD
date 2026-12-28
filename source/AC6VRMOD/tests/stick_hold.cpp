// A hand that holds a stick holds it until it opens (BACKLOG 137), and on an Index it is open when the fingers hardly touch the
// controller any more (139). With hands as people have them: they shake, rest a finger, swing the whole arm, and go out of the sight of
// the headset for some pictures. CPU only.
#include "lean_hand.hpp"
#include "controls.hpp"
#include "stick_leave.hpp"
#include <cstdio>
#include <random>
#include <vector>

namespace {
using namespace ac6;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"stick_hold:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float frame=1.f/90;
Rot about(Vec axis,float angle){
    axis=scale(axis,1/std::sqrt(dot(axis,axis)));
    const float s=-std::sin(angle/2);
    return {axis.x*s,axis.y*s,-axis.z*s,std::cos(angle/2)};
}
struct Pilot {
    Pair pair{};
    Levers levers{};
    HandInput raw[2]{};
    Vec by[2]{};
    bool gone[2]{};
    float out[2]{};
    std::mt19937 dice{7};
    float t{};
    Vec stood[2]{};                                 // the stick has come to the hand here,
    Rot first[2]{{0,0,0,1},{0,0,0,1}};              // and that was how it was turned
    explicit Pilot(bool force,bool toggle=false,float open=0){
        pair.panel={{0,0,0,1},{0,0,-2}};
        levers.toggle=toggle;
        for(auto& h:raw){h.force=force;if(force) h.fingers=open;}
        step();
    }
    float shut() const {return raw[0].force?.10f:.75f;}
    // The squeeze, and what the fingers of an Index are felt to do before and after it.
    void hand(int i,float pressure,float fingers){raw[i].pressure=pressure;if(raw[i].force) raw[i].fingers=fingers;}
    void step(){
        t+=frame;
        const auto anchor=pair.anchor();
        std::uniform_real_distribution<float> some(-1,1);
        for(int i=0;i<2;++i){
            auto& h=raw[i];
            h.tracked=h.oriented=!gone[i];
            out[i]=gone[i]?out[i]+frame:0;
            h.unseen=gone[i] && levers.side[i].latched?out[i]:0;    // Display::sampleGrips
            // The tremor of a hand: 1 to 2 mm at 10 Hz, and the noise of the tracking.
            const float shake=.0015f*std::sin(62.8f*t+i);
            const Vec seen=minus(plus(plus(grips[i],by[i]),{shake,.7f*shake,-shake+.0002f*some(dice)}),eyePoint);
            h.position=gone[i]?Vec{}:plus(anchor.position,rotate(anchor.orientation,{seen.x,seen.y,2-seen.z}));
            h.rotation=Handle::times(anchor.orientation,Handle::times(leansWith(minus(by[i],stood[i]),levers.side[i].twist),first[i]));
        }
        levers.update(raw,pair);
    }
    void steps(int n){while(n--) step();}
    void take(int i){
        hand(i,0,0);step();
        hand(i,shut(),1);step();
        if(levers.toggle){hand(i,0,1);step();}
    }
    bool on(int i) const {return levers.side[i].latched;}
    XrVector2f axis(int i) const {return levers.side[i].axis;}
    // As Cockpit::track draws it.
    GlovePose glove(int i) const {
        GlovePose g;
        g.update(raw[i],pair.anchor());
        if(on(i) && !g.visible) g.unseen(raw[i]);
        if(on(i)) g.onHandle(i,levers.side[i].lean(),false,levers.side[i].turn());
        return g;
    }
};
bool same(Vec a,Vec b,float e){const Vec d=minus(a,b);return dot(d,d)<e*e;}

// The whole arm goes anywhere, as far as an arm does and further: the stick stays in the hand, says how the hand leans, and is drawn in it.
bool anywhere(){
    for(bool force:{true,false}) for(bool toggle:{false,true}) for(bool twist:{false,true}) for(int i:{0,1}){
        std::mt19937 dice{unsigned(i+2*toggle)};
        std::uniform_real_distribution<float> some(-1,1);
        for(int run=0;run<40;++run){
            Pilot s(force,toggle);
            s.levers.select(false,twist);
            s.take(i);
            REQUIRE(s.on(i));
            Vec way{some(dice),some(dice),some(dice)};
            way=scale(way,1/std::sqrt(dot(way,way)));
            for(float d=0;d<2.2f;d+=.03f){          // 2.7 m/s
                s.by[i]=scale(way,d);s.step();
                REQUIRE(s.on(i));
                const auto g=s.glove(i);
                GlovePose there;
                there.visible=true;
                there.onHandle(i,s.levers.side[i].lean(),false,s.levers.side[i].turn());
                REQUIRE(g.visible && same(g.basis.position,there.basis.position,1e-5f));
                if(d>.45f && !(twist && i)){
                    const auto a=s.axis(i);
                    const float level=std::hypot(way.x,way.z),n=std::hypot(a.x,a.y);
                    REQUIRE(level<.35f || (n>.999f && std::abs(a.x/n-way.x/level)<.05f && std::abs(a.y/n-way.z/level)<.05f));
                }
            }
            s.by[i]={};s.step();
            REQUIRE(s.on(i) && s.axis(i).x==0 && s.axis(i).y==0);     // back where it began, it stands in the middle again
            // Only the hand that opens lets go, wherever it is; and far away it takes nothing.
            s.by[i]=scale(way,.6f);s.step();
            if(toggle){s.hand(i,s.shut(),1);s.step();s.hand(i,0,0);s.step();}
            else{s.hand(i,0,0);s.step();}
            REQUIRE(!s.on(i));
            s.hand(i,1,1);s.step();
            REQUIRE(!s.on(i));
            s.by[i]={};s.step();
            REQUIRE(!s.on(i));
        }
    }
    return true;
}
// Out of sight for 1 to 20 pictures again and again while the arm swings, and back at another place.
bool gaps(){
    std::mt19937 dice{3};
    for(bool force:{true,false}) for(bool toggle:{false,true}) for(int i:{0,1}){
        Pilot s(force,toggle);
        s.take(i);
        for(int k=0;k<200;++k){
            s.by[i]={.7f*std::sin(k*1.3f),.4f*std::sin(k*.7f),.6f*std::cos(k*.9f)};
            s.gone[i]=true;
            for(unsigned n=1+dice()%20;n--;){s.step();REQUIRE(s.on(i) && s.glove(i).visible);}
            s.gone[i]=false;
            for(unsigned n=1+dice()%5;n--;){s.step();REQUIRE(s.on(i));}
        }
        s.gone[i]=true;s.step();
        s.hand(i,0,0);if(toggle){s.hand(i,s.shut(),1);s.step();}
        s.step();
        REQUIRE(!s.on(i));
    }
    return true;
}
// An Index. The squeeze takes hold at a tenth as before; it may then end, and the hand may rest with hardly a finger on it.
bool resting(){
    for(int i:{0,1}) for(float nothing:{0.f,.04f,.12f,.22f,.30f}){      // what the controller says of an open hand
        Pilot s(true,false,nothing);
        s.steps(5);
        s.hand(i,.095f,1);s.steps(5);
        REQUIRE(!s.on(i));                                              // to take hold it needs the squeeze
        s.hand(i,.10f,1);s.step();
        REQUIRE(s.on(i));
        const float least=std::clamp(nothing+Squeeze::open,Squeeze::light,Squeeze::worn);
        for(int k=0;k<900;++k){                                         // ten seconds, the fingers wander
            s.hand(i,0,least+.02f+.45f*(1+std::sin(k*.21f))*(1-least)/2);
            s.by[i]={.3f*std::sin(k*.05f),0,.5f*std::sin(k*.03f)};
            s.step();
            REQUIRE(s.on(i));
        }
        // The fingers come off: at once, and it is not taken again by a touch.
        s.hand(i,0,nothing+.05f);s.by[i]={};s.step();
        REQUIRE(!s.on(i));
        for(float f:{.3f,.8f,1.f}){s.hand(i,.03f,f);s.steps(10);REQUIRE(!s.on(i));}
        s.hand(i,.2f,1);s.step();
        REQUIRE(s.on(i));
    }
    // A hand that opens in a tenth of a second, however tight it was.
    for(float tight:{.1f,.4f,1.f}){
        Pilot s(true);
        s.take(0);
        s.hand(0,tight,1);s.steps(20);
        int n=0;
        for(;s.on(0) && n<30;++n){s.hand(0,std::max(0.f,tight-n*.25f),std::max(0.f,1-n*.12f));s.step();}
        REQUIRE(!s.on(0) && n<=9);
    }
    // Drift: the sensor says .28 of the open hand from now on. The grip after the next free moment lets go at that.
    {
        Pilot s(true);
        s.take(0);REQUIRE(s.on(0));
        s.hand(0,0,.10f);s.step();REQUIRE(!s.on(0));
        s.take(0);s.levers.clear();                                     // a menu came, the fingers stay where they are
        s.hand(0,0,.9f);s.steps(3);
        s.hand(0,.2f,1);s.step();REQUIRE(s.on(0));                      // squeezed anew without having opened
        s.hand(0,0,.6f);s.steps(9);REQUIRE(s.on(0));
        s.hand(0,0,.2f);s.step();REQUIRE(!s.on(0));
        s.hand(0,0,.28f);s.steps(9);
        for(int k=0;k<2;++k){                                           // .2 was the least of the time before the first
            s.hand(0,.2f,1);s.step();REQUIRE(s.on(0));
            s.hand(0,0,.28f);s.step();REQUIRE(!s.on(0));
            s.steps(5);
        }
    }
    // One whose fingers are never felt to open, or that feels none: the squeeze alone, as it was.
    for(float felt:{1.f,.7f,-1.f}){
        Pilot s(true);
        for(auto& h:s.raw) h.fingers=felt;
        s.levers={};
        s.hand(0,0,felt);s.step();s.hand(0,.10f,felt);s.step();REQUIRE(s.on(0));
        s.hand(0,.051f,felt);s.step();REQUIRE(s.on(0));
        s.hand(0,.05f,felt);s.step();REQUIRE(!s.on(0));
    }
    // A grip that is measured by its travel does not ask the fingers.
    {
        Pilot s(false);
        s.take(0);
        for(auto& h:s.raw) h.fingers=1;
        s.raw[0].pressure=.36f;s.steps(5);REQUIRE(s.on(0));
        s.raw[0].pressure=.35f;s.step();REQUIRE(!s.on(0));
    }
    // On toggle a resting hand can always squeeze again.
    {
        Pilot s(true,true);
        s.take(0);REQUIRE(s.on(0));
        s.hand(0,0,1);s.steps(90);REQUIRE(s.on(0));
        s.hand(0,.10f,1);s.step();REQUIRE(!s.on(0));
        s.hand(0,0,1);s.step();s.hand(0,.10f,1);s.step();REQUIRE(s.on(0));
    }
    return true;
}
// The cabin laid anew round the pilot (a recentre), or not seen for a while: the sticks stand as they stood.
bool relaid(){
    for(bool twist:{false,true}) for(float yaw:{0.f,.6f,-2.5f}) for(Vec to:{Vec{},Vec{.3f,-.2f,.5f}}){
        Pilot s(true);
        s.levers.select(false,twist);
        s.take(0);s.take(1);
        s.by[0]={.03f,0,.05f};s.by[1]={-.02f,.01f,-.04f};s.step();
        const auto turned=[&](Rot more){
            const auto anchor=s.pair.anchor();
            const Rot a=anchor.orientation,b=more;
            const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
            return Rot{w.x,w.y,w.z,a.w*b.w-dot(u,v)};
        };
        if(twist){s.raw[1].rotation=turned(about({0,1,0},.3f));s.levers.update(s.raw,s.pair);}
        const XrVector2f was[2]{s.axis(0),s.axis(1)};
        REQUIRE(std::hypot(was[0].x,was[0].y)>.3f && std::hypot(was[1].x,was[1].y)>.3f);
        s.pair.panel={about({0,1,0},yaw),plus(s.pair.panel.position,to)};       // the hands stay where they are in the room
        const Levers held=s.levers;
        s.levers.clear();
        REQUIRE(!s.on(0) && !s.on(1));
        s.levers.relay(held);
        for(int n=0;n<3;++n){
            s.levers.update(s.raw,s.pair);
            for(int i=0;i<2;++i) REQUIRE(s.on(i) && std::hypot(s.axis(i).x-was[i].x,s.axis(i).y-was[i].y)<2e-3f);
        }
        // The other way: everything else let go, these stay, and go on at once.
        const Levers again=s.levers;
        s.levers.clear();s.levers.keep(again);
        const Levers kept=s.levers;
        s.levers.clear();s.levers.keepEarly(kept);s.levers.seen();s.levers.early(false);
        s.levers.update(s.raw,s.pair);
        for(int i=0;i<2;++i) REQUIRE(s.on(i) && !s.levers.side[i].early && !s.levers.side[i].kept && std::hypot(s.axis(i).x-was[i].x,s.axis(i).y-was[i].y)<2e-3f);
        const Levers once=s.levers;
        s.levers.clear();s.levers.keepEarly(once);
        REQUIRE(!s.on(0) && !s.on(1));
    }
    return true;
}
// What the stick stands on is moved to the hand, or with it: upright there, and from there as after a fresh grip.
bool recentred(){
    for(bool twist:{false,true}) for(int i:{0,1}){
        Pilot s(true);
        s.levers.select(false,twist);
        s.levers.side[i].recentre();REQUIRE(!s.on(i));
        s.take(i);
        const Vec to{.05f,.02f,-.04f},push{.01f,0,.09f};
        s.by[i]=push;s.step();const auto fresh=s.axis(i);
        s.by[i]=to;s.step();REQUIRE(std::hypot(s.axis(i).x,s.axis(i).y)>.3f);
        const Handle was=s.levers.side[i];
        s.levers.side[i].recentre();
        s.first[i]=leansWith(to,s.levers.side[i].twist);s.stood[i]=to;
        REQUIRE(s.on(i) && s.axis(i).x==0 && s.axis(i).y==0);
        for(int n=0;n<20;++n){s.step();REQUIRE(s.on(i) && s.axis(i).x==0 && s.axis(i).y==0);}
        s.by[i]=plus(to,push);s.step();
        REQUIRE(std::hypot(s.axis(i).x-fresh.x,s.axis(i).y-fresh.y)<.06f);     // the tremor
        // Moved along with the hand it says what it said.
        s.levers.side[i]=was;s.levers.side[i].shift({.2f,.1f,-.3f});
        s.by[i]=s.stood[i]=plus(to,Vec{.2f,.1f,-.3f});s.step();
        REQUIRE(s.on(i) && std::hypot(s.axis(i).x-was.axis.x,s.axis(i).y-was.axis.y)<.06f);
    }
    return true;
}
// Who points at a switch has the other fingers closed. A hand that has gone from its stick to one, and does not squeeze, means the switch;
// before the start, when a stick does nothing, a closed one too. And an open hand that is felt as a third of one is open when it has left.
bool pointing(){
    std::vector<Vec> faces;
    for(const Vec v:Ignition::buttons) faces.push_back(v);
    const size_t starts=faces.size();
    for(const Vec v:AuxSwitches::buttons) faces.push_back(v);
    for(const Vec v:AuxSwitches::keyFace) faces.push_back(v);
    for(int k=0;k<PanelButtons::Count;++k) faces.push_back(PanelButtons::face(k));
    for(int k=0;k<OptionPad::Count;++k) faces.push_back(OptionPad::face(k));
    int flown=0,dark=0,near_=0;
    for(int i:{0,1}) for(size_t n=0;n<faces.size();++n) for(bool toggle:{false,true}) for(bool idle:{false,true}) for(float squeeze:{0.f,.2f}){
        Pilot s(true,toggle);
        StickLeave leave;
        s.raw[0].hold=handhold::of({},0);s.raw[1].hold=handhold::of({},1);
        s.take(i);s.steps(5);REQUIRE(s.on(i));
        const auto frames=[&](int count){           // as Cockpit::track does it: how many until the stick is let go of
            for(int k=1;k<=count;++k){
                s.step();
                if(leave.update(i,s.levers.side[i],s.raw[i],s.pair.anchor(),toggle,idle,true,frame)) s.levers.side[i].clear(true);
                if(!s.on(i)) return k;
            }
            return 0;
        };
        s.hand(i,toggle?0:squeeze,.8f);
        const auto tip=[&]{GlovePose g;g.update(s.raw[i],s.pair.anchor());g.index=.35f;return Ignition::fingertip(g,i);};
        // The finger goes to the switch, 3 cm short of it.
        const Vec to=minus(plus(faces[n],{0,.01f,-.03f}),tip());
        const float far_=std::sqrt(dot(to,to));
        s.by[i]=to;
        const int let=frames(60);
        const bool may=idle?far_>.12f:!toggle && squeeze==0 && far_>.17f;
        const bool stays=idle?far_<.08f:toggle || squeeze>0 || far_<.13f;
        if(may) REQUIRE(let && (idle?let<=2:let>=10 && let<=14));
        if(stays) REQUIRE(!let);
        if(may && idle && n<starts) ++dark;
        if(may && !idle) ++flown;
        if(stays && !toggle && !squeeze) ++near_;
        if(let){
            // It does not take the stick again on the way back until it is squeezed anew.
            s.by[i]={};REQUIRE(!frames(0));s.steps(20);REQUIRE(!s.on(i));
            s.hand(i,0,.8f);s.steps(3);s.hand(i,.2f,1);s.step();REQUIRE(s.on(i));
        }
    }
    REQUIRE(flown>=20 && dark>=40);
    // Without the switches (a menu, nothing mapped) nothing is let go of, and a stroke over the panels does not count.
    for(int i:{0,1}){
        Pilot s(true);StickLeave leave;s.take(i);s.hand(i,0,.8f);
        const auto run=[&](bool may,int count,const auto& path){for(int k=0;k<count;++k){s.by[i]=path(k*frame);s.step();
            if(leave.update(i,s.levers.side[i],s.raw[i],s.pair.anchor(),false,false,may,frame)) s.levers.side[i].clear(true);}return s.on(i);};
        REQUIRE(run(false,300,[&](float t){return Vec{(i?-1.f:1.f)*.4f*std::sin(t),.1f*std::sin(2*t),.4f*std::sin(1.3f*t)};}));
        REQUIRE(run(true,400,[&](float t){return Vec{0,.02f*std::sin(9*t),-.30f*std::abs(std::sin(5*t))};}));       // pulled, again and again
        // Open, but felt as .3: at the stick it stays for a finger that rests; on the lap it has let go.
        s.hand(i,0,.3f);
        REQUIRE(run(true,200,[&](float){return Vec{};}));
        REQUIRE(!run(true,40,[&](float){return Vec{0,-.05f,-.30f};}));
        // A finger that rests keeps it, however far, when no more than that has come off.
        s.by[i]={};s.hand(i,0,0);s.step();s.take(i);s.hand(i,0,.55f);
        REQUIRE(run(false,300,[&](float){return Vec{0,-.05f,-.35f};}));
    }
    std::printf("pointing: %d switches in flight, %d of the start, %d next to the stick\n",flown,dark,near_);
    return true;
}
}
int main(){
    if(!anywhere() || !gaps() || !resting() || !relaid() || !recentred() || !pointing()) return 1;
    std::puts("PASS stick hold: 640 arms that swing away, 1600 gaps, resting and drifting fingers, recentre, pointing");
}
