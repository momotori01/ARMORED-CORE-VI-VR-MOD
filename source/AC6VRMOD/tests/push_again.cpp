// A button is pushed again while the real finger is still behind the panel: what goes out and in is the finger that is seen (BACKLOG 142).
// Every control of the bought cabin that has a face, the hand, the switches and the drawn hand one after the other as Cockpit::track has them.
//   push_again cockpit.ac6mesh      prints a table; 0 = all good
#define main handStopMain
#include "hand_stop.cpp"
#undef main
#define main fingerPushMain
#include "finger_push.cpp"
#undef main
#include "switch_magnet.hpp"
#if __has_include("../src/switch_near.hpp")
#include "switch_near.hpp"
#define DRAWN 1
#endif
#include <algorithm>
#include <numeric>
namespace {
struct Seen {int index; Vec face,push; float wide,high;};       // what is drawn of a button: its middle, half of its width and height
std::vector<Seen> drawnCaps(const Cabin& c){
    std::vector<Seen> v;
    const Vec in=OptionPad::push;
    for(const auto& w:all()) switch(w.kind){
    case Tab: v.push_back({Cabin::index(Tab,w.n),Ignition::buttons[w.n],Ignition::push[w.n],.0099f,.0080f});break;
    case Key: v.push_back({Cabin::index(Key,w.n),Ignition::buttons[Ignition::Arm+w.n],in,.0097f,.0100f});break;
    case Start: v.push_back({Cabin::index(Start,0),Ignition::buttons[Ignition::Starter],Ignition::push[Ignition::Starter],.0118f,.0122f});break;
    case Access: v.push_back({Cabin::index(Access,0),ScanPanel::upper,ScanPanel::push,.0134f,.0110f});break;
    case Auto: v.push_back({Cabin::index(Auto,0),ScanPanel::lower,ScanPanel::push,.0134f,.0110f});break;
    case Override: v.push_back({Cabin::index(Override,0),AllyButton::face,AllyButton::push,.0090f,.0083f});break;
    case Mute: v.push_back({Cabin::index(Mute,0),PanelButtons::face(PanelButtons::Mute),PanelButtons::push,.0134f,.0110f});break;
    case System: v.push_back({Cabin::index(System,0),PanelButtons::face(PanelButtons::System),PanelButtons::push,.0055f,.0055f});break;
    case Nine: v.push_back({Cabin::index(Nine,w.n),OptionPad::face(w.n),OptionPad::push,.0099f,.0092f});break;
    case Trace: v.push_back({Cabin::index(Trace,w.n),c.trace.tip(unsigned(w.n)),scale(VoicePanel::out,-1),.0087f,.0090f});break;
    default: break;
    }
    return v;
}
// One picture as Cockpit::track makes it: the switches, the magnet, what stops the hand. Back comes the hand that is drawn.
GlovePose picture(Cabin& c,HandStop& stop,SwitchMagnet& magnet,int side,const GlovePose& real,float dt,FingerTouch& on){
    GlovePose pose[2]{};
    pose[side]=real;
    pose[side].basis.position=plus(pose[side].basis.position,stop.held(side));
    c.frame(pose,dt);
    pose[side]=real;
    on={};
    Vec aside[2]{};
    const auto of=[&](const auto& panel){
        if(const auto q=panel.touch(side);q.on && !on.on) on=q;
        if(const Vec v=panel.aside(side);dot(v,v)>dot(aside[side],aside[side])) aside[side]=v;
    };
    of(c.ignition);of(c.buttons);of(c.trace);of(c.aux);of(c.ally);of(c.nine);
    aside[side]=stop.calm(side,aside[side],magnet.shift(side),dt);
    magnet.update(pose,dt,aside,nullptr);
    stop.touch[0]=stop.touch[1]={};
    stop.touch[side]={on.on,on.face,on.push,on.depth>=PushFinger::fires};
    stop.pulled[side]=magnet.shift(side);
    stop.toSwitch[side]=SwitchNear::of(Ignition::fingertip(pose[side],side));
    const bool free[2]{true,true};
    stop.update(pose,dt,free);
    return pose[side];
}
// Whatever a finger goes to, with both ways to work a toggle.
struct Goal {int index; Vec face,push; bool flick; Vec out;};      // out: the way back from there to where nothing is
std::vector<Goal> goals(const Cabin& c){
    using I=Ignition;
    std::vector<Goal> v;
    for(const auto& s:drawnCaps(c)) if(s.index<Cabin::index(Trace,0) && s.index!=Cabin::index(Start,0)) v.push_back({s.index,s.face,s.push,false,scale(s.push,-1)});
    for(int k=0;k<3;++k){
        v.push_back({Cabin::index(Toggle,k),I::buttons[I::BattLeft+k],I::push[I::BattLeft+k],false,{0,1,0}});
        v.push_back({Cabin::index(Toggle,k),{I::buttons[I::BattLeft+k].x,.5340f,StartDeck::pin-.0038f},{0,0,1},true,unit({0,1,-1})});
    }
    return v;
}
// From one to the next, as one goes who looks at the finger that is drawn: that one is brought in front of the button and into it.
struct Tour {
    Cabin& c; HandStop& stop; const GlovePose& g; int side; float dt,speed;
    SwitchMagnet magnet{};
    Vec real{},seen{},was{},wasReal{};
    FingerTouch on{};
    float leap{};
    bool any{};
    void frame(Vec v){
        if(const float n=Pilot::norm(v);n>1.6f*speed) v=scale(v,1.6f*speed/n);
        real=plus(real,scale(v,dt));
        GlovePose h=g;
        h.basis.position=minus(real,Ignition::fingertip(g,side));
        h.basis.position=plus(h.basis.position,g.basis.position);
        const GlovePose drawn=picture(c,stop,magnet,side,h,dt,on);
        seen=Ignition::fingertip(drawn,side);
        if(any) leap=std::max(leap,1000*(Pilot::norm(minus(seen,was))-Pilot::norm(minus(real,wasReal))));
        was=seen;wasReal=real;any=true;
    }
    // Nobody goes on with the arm where the hand is seen to stay behind: 15 mm more of that than there was, then only the other ways.
    float least{};
    Vec steer(Vec v){
        const Vec d=minus(real,seen);
        const float n=Pilot::norm(d),along=n>1e-5f?dot(v,d)/n:0;
        least=std::min(least,n);
        return n>least+.015f && along>0?minus(v,scale(d,along/n)):v;
    }
    void to(Vec goal,bool again=true){
        least=1;
        float best=1,since=0;
        for(float t=0;t<2.5f;t+=dt){
            const Vec d=minus(goal,seen);
            const float n=Pilot::norm(d);
            if(n<.005f) break;
            // Caught on something for a quarter of a second: back towards the pilot, and once more. Or it goes on from there.
            since+=dt;
            if(n<best-.002f){best=n;since=0;}       // a slow one takes some pictures for that
            if(since>(again?.25f:.10f)){
                if(!again) return;
                for(float s=0;s<.08f;s+=speed*dt) frame(scale(unit({0,.3f,-1}),speed));
                least=best=1;since=0;
                continue;
            }
            frame(steer(scale(d,std::min(speed,.5f*n/dt)/n)));
        }
    }
    // From wherever it is: out in front of it, and for one that is flicked to the side from which it is, then into it. Once it has gone
    // over, or the finger is on it, or has gone no further for a tenth of a second, so far on.
    void push(const Goal& g_,float over,float hold){
        to(plus(g_.face,scale(g_.out,.035f)));
        if(g_.flick) to(minus(g_.face,scale(g_.push,.014f)),false);     // as far as there is room for a finger
        const int was_=c.count[size_t(g_.index)];
        float in=0,stands=0;
        bool met=false;
        least=1;
        for(float t=0;t<1 && in<over;t+=dt){
            const Vec d=minus(g_.face,seen),from=seen;
            frame(plus(scale(g_.push,speed),steer(scale(minus(d,scale(g_.push,dot(d,g_.push))),5.f))));
            if(met || stands>.1f) in+=speed*dt;
            met=met || on.on || c.count[size_t(g_.index)]!=was_;
            stands=dot(minus(seen,from),g_.push)<.3f*speed*dt?stands+dt:0.f;
        }
        for(float t=0;t<hold;t+=dt) frame({});
    }
};
}
#ifndef pushAgain
#define pushAgain main      // push_lost.cpp has its own
#endif
int pushAgain(int argc,char** argv){
    std::vector<Vertex> mesh;
    if(argc<2 || !cabin(argv[1],mesh)){std::printf("no cabin\n");return 2;}
    HandStop stop;
    HandSolidParts::fill(stop.solid,std::span<const Vertex>(mesh));
    Dice d{std::mt19937(142)};
    Cabin c;
    c.voice.set(true);
    const Vec x{1,0,0};
    int bad=0;
    std::printf("%-17s %6s, beside | %7s %6s %6s %6s | off the cap as the real finger goes back 10 mm: least middle, mm | in it at the push | leap mm | turns at rest in a picture, deg\n","","hands","further","fewer","more","others");
    int lates=0,pushes=0;
    const auto caps=drawnCaps(c);
    // What has no drawn cap in the list above is looked at elsewhere, as the keys before the right stick (stick_keys).
    const auto listed=[&](int k){return std::ranges::any_of(all(),[&](const Control& w){return w.kind==k && std::ranges::any_of(caps,[&](const Seen& s){return s.index==Cabin::index(w.kind,w.n);});});};
    for(int k=0;k<Kinds;++k) if(k!=Com && k!=Toggle && listed(k)){
        int hands=0,further=0,fewer=0,more=0,others=0,told=0,aside_=0;
        float leap=0,over=0,sways=0;
        int stuck=0;
        std::vector<float> lifts;
        for(const auto& w:all()) if(w.kind==k) for(int n=0;n<(k==Nine || k==Tab?40:80);++n){
            Seen cap{};
            c.trace.reset();
            for(const auto& s:drawnCaps(c)) if(s.index==Cabin::index(w.kind,w.n)) cap=s;
            const int side=cap.face.x>0?1:0;
            const float in_=side?-1.f:1.f;
            const Setup p{in_*d.in(-30,50),d.in(-70,15),in_*-1*d.in(-20,80),.15f,d.of(2)?1.f:d.in(.3f,1.f)};
            const GlovePose g=hand({},p);
            const Vec point=unit(g.basis.forward);
            if(dot(point,cap.push)<.42f) continue;
            const Vec tip=Ignition::fingertip(g,side),y{0,cap.push.z,-cap.push.y};
            const Vec to=plus(cap.face,plus(scale(x,cap.wide*d.in(-.6f,.6f)),scale(y,cap.high*d.in(-.6f,.6f))));
            const Vec way=unit(plus(scale(cap.push,d.in(.4f,1)),scale(point,d.in(0,.4f))));
            const float deep=d.in(.018f,.050f)/dot(way,cap.push),speed=d.in(.10f,.7f),back=((PushFinger::fires+PushSpot{}.rise)/HandStop::leave+HandStop::still+.006f)/dot(way,cap.push),dt=1/float(std::array{72,75,80,90}[size_t(d.of(4))]);
            c.ready(w);stop.reset();
            c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.voice.release();
            ++hands;
            SwitchMagnet magnet;
            int hit=0,wrong=0,late=0;   // late: again, and seen on it only in the picture after
            bool look=false;
            float lost=0;       // as it counted: the drawn fingertip off the button, mm
            float off=0;        // of the drawn fingertip beside the finger that pushes, at the first push
            Vec was{},wasReal{};bool any=false;
            float gap=0;        // of the drawn fingertip over the face of the cap as it stands untouched
            const float tremble=d.in(.0002f,.0008f),beat=d.in(8,12)*6.2831853f;
            float t=0,s=-.12f,extra=0,turned=0,before_=0;
            const auto go=[&](float next){
                s=next;t+=dt;
                const Vec shake{tremble*std::sin(beat*t),tremble*std::sin(1.13f*beat*t+1),tremble*std::sin(.91f*beat*t+2)};
                GlovePose real=g;
                real.basis.position=plus(shake,minus(plus(to,scale(way,s)),tip));
                FingerTouch on{};
                const GlovePose drawn=picture(c,stop,magnet,side,real,dt,on);
                Vec at[HandStop::count];float r[HandStop::count];
                HandStop::place(side,drawn,at,r);
                if(any) leap=std::max(leap,1000*(Pilot::norm(minus(at[0],was))-Pilot::norm(minus(real.basis.position,wasReal))));
                if(any && s==before_) sways=std::max(sways,57.3f*std::abs(stop.turned(side)-turned));
                turned=stop.turned(side);before_=s;
                was=at[0];wasReal=real.basis.position;any=true;
                gap=dot(minus(cap.face,at[0]),cap.push)-r[0];
                const float stands=on.on?1000*(dot(minus(on.face,at[0]),on.push)-r[0]):99.f;
                if(look){look=false;if(on.on && std::abs(stands)>3){++wrong;lost=stands;}}
                for(size_t i=0;i<c.count.size();++i) if(c.count[i]){
                    if(int(i)!=cap.index) ++wrong;
                    else{
                        if(!hit){const Vec e=minus(at[0],plus(to,scale(way,s)));off=Pilot::norm(minus(e,scale(cap.push,dot(e,cap.push))));}
                        if(std::abs(stands)>3){if(hit){++late;look=true;}else{++wrong;lost=stands;}}
                        hit+=c.count[i];
                    }
                    c.count[i]=0;
                    // Once for the start: it is put down again for the next push.
                    if(w.kind==Tab || w.kind==Key || w.kind==Start) c.ready(w);
                }
            };
            const auto rest=[&](float seconds){for(float e=t+seconds;t<e;) go(s);};
            while(s<deep) go(std::min(deep,s+speed*dt));
            rest(.12f);
            for(int again=0;again<2;++again){
                const float before=gap,from=s;
                bool looked=false;
                while(s>deep-back){
                    go(std::max(deep-back,s-speed*dt));
                    if(!looked && (from-s)*dot(way,cap.push)>=.010f){looked=true;lifts.push_back(1000*(gap-before)*.010f/((from-s)*dot(way,cap.push)));}
                }
                rest(.08f);
                const int first=hit;
                while(s<deep) go(std::min(deep,s+speed*dt));
                rest(.05f);
                // Who sees his finger on the button, and hears nothing, goes on till it does.
                if(hit==first && k!=Trace) while(hit==first && s<deep+.010f/dot(way,cap.push)) go(s+.1f*dt);
                extra=std::max(extra,s-deep);
                rest(.12f);
                s=std::min(s,deep);
            }
            while(s>-.12f) go(s-speed*dt);
            rest(.4f);
            // Out, it is the real hand, unless something is in the way of that: some of these hands come back right through a stick or the box.
            {
                const float left=1000*Pilot::norm(stop.offset(side));
                GlovePose out=g;
                out.basis.position=minus(plus(to,scale(way,s)),tip);
                Vec at[HandStop::count];float r[HandStop::count];
                HandStop::place(side,out,at,r);
                bool in=false;
                HandSolid::Hit hit;
                for(int b=0;b<HandStop::count;++b) in=in || stop.solid.nearest(at[b],r[b]+.001f,hit);
                if(in) ++stuck;
                else over=std::max(over,left);
            }
            // Held off to the side by the levers that stand there, or not pushed at all: that is what drawn_push looks at.
            if(!hit || off>.012f){++aside_;continue;}
            const int want=k==Trace?1:3;    // a rocker goes over: the end that stands up now is the other one
            further+=extra>.0005f;
            fewer+=hit<want;more+=hit>want;others+=wrong;lates+=late;pushes+=hit;
            if((hit!=want || wrong) && told++<4) std::printf("  %s %d: yaw %.0f pitch %.0f roll %.0f grip %.2f, %.2f m/s, %.0f mm in: pushed %d times, %d wrong (%.1f mm off it)\n",names[k],w.n,double(p.yaw),double(p.pitch),double(p.roll),double(p.grip),double(speed),double(deep*1000),hit,wrong,double(lost));
        }
        std::sort(lifts.begin(),lifts.end());
        const float least=lifts.empty()?0:lifts[lifts.size()/50],middle=lifts.empty()?0:lifts[lifts.size()/2];
        std::printf("%-17s %6d %3d | %7d %6d %6d %6d | %5.1f %5.1f | left at the end %.1f mm, %d in something | %.1f | %.1f\n",names[k],hands,aside_,further,fewer,more,others,double(least),double(middle),double(over),stuck,double(leap),double(sways));
        bad+=(further*8>hands)+fewer+more+others+(over>1)+(hands<20)+(least<4)+(middle<6);
    }
    std::printf("%d pushes, %d of the second and third with the finger seen on the button one picture later\n",pushes,lates);
    bad+=lates*200>pushes;
    {   // A purge rocker is held for .75 s. No hand is still for so long: it trembles, or sways slowly, and that is no letting go.
        int hands=0,once=0,none=0,twice=0,told=0;
        float off=0;
        for(int k=AuxSwitches::LeftArm;k<AuxSwitches::Count;++k) for(int n=0;n<60;++n){
            const Setup p{d.in(-30,40),d.in(-70,-20),-d.in(-20,70),.15f,d.of(2)?1.f:d.in(.3f,1.f)};
            const GlovePose g=hand({},p);
            const Vec tip=Ignition::fingertip(g,0),to=plus(AuxSwitches::buttons[k],{d.in(-.005f,.005f),0,d.in(-.005f,.005f)}),way=AuxSwitches::push[k];
            c.ready({Access,0});stop.reset();c.aux.reset();
            SwitchMagnet magnet;
            const float dt=1/float(std::array{72,75,80,90}[size_t(d.of(4))]),speed=d.in(.10f,.7f);
            const float tremble=d.in(.001f,.003f),beat=d.in(8,12)*6.2831853f,sway=d.of(2)?d.in(0,.003f):0,slow=d.in(.5f,2)*6.2831853f,deep=std::max(d.in(.008f,.045f),.006f+tremble+sway);
            int hit=0;
            float t=0,s=-.12f;
            FingerTouch on{};
            const auto go=[&](float next,bool shakes){
                s=next;t+=dt;
                const float in=shakes?tremble*std::sin(beat*t)+sway*std::sin(slow*t):0;
                GlovePose real=g;
                real.basis.position=plus({.7f*tremble*std::sin(1.13f*beat*t+1),0,.7f*tremble*std::sin(.91f*beat*t+2)},minus(plus(to,scale(way,s+in)),tip));
                const GlovePose drawn=picture(c,stop,magnet,0,real,dt,on);
                hit+=c.count[40];c.count[40]=0;
                return drawn;
            };
            while(s<deep) go(std::min(deep,s+speed*dt),false);
            const bool pushed=on.on && on.depth>=PushFinger::fires;
            bool held=true;
            for(float e=t+1.1f;t<e;){
                const GlovePose drawn=go(s,true);
                Vec at[HandStop::count];float r[HandStop::count];
                HandStop::place(0,drawn,at,r);
                held=held && on.on;
                if(on.on) off=std::max(off,1000*(dot(minus(on.face,at[0]),on.push)-r[0]));
            }
            while(s>-.12f) go(s-speed*dt,false);
            if(!pushed){++none;continue;}
            ++hands;
            once+=hit==1 && held;twice+=hit>1;
            if((hit!=1 || !held) && told++<6) std::printf("  rocker %d: yaw %.0f pitch %.0f roll %.0f, %.0f mm in, trembles %.1f mm at %.0f Hz, sways %.1f: %d times, %s\n",k,double(p.yaw),double(p.pitch),double(p.roll),double(deep*1000),double(tremble*1000),double(beat/6.2831853f),double(sway*1000),hit,held?"held":"let go");
        }
        std::printf("%d hands hold a purge rocker for 1.1 s and tremble by 1 to 3 mm: %d purge once, %d twice, %d did not come to it; at most %.1f mm off the cap\n",hands,once,twice,none,double(off));
        bad+=once!=hands || none*8>hands;
    }
    {   // In again, the finger comes to lie on the button without pushing it, the real one still behind the panel, and trembles there. It does
        // not sink in by itself.
        int hands=0,by=0,told=0;
        for(int k=0;k<Kinds;++k) if(k!=Com && k!=Toggle && k!=Trace) for(const auto& w:all()) if(w.kind==k) for(int n=0;n<(k==Nine?6:16);++n){
            Seen cap{};
            for(const auto& q:drawnCaps(c)) if(q.index==Cabin::index(w.kind,w.n)) cap=q;
            const int side=cap.face.x>0?1:0;
            const float in_=side?-1.f:1.f;
            const Setup p{in_*d.in(-20,40),d.in(-70,-10),in_*-1*d.in(-10,60),.15f,d.of(2)?1.f:d.in(.3f,1.f)};
            const GlovePose g=hand({},p);
            if(dot(unit(g.basis.forward),cap.push)<.5f) continue;
            const Vec tip=Ignition::fingertip(g,side);
            c.ready(w);stop.reset();
            c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.voice.release();
            SwitchMagnet magnet;
            const float dt=1/float(std::array{72,75,80,90}[size_t(d.of(4))]),speed=d.in(.10f,.4f),deep=d.in(.020f,.045f);
            const float tremble=d.in(.0005f,.0013f),beat=d.in(8,12)*6.2831853f;
            int hit=0;
            float t=0,s=-.12f;
            FingerTouch on{};
            const auto go=[&](float next,float shake=0){
                s=next;t+=dt;
                GlovePose real=g;
                real.basis.position=minus(plus(cap.face,scale(cap.push,s+shake)),tip);
                picture(c,stop,magnet,side,real,dt,on);
                if(c.count[size_t(cap.index)]){++hit;c.count[size_t(cap.index)]=0;if(w.kind==Tab || w.kind==Key || w.kind==Start) c.ready(w);}
            };
            while(s<deep) go(std::min(deep,s+speed*dt));
            for(int q=0;q<10;++q) go(deep);
            if(hit!=1) continue;                    // held off by what stands there
            while(s>deep-.014f) go(s-speed*dt);
            for(int q=0;q<8;++q) go(s);
            while(s<deep && !(on.on && on.depth>.0007f)) go(s+.0004f);
            if(hit!=1 || !on.on || on.depth>.0018f) continue;
            const float lies=s;
            ++hands;
            for(float e=t+2.f;t<e;) go(lies,tremble*std::sin(beat*t));
            by+=hit!=1;
            if(hit!=1 && told++<6) std::printf("  %s %d: yaw %.0f pitch %.0f roll %.0f, %.0f mm in, trembles %.1f mm at %.0f Hz: pushed %d times\n",names[k],w.n,double(p.yaw),double(p.pitch),double(p.roll),double(deep*1000),double(tremble*1000),double(beat/6.2831853f),hit);
        }
        std::printf("%d fingers lie on a button and tremble for 2 s with the real one behind the panel: %d push it\n",hands,by);
        bad+=by+(hands<60);
    }
    {   // One after the other, quickly: what is left between the drawn hand and the real one from the first is no trouble to the second.
        const auto all_=goals(c);
        int told=0;
        for(const bool other:{false,true}){
            int hands=0,missed=0,twice=0,wrong=0,blocked=0;
            float leap=0;
            int leaps=0;
            for(int n=0;n<60000 && hands<900;++n){
                const auto &a=all_[size_t(d.of(int(all_.size())))],&b=all_[size_t(d.of(int(all_.size())))];
                const float apart=Pilot::norm(minus(a.face,b.face));
                const int side=a.face.x>0?1:0;
                if(a.index==b.index || (b.face.x>0)!=(side==1) || apart<.02f || apart>.14f || (dot(a.push,b.push)<.7f)!=other) continue;
                const float in_=side?-1.f:1.f;
                const Setup p{in_*d.in(-20,40),d.in(-50,15),in_*-1*d.in(-10,60),.15f,d.of(2)?1.f:d.in(.3f,1.f)};
                const GlovePose g=hand({},p);
                const Vec point=unit(g.basis.forward);
                if(dot(point,a.push)<(a.flick?-.1f:.42f) || dot(point,b.push)<(b.flick?-.1f:.42f)) continue;
                const float dt=1/float(std::array{45,60,72,80,90,120,144}[size_t(d.of(7))]),speed=d.in(.15f,.8f),over=d.in(.008f,.035f),more=d.in(.010f,.020f),hold=d.in(0,.12f),wait=d.in(0,.15f);
                const auto front=[&](const Goal& to_,float by){return plus(to_.face,scale(to_.out,by));};
                // Alone, from the air in front of it, to see that this hand can do it at all.
                int got[2]{},others[2]{};
                float jumps[2]{};
                std::string what;       // else has been pushed
                for(const int with:{0,1}){
                    c.ready({Tab,0});stop.reset();
                    c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.voice.release();
                    Tour t{c,stop,g,side,dt,speed};
                    t.real=t.seen=front(with?a:b,.07f);
                    for(int q=0;q<4;++q) t.frame({});
                    if(with){
                        t.push(a,over,hold);
                        if(c.count[size_t(a.index)]!=1){got[1]=-1;break;}
                        c.count.fill(0);
                        // COM, a lever that stands out by itself, is between SYSTEM and the keys below: nobody goes through it, but over it.
                        const int system=Cabin::index(System,0);
                        const auto key=[](int k){return k>=Cabin::index(Key,0) && k<Cabin::index(Key,0)+2;};
                        if((a.index==system && key(b.index)) || (b.index==system && key(a.index))){
                            t.to(front(a,.075f));
                            t.to(plus(scale(plus(a.face,b.face),.5f),scale(a.out,.085f)));
                        }else t.to(front(a,.030f));
                        for(float e=0;e<wait;e+=dt) t.frame({});
                    }
                    const int early=int(std::accumulate(c.count.begin(),c.count.end(),0));
                    if(early) what+=" on the way back:";
                    for(size_t k=0;k<c.count.size();++k) if(c.count[k]) what+=" "+Cabin::label(k);
                    t.push(b,more,.08f);
                    t.to(front(b,.045f));
                    got[with]=c.count[size_t(b.index)];
                    others[with]=std::accumulate(c.count.begin(),c.count.end(),0)-got[with]+(early>0);
                    for(size_t k=0;k<c.count.size();++k) if(c.count[k] && int(k)!=b.index) what+=" "+Cabin::label(k);
                    jumps[with]=t.leap;
                }
                if(got[0]!=1 || others[0] || got[1]<0){++blocked;continue;}
                ++hands;
                missed+=!got[1];twice+=got[1]>1;wrong+=others[1]>0;leap=std::max(leap,jumps[1]);leaps+=jumps[1]>20;
                if((got[1]!=1 || others[1]) && told++<8) std::printf("  %s%s, then %s%s: yaw %.0f pitch %.0f roll %.0f, %.2f m/s, %.0f mm in, %.0f a second: %d times, %d others%s\n",Cabin::label(size_t(a.index)).c_str(),a.flick?" flicked":"",
                    Cabin::label(size_t(b.index)).c_str(),b.flick?" flicked":"",double(p.yaw),double(p.pitch),double(p.roll),double(speed),double(over*1000),double(1/dt),got[1],others[1],what.c_str());
            }
            std::printf("one after the other, %s: %d hands (%d cannot), %d miss the second, %d push it twice, %d push something else, leap %.1f mm, more than 20 in %d\n",other?"the second looks another way":"both look the same way",hands,blocked,missed,twice,wrong,double(leap),leaps);
            bad+=(hands<300)+(missed*50>hands)+twice+(wrong*100>hands);
        }
    }
    {   // Up from below under a tab, which nothing but a push down works: the finger lies on the deck there as it goes in, and is not thrown
        // about for that. A hand that the panel holds off is seen over the tab all the while, and may come down on it as it gets free: then it
        // pushes it, as it is seen to. No other does.
        int hands=0,once=0,unseen=0,thrown=0,out=0;
        for(int n=0;n<4000 && hands<400;++n){
            const int k=d.of(3);
            const Vec end{Ignition::buttons[k].x,.5205f,.3645f},up{0,1,0},away{0,0,-1};
            const GlovePose g=hand({},{d.in(-20,40),d.in(-50,15),-d.in(-10,60),.15f,d.of(2)?1.f:d.in(.3f,1.f)});
            if(unit(g.basis.forward).y<-.1f) continue;
            const float dt=1/float(std::array{45,60,72,80,90,120,144}[size_t(d.of(7))]),speed=d.in(.15f,.8f),over=d.in(.010f,.020f);
            ++hands;
            c.ready({Tab,0});stop.reset();
            c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.voice.release();
            Tour t{c,stop,g,0,dt,speed};
            const Vec under=minus(end,scale(up,.012f)),from=plus(under,plus(scale(away,.10f),scale(up,.05f))),way=minus(under,from);
            const float all_=Pilot::norm(way);
            t.real=t.seen=from;
            Vec was{};
            // Further than the real one went and a metre and a half a second more: that is seen as a leap.
            Vec before[3]{};
            int pushed=0;
            const auto leapt=[&]{
                const bool far_=Pilot::norm(minus(t.seen,was))>speed*dt+std::max(.02f,1.5f*dt);
                if(const int now=c.count[size_t(Cabin::index(Tab,k))];now!=std::exchange(pushed,now)){
                    const Vec way_=minus(t.seen,before[2]);
                    (std::max(-way_.y,dot(way_,Ignition::push[k]))>.001f?once:unseen)+=1;
                }
                before[2]=before[1];before[1]=before[0];before[0]=t.seen;
                was=t.seen;
                return far_;
            };
            t.frame({});was=t.seen;
            for(float s=0;s<all_;s+=speed*dt){t.frame(scale(way,speed/all_));leapt();}
            for(float s=0;s<.012f+over;s+=speed*dt){t.frame(scale(up,speed));thrown+=leapt();}
            for(int q=0;q<4;++q){t.frame({});thrown+=leapt();}
            for(float s=0;s<.08f;s+=speed*dt){t.frame(scale(away,speed));out+=leapt();}
        }
        std::printf("up from below under a tab: %d hands, %d pushed it as they are seen to, %d not so, %d leaps as it goes up, %d as it comes away\n",hands,once,unseen,thrown,out);
        bad+=(hands<100)+(once*50>hands)+unseen+(thrown>0)+(out*50>hands);
    }
    {   // Beside the middle of a button, and back: the finger is drawn to the middle and let go again, once, and does not shake from side to side.
        for(const float rate:{45.f,60.f,90.f,144.f}){
            int hands=0;
            std::vector<float> all_;
            for(int n=0;n<60;++n){
                const Vec face=OptionPad::face(d.of(9)),in=OptionPad::push,up{0,in.z,-in.y};
                const Setup p{d.in(-30,10),d.in(-60,-20),d.in(-40,10),.15f,1.f};
                const GlovePose g=hand({},p);
                const float beside=(d.of(2)?1.f:-1.f)*d.in(.005f,.008f),speed=d.in(.10f,.3f),dt=1/rate;
                c.ready({Nine,0});stop.reset();
                c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.voice.release();
                Tour t{c,stop,g,1,dt,speed};
                const Vec to=plus(face,plus(scale(x,beside),scale(up,d.in(-.002f,.002f))));
                t.real=t.seen=minus(to,scale(in,.06f));
                for(float s=0;s<.075f;s+=speed*dt) t.frame(scale(in,speed));
                for(int q=0;q<10;++q) t.frame({});
                if(c.count[size_t(Cabin::index(Nine,0))]+std::accumulate(c.count.begin(),c.count.end(),0)==0) continue;
                ++hands;
                float way=0,last=t.seen.x-t.real.x;
                const float first=last;
                for(float s=0;s<.055f;s+=speed*dt){
                    t.frame(scale(in,-speed));
                    const float now=t.seen.x-t.real.x;
                    way+=std::abs(now-last);last=now;
                }
                all_.push_back(1000*(way-std::abs(last-first)));
            }
            std::sort(all_.begin(),all_.end());
            const float middle=all_.empty()?0:all_[all_.size()/2],most=all_.empty()?0:all_[all_.size()*9/10],worst=all_.empty()?0:all_.back();
            std::printf("%.0f pictures a second, back from beside the middle: %d fingers, from side to side and back again %.1f mm in the middle, %.1f 90%%, %.1f at the most\n",double(rate),hands,double(middle),double(most),double(worst));
            bad+=(hands<30)+(middle>2.5f)+(most>6);
        }
    }
    std::printf(bad?"FAIL\n":"push again OK\n");
    return bad!=0;
}
