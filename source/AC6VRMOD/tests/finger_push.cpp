// BACKLOG 105: "the buttons cannot be pushed unless very gently". Every control of the cabin that a finger works, pushed as a hand in
// the air does it: up to 2 m/s, up to a centimetre beside the middle, at an angle, however the hand is turned, centimetres past the
// face, one after the other without a pause. Each push counts once, on the one that is meant, and on no other.
// No line of the run with the headset (2026-12-24) says where the hands were; speeds, angles and distances are chosen here.
// BACKLOG 128: a place is as large as what is drawn of it, and the pad of a fingertip more, 5 mm. A push up to the edge of what is drawn counts, one
// that goes in 6 mm beside it does nothing, and a finger that only touches or trembles pushes nothing.
//   finger_push [pushes]     prints a table; 0 = all good. It also builds against the version before, which misses most of them.
#include "arm_trace_controls.hpp"
#include "ally_button.hpp"
#include "option_pad.hpp"
#include "panel_buttons.hpp"
#include "voice_panel.hpp"
#include <cstdio>
#if __has_include("../src/body_size.hpp")
#include "../src/body_size.hpp"
// The shortest pilot, the usual one, the tallest: whoever sits there, the controls are pushed the same way.
template<class Do> void everySize(Do&& go){
    const int usual=ac6::bodysize::step;
    for(int size:{0,usual,int(ac6::bodysize::kCm.size())-1}){ac6::bodysize::step=size;std::printf("%d cm\n",ac6::bodysize::kCm[size_t(size)]);go();}
    ac6::bodysize::step=usual;
}
#else
template<class Do> void everySize(Do&& go){go();}
#endif
#include <cstdlib>
#include <map>
#include <random>
#include <string>
using namespace ac6;
namespace {
enum Kind : int { Tab,Key,Toggle,Start,Access,Auto,Override,Mute,System,Nine,Trace,Com,Desk,Reboot,Kinds };
constexpr const char* names[Kinds]={"LEFT/PILOT/RIGHT","ARM/RDY","BATT/MAIN","IGNITION","ACCESS","ALLY TAG","IFF OVERRIDE","MUTE","SYSTEM","3x3","ARM TRACE","COM","DESK","REBOOT"};   // Auto: the key under ACCESS. DESK: ACCESS, AUTO SCAN, REPAIR KIT
struct Control {Kind kind; int n;};
std::vector<Control> all(){
    std::vector<Control> c;
    for(int k=0;k<3;++k) c.push_back({Tab,k});
    for(int k=0;k<2;++k) c.push_back({Key,k});
    for(int k=0;k<3;++k) c.push_back({Toggle,k});
    c.push_back({Start,0});c.push_back({Access,0});c.push_back({Auto,0});c.push_back({Override,0});c.push_back({Mute,0});c.push_back({System,0});
    for(int k=0;k<9;++k) c.push_back({Nine,k});
    for(int k=0;k<2;++k) c.push_back({Trace,k});
    c.push_back({Com,0});
    for(int k=0;k<3;++k) c.push_back({Desk,k});
    c.push_back({Reboot,0});
    return c;
}
struct Cabin {
    Ignition ignition;
    AuxSwitches aux;
    AllyButton ally;
    PanelButtons buttons;
    OptionPad nine;
    armtrace::Panel trace;
    VoicePanel voice;
    std::array<int,64> count{};     // see index()
    float turned_{.65f};            // VOL, as the last finger has left it
    static int index(Kind k,int n){constexpr int first[Kinds]={0,3,5,8,9,10,11,12,13,14,23,25,26,29};return first[k]+n;}
    bool cold{};                    // the toggles of the start are to be put up: the keys before the stick are dead. Else those are up
    void frame(const GlovePose (&hands)[2],float dt){
        GlovePose drawn[2]{hands[0],hands[1]};
        float was[Ignition::switches];
        std::copy_n(ignition.travel,Ignition::switches,was);
        ignition.legacyPause=true;
        ignition.update(drawn,dt);
        for(int k=0;k<Ignition::switches;++k) if(was[k]<1 && ignition.travel[k]==1) ++count[size_t(k)];
        count[size_t(index(Start,0))]+=ignition.pausePulse || ignition.started;
        count[size_t(index(System,0))]+=buttons.update(PanelButtons::System,drawn,dt,true);
        count[size_t(index(Reboot,0))]+=buttons.update(PanelButtons::Reboot,drawn,dt,true);
        const unsigned mask=trace.mask();
        trace.update(drawn,dt,true);
        for(int k=0;k<2;++k) count[size_t(index(Trace,k))]+=(mask^trace.mask())>>k&1;
        aux.update(drawn,dt,true,true);
        count[size_t(index(Access,0))]+=aux.detachHand>=0;
        count[size_t(index(Desk,0))]+=!cold && aux.pulse==AuxSwitches::Scan;
        count[size_t(index(Auto,0))]+=aux.tagHand>=0;
        count[size_t(index(Desk,1))]+=!cold && aux.autoHand>=0;
        count[size_t(index(Desk,2))]+=!cold && aux.repairHand>=0;
        for(int k=AuxSwitches::LeftArm;k<AuxSwitches::Count;++k) count[40]+=aux.pulse==AuxSwitches::Slot(k);
        count[size_t(index(Override,0))]+=ally.update(drawn,dt,true);
        nine.update(drawn,dt,true);
        if(nine.pressed>=0) ++count[size_t(index(Nine,std::exchange(nine.pressed,-1)))];
        const bool com=voice.enabled;
        for(int i=0;i<2;++i) voice.taken[i]=ignition.busy(i);
        voice.update(drawn,dt,true);
        count[size_t(index(Com,0))]+=com!=voice.enabled;
        if(!voice.adjusting()) turned_=voice.volume;
        count[size_t(index(Mute,0))]+=buttons.update(PanelButtons::Mute,drawn,dt,true);
    }
    // VOL is no push: what counts is where it stands afterwards.
    static std::string label(size_t i){
        for(int k=Kinds-1;k>=0;--k) if(int(i)>=index(Kind(k),0) && i<30) return std::string(names[k])+" "+std::to_string(int(i)-index(Kind(k),0));
        return i==40?"a purge rocker":"VOL";
    }
    // All of the start-up switches down but one, so that every push of one can be seen; the starter with its power on.
    void ready(const Control& c){
        for(int k=0;k<Ignition::switches;++k) ignition.travel[k]=c.kind==Start?1.f:0.f;
        ignition.powered=true;
        ignition.reveal=1;
        ignition.seconds=Ignition::endAt;
        count.fill(0);
    }
};
Vec unit(Vec v){return scale(v,1/std::sqrt(dot(v,v)));}
struct Dice {
    std::mt19937 g;
    float in(float a,float b){return std::uniform_real_distribution<float>(a,b)(g);}
    int of(int n){return int(std::uniform_int_distribution<int>(0,n-1)(g));}
};
// The hand as a controller may be held: turned about all three axes, the fingertip where it is wanted.
GlovePose hand(Vec tip,int side,Vec turn){
    GlovePose g;
    g.visible=true;
    g.index=.15f;
    g.grip=.9f;
    for(Vec* v:{&g.basis.right,&g.basis.up,&g.basis.forward}){
        *v=turned(*v,{0,0,1},turn.z);
        *v=turned(*v,{1,0,0},turn.x);
        *v=turned(*v,{0,1,0},turn.y);
    }
    g.basis.position=minus(tip,Ignition::fingertip(g,side));
    return g;
}
// Where it is, and the ways a finger may go at it.
struct Aim {Vec face,push; float wide=.010f,high=.010f;};       // and so far beside the middle a finger is on what is drawn
Aim aim(const Cabin& c,const Control& w,Dice& d){
    switch(w.kind){
    case Tab:       // down from above, or into the slope from the seat
        if(d.of(2)) return {Ignition::buttons[w.n],unit({0,-1,d.in(0,.5f)}),.010f,.0045f};
        return {Ignition::buttons[w.n],Ignition::push[w.n],.010f,.008f};
    case Key: return {Ignition::buttons[Ignition::Arm+w.n],Ignition::push[Ignition::Arm+w.n]};
    case Toggle:{
        const Vec at=Ignition::buttons[Ignition::BattLeft+w.n];
        if(d.of(2)) return {at,{0,-1,0},.0085f,.0085f};
        return {{at.x,at.y-.012f,at.z-.0038f},{0,0,1},.0085f};      // pushed over
    }
    case Start: return {Ignition::buttons[Ignition::Starter],{0,0,1}};
    case Access: return {ScanPanel::upper,ScanPanel::push};
    case Auto: return {ScanPanel::lower,ScanPanel::push};
    case Override: return {AllyButton::face,AllyButton::push};
    case Mute: return {PanelButtons::face(PanelButtons::Mute),PanelButtons::push};
    case System: return {PanelButtons::face(PanelButtons::System),PanelButtons::push};
    case Reboot: return {PanelButtons::face(PanelButtons::Reboot),PanelButtons::push,.0060f,.0060f};
    case Nine: return {OptionPad::face(w.n),OptionPad::push};
    case Trace: return {c.trace.tip(unsigned(w.n)),scale(VoicePanel::out,-1)};
    case Desk: return {AuxSwitches::keyFace[AuxSwitches::DeskAccess+w.n],AuxSwitches::keyPush[AuxSwitches::DeskAccess+w.n]};
    default: return {c.voice.tip(),scale(VoicePanel::up,c.voice.enabled?-1.f:1.f)};
    }
}
struct Try {float speed,beside,tilt,rate,past;};
}

int pushAll(int pushes){
    Dice d{std::mt19937(1224)};
    const auto controls=all();
    int bad=0;
    int missed[Kinds]{},twice[Kinds]{},others[Kinds]{},tried[Kinds]{};
    int bySpeed[4][2]{},byBeside[2][2]{};
    std::map<std::string,int> wrong;
    Cabin c;
    int side=0;
    Vec at{-.2f,.62f,.20f};
    c.voice.set(true);
    c.turned_=c.voice.volume;
    std::printf("%d pushes, .2 to 2 m/s, up to 10 mm beside, up to 40 degrees askew, 45 to 120 pictures\n",pushes);
    for(int n=0;n<pushes;++n){
        const auto w=controls[size_t(n%int(controls.size()))];
        // A new pair of hands now and then; else on from where the last push has left the finger.
        const bool fresh=d.of(8)==0;
        if(fresh){side=d.of(2);at={side?.2f:-.2f,.62f,.20f};c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.trace.reset(true);c.voice.release();}
        c.ready(w);
        const Aim a=aim(c,w,d);
        const Vec x{1,0,0},y{0,a.push.z,-a.push.y};
        Try t{d.in(.2f,2.f),d.in(0,.010f),d.in(0,.70f),float(std::array{45,60,72,75,80,90,120}[size_t(d.of(7))]),d.in(.010f,.080f)};
        const float turn=d.in(0,6.2831853f),lean=d.in(0,6.2831853f);
        // Askew: the way it goes. Beside: where it goes through the face.
        Vec way=unit(plus(scale(a.push,std::cos(t.tilt)),scale(plus(scale(x,std::cos(lean)),scale(y,std::sin(lean))),std::sin(t.tilt))));
        Vec off=scale(plus(scale(x,std::cos(turn)),scale(y,std::sin(turn))),t.beside);
        if(w.kind==Toggle && a.push.z>.5f) off.y=std::max(off.y,-.008f);
        if(const float over=std::max(std::abs(off.x)/a.wide,std::abs(dot(off,y))/a.high);over>1) off=scale(off,1/over);
        if(w.kind==Com){
            // Taken along from its one side to the other: past its end, not at its foot.
            way=unit(plus(scale(a.push,1),plus(scale(x,.3f*std::sin(lean)),scale(VoicePanel::out,.3f*std::cos(lean)))));
            off=plus(scale(x,t.beside*std::cos(turn)),scale(VoicePanel::out,-.008f+t.beside*std::sin(turn)));
            t.past=d.in(.012f,.035f);
        }
        // REPAIR KIT, of which there are few: who slides off its side by 3 cm has not pushed it, nor who ends deep under ACCESS (AuxSwitches::ends, desk_keys.cpp).
        if(w.kind==Desk && w.n==2) t.past=std::min(t.past,.030f/std::max(.01f,std::tan(t.tilt)));
        const Vec through=plus(a.face,off);
        if(w.kind==Desk && w.n==2) for(int n=0;n<40;++n){
            const float down=t.past/std::max(.5f,dot(way,a.push))*-way.y,left=-(off.x+way.x*t.past/std::max(.5f,dot(way,a.push)))-.0122f;
            if(down<.015f || left<std::clamp(.030f-(down-.015f),.005f,.030f)-.002f) break;
            t.past-=.002f;
        }
        const float before=w.kind==Com?.035f:.045f;
        const Vec from=minus(through,scale(way,before)),to=plus(through,scale(way,t.past/std::max(.5f,dot(way,a.push))));
        // How the hand is held: it points anywhere from straight up to straight down, rolled and turned to either side.
        const Vec held{d.in(-1.4f,1.4f),d.in(-.9f,.9f),d.in(-1.6f,1.6f)};
        const float dt=1/t.rate;
        float rest=d.in(0,dt);
        GlovePose hands[2];
        const auto go=[&](Vec a_,Vec b,float speed){
            // From rest to rest, `speed` at the fastest.
            const Vec way_=minus(b,a_);
            const float length=std::sqrt(dot(way_,way_)),time=std::max(.02f,1.875f*length/speed);
            for(;rest<time;rest+=dt){
                const float u=rest/time,s=u*u*u*(10+u*(6*u-15));
                hands[side]=hand(plus(a_,scale(way_,s)),side,held);
                c.frame(hands,dt);
            }
            rest-=time;
            at=b;
        };
        // Up from the panel, over, down to the start of the push, in, out. A real hand does it in one go.
        const Vec panel{0,.6707f,-.74171f};
        const float over=w.kind==Com?.08f:.03f;     // the lever stands 34 mm out of the panel: a hand goes to it from over it
        if(!fresh) go(at,plus(at,scale(panel,over)),1.5f);
        go(at,plus(from,scale(panel,over)),1.8f);
        go(at,from,1.2f);
        // What this one has done on the way counts: a tab that the finger has flipped up as it came is up.
        const int mine=Cabin::index(w.kind,w.n),early=c.count[size_t(mine)];
        c.count.fill(0);
        c.count[size_t(mine)]=early;
        const float volume=c.turned_;
        for(int k=0;k<Ignition::switches;++k) if(w.kind!=Start && k!=mine) c.ignition.travel[k]=w.kind==Desk && k>=Ignition::BattLeft?1.f:0.f;
        c.cold=w.kind==Toggle;
        go(from,to,t.speed);
        if(d.of(3)) for(int i=d.of(12);i>=0;--i){hands[side]=hand(plus(to,{d.in(-.001f,.001f),d.in(-.001f,.001f),d.in(-.001f,.001f)}),side,held);c.frame(hands,dt);}
        if(w.kind==Com) go(to,plus(to,scale(VoicePanel::out,.07f)),t.speed);
        else go(to,from,t.speed);
        const int hit=c.count[size_t(mine)];
        c.count[41]=std::abs(c.turned_-volume)>1e-6f;
        int rest_=0;
        for(size_t i=0;i<c.count.size();++i) if(int(i)!=mine && c.count[i]){rest_+=c.count[i];++wrong[std::string(names[w.kind])+" -> "+Cabin::label(i)];}
        const bool good=hit==1 && !rest_;
        ++tried[w.kind];
        missed[w.kind]+=hit==0;twice[w.kind]+=hit>1;others[w.kind]+=rest_>0;
        const int v=std::min(3,int(t.speed/.5f));
        ++bySpeed[v][0];bySpeed[v][1]+=!good;
        ++byBeside[t.beside>.005f][0];byBeside[t.beside>.005f][1]+=!good;
        if(!good && ++bad<=6) std::printf("  %s %d: %d times, others %d. %.2f m/s, %.1f mm beside, %.0f degrees, %.0f pictures, %.0f mm past\n",names[w.kind],w.n,hit,rest_,
                                          double(t.speed),double(t.beside*1000),double(t.tilt*57.3f),double(t.rate),double(t.past*1000));
    }
    for(const auto& [what,times]:wrong) std::printf("  %s: %d\n",what.c_str(),times);
    std::printf("%-18s %7s %7s %7s %7s\n","","pushes","nothing","twice","others");
    for(int k=0;k<Kinds;++k) std::printf("%-18s %7d %7d %7d %7d\n",names[k],tried[k],missed[k],twice[k],others[k]);
    for(int v=0;v<4;++v) std::printf("%.1f to %.1f m/s: %d of %d wrong\n",v*.5,v*.5+.5,bySpeed[v][1],bySpeed[v][0]);
    std::printf("up to 5 mm beside: %d of %d wrong, 5 to 10 mm: %d of %d wrong\n",byBeside[0][1],byBeside[0][0],byBeside[1][1],byBeside[1][0]);
    // What is no push: past the faces without going through them, along behind them, and a finger that rests on one and trembles.
    int false_=0,slides=0;
    for(int n=0;n<3000;++n){
        const auto w=controls[size_t(n%int(controls.size()))];
        if(w.kind==Com) continue;
        c.ready(w);
        const Aim a=aim(c,w,d);
        const Vec y{0,a.push.z,-a.push.y};
        const float turn=d.in(0,6.2831853f),height=n%3==0?d.in(-.030f,-.004f):n%3==1?d.in(.008f,.05f):0.f;
        // A toggle goes over ahead: past those from side to side only.
        const bool flips=w.kind==Toggle;
        const Vec side_=flips?Vec{turn<3.14f?1.f:-1.f,0,0}:plus(scale({1,0,0},std::cos(turn)),scale(y,std::sin(turn)));
        const Vec middle=plus(a.face,scale(a.push,height));
        GlovePose hands[2];
        c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.trace.reset(true);c.voice.release();
        if(n%3==2){
            // On it, pushed once, then a hand that is never quite still.
            for(float z:{-.04f,-.02f,.0f,.008f}){hands[0]=hand(plus(a.face,scale(a.push,z)),0,{});c.frame(hands,1/90.f);}
            c.count.fill(0);
            if(w.kind==Tab || w.kind==Key || w.kind==Toggle) continue;
            for(int i=0;i<90;++i){hands[0]=hand(plus(a.face,scale(a.push,.006f+d.in(-.004f,.004f))),0,{});c.frame(hands,1/90.f);}
        }else{
            // In from the side, behind the faces or in front of them.
            for(float s=-.030f;s<=.030f;s+=.006f){
                hands[0]=hand(plus(middle,scale(side_,s)),0,{});
                c.frame(hands,1/90.f);
                if(s==-.030f) c.count.fill(0);
            }
        }
        ++slides;
        int any=0;
        for(int k=0;k<Kinds;++k) if(k!=Com) for(int m=0;m<9;++m){
            constexpr int size[Kinds]={3,2,3,1,1,1,1,1,1,9,2,1,3,1};
            if(m<size[k] && Kind(k)==w.kind) any+=c.count[size_t(Cabin::index(Kind(k),m))];
        }
        if(any && ++false_<=6) std::printf("  no push, and still: %s %d, case %d, %.0f mm\n",names[w.kind],w.n,n%3,double(height*1000));
    }
    std::printf("%d of %d that are no push did something\n",false_,slides);
    // Where nothing is: into the panel 6 to 25 mm beside everything that is drawn there, straight and askew. And a finger that is on a
    // cap and does not push it: it touches, it trembles as a hand in the air does, 1 to 3 mm at 8 to 12 a second.
    struct Cap {int index; Vec face; float wide,high;};
    std::vector<Cap> caps;
    for(const auto& w:controls) switch(w.kind){
    case Tab: caps.push_back({Cabin::index(Tab,w.n),Ignition::buttons[w.n],.0099f,.0080f});break;
    case Key: caps.push_back({Cabin::index(Key,w.n),Ignition::buttons[Ignition::Arm+w.n],.0097f,.0100f});break;
    case Access: caps.push_back({Cabin::index(Access,0),ScanPanel::upper,.0134f,.0110f});break;
    case Auto: caps.push_back({Cabin::index(Auto,0),ScanPanel::lower,.0134f,.0110f});break;
    case Override: caps.push_back({Cabin::index(Override,0),AllyButton::face,.0090f,.0083f});break;
    case Mute: caps.push_back({Cabin::index(Mute,0),PanelButtons::face(PanelButtons::Mute),.0134f,.0110f});break;
    case System: caps.push_back({Cabin::index(System,0),PanelButtons::face(PanelButtons::System),.0134f,.0110f});break;
    case Reboot: caps.push_back({Cabin::index(Reboot,0),PanelButtons::face(PanelButtons::Reboot),.0055f,.0055f});break;
    case Nine: caps.push_back({Cabin::index(Nine,w.n),OptionPad::face(w.n),.0099f,.0092f});break;
    case Trace: caps.push_back({Cabin::index(Trace,w.n),{},.0087f,.0090f});break;
    default: break;
    }
    const Vec in=OptionPad::push,up_=OptionPad::up;
    int beside_=0,tries=0,calm=0,rests=0;
    for(int n=0;n<6000;++n){
        const auto& cap=caps[size_t(n)%caps.size()];
        c.ready({Mute,0});
        c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.trace.reset(true);c.voice.release();
        const auto faceOf=[&](const Cap& k){return k.index>=Cabin::index(Trace,0) && k.index<Cabin::index(Trace,0)+2?c.trace.tip(unsigned(k.index-Cabin::index(Trace,0))):k.face;};
        const Vec held{d.in(-1.f,1.f),d.in(-.6f,.6f),d.in(-1.2f,1.2f)};
        GlovePose hands[2];
        const float dt=1/75.f;
        if(n%2){
            // On it, not through it: at its deepest half a millimetre short of a push.
            const float rate=d.in(8,12)*6.2831853f,size=d.in(.001f,.003f),mean=d.in(-.001f,fingerfeel::now().fires-.0005f-size),a_=d.in(0,6.28f),b_=d.in(0,6.28f);
            for(float z=-.05f;z<mean;z+=.006f){hands[0]=hand(plus(faceOf(cap),scale(in,z)),0,held);c.frame(hands,dt);}
            c.count.fill(0);
            for(int i=0;i<110;++i){
                const float t=float(i)*dt*rate;
                hands[0]=hand(plus(faceOf(cap),plus(scale(in,mean+size*std::sin(t)),plus(scale({1,0,0},size*std::sin(.9f*t+a_)),scale(up_,size*std::sin(1.1f*t+b_))))),0,held);
                c.frame(hands,dt);
            }
            ++rests;
            const bool any=c.count[size_t(cap.index)]>0;
            if(any && ++calm<=6) std::printf("  a finger that only touches has pushed %s: %.1f mm at %.1f a second\n",Cabin::label(size_t(cap.index)).c_str(),double(size*1000),double(rate/6.2831853f));
            continue;
        }
        const float turn=d.in(0,6.2831853f),off_=d.in(.012f,.045f);
        const Vec at_=plus(faceOf(cap),plus(scale({1,0,0},off_*std::cos(turn)),scale(up_,off_*std::sin(turn))));
        const float tilt=d.in(0,.70f),lean=d.in(0,6.2831853f);
        const Vec way=unit(plus(scale(in,std::cos(tilt)),scale(plus(scale({1,0,0},std::cos(lean)),scale(up_,std::sin(lean))),std::sin(tilt))));
        // Beside every one of them where it goes through its face, and still so when it is as deep as a push.
        bool clear=true;
        for(const auto& k:caps){
            const Vec f=faceOf(k);
            for(float z:{0.f,.005f}){
                const float s=(dot(minus(f,at_),in)+z)/dot(way,in);
                const Vec q=minus(plus(at_,scale(way,s)),f);
                if(std::max(std::abs(q.x)-k.wide,std::abs(dot(q,up_))-k.high)<.006f) clear=false;
            }
        }
        // The wheel of ARM TRACE stands out of the panel: a finger that comes down beside it turns it.
        for(float z=-.06f;z<.035f;z+=.002f){
            const Vec q=minus(plus(at_,scale(way,z)),armtrace::TraceDial::axis);
            if(std::abs(q.x)<armtrace::TraceDial::half+.012f && std::hypot(q.y,q.z)<armtrace::TraceDial::radius+.008f) clear=false;
        }
        if(!clear) continue;
        ++tries;
        const float speed=d.in(.1f,1.5f);
        for(float s=-.06f;s<.035f;s+=speed*dt){
            hands[0]=hand(plus(at_,scale(way,s)),0,held);
            c.frame(hands,dt);
            if(s<-.045f) c.count.fill(0);
        }
        bool any=false;
        for(const auto& k:caps) if(c.count[size_t(k.index)]){
            if(!any && beside_<6) std::printf("  nothing is there, and still %s: %.1f mm from the middle of %s\n",Cabin::label(size_t(k.index)).c_str(),double(off_*1000),Cabin::label(size_t(cap.index)).c_str());
            any=true;
        }
        beside_+=any;
    }
    std::printf("where nothing is: %d of %d pushed something; a finger that only touches or trembles: %d of %d\n",beside_,tries,calm,rests);
    false_+=beside_+calm+(tries<500 || rests<500);
    std::printf("%s\n",bad || false_?"FAIL":"finger_push OK");
    return bad || false_?1:0;
}
int main(int argc,char** argv){
    const int pushes=argc>1?std::atoi(argv[1]):24000;
    int bad=0;
    everySize([&]{bad|=pushAll(pushes);});
    return bad;
}
