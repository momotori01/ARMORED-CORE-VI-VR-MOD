// BACKLOG 128: regression coverage of the calibrated HandStop hull, its legacy mechanical
// stops and the native index pad. Cockpit::track now keeps the wrist free on a button instead
// of rotating the entire hand. The live path, including its guidance limit, is in cabin_sway.
//   drawn_push cockpit.ac6mesh [before]      prints a table; 0 = all good. `before`: as it was, the hand neither turned nor asked (only prints)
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
    case System: v.push_back({Cabin::index(System,0),PanelButtons::face(PanelButtons::System),PanelButtons::push,.0134f,.0110f});break;
    case Reboot: v.push_back({Cabin::index(Reboot,0),PanelButtons::face(PanelButtons::Reboot),PanelButtons::push,.0055f,.0055f});break;
    case Nine: v.push_back({Cabin::index(Nine,w.n),OptionPad::face(w.n),OptionPad::push,.0099f,.0092f});break;
    case Trace: v.push_back({Cabin::index(Trace,w.n),c.trace.tip(unsigned(w.n)),scale(VoicePanel::out,-1),.0087f,.0090f});break;
    case Desk: v.push_back({Cabin::index(Desk,w.n),AuxSwitches::keyFace[AuxSwitches::DeskAccess+w.n],DeskKeys::push,.0106f,.0106f});break;
    default: break;
    }
    return v;
}
}
#if !defined(DRAWN_MAIN)
#define DRAWN_MAIN main
#endif
int DRAWN_MAIN(int argc,char** argv){
    std::vector<Vertex> mesh;
    if(argc<2 || !cabin(argv[1],mesh)){std::printf("no cabin\n");return 2;}
    const bool before=argc>2;
    HandStop stop;
    HandSolidParts::fill(stop.solid,std::span<const Vertex>(mesh));
    int bad=0;
    everySize([&]{
    // The contact hull is calibrated in the stored pose (189). Check all its joints.
    // The free hand flexes independently (227-231). The switch must still lie inside
    // the pad of its visible index, both extended and resting on the trigger.
    for(int side:{0,1}) for(float index:{.15f,.30f,.405f,.45f}){
        const GlovePose g=hand({side?.3f:-.3f,.7f,.2f},{side?-20.f:20.f,-40,30,index,1});
        Vec at[HandStop::count];float r[HandStop::count];
        HandStop::place(side,g,at,r);
        Pilot shown;
        shown.nativeHands=true;shown.size=bodysize::scale();
        shown.poseHand(side,g,{(side?1.f:-1.f)*.586532f,.065954f,-.074236f},Pilot::nativeWrist(g,side));
        Pilot stored;
        stored.asStored=stored.nativeHands=true;stored.size=shown.size;
        stored.poseHand(side,g,Pilot::wristBind(side),Pilot::nativeWrist(g,side));
        float worst=0,visible=0;
        for(int k=0;k<HandStop::count;++k){
            const auto& b=HandStop::balls[k];
            const Vec local{b.at.x*(side?1.f:-1.f),b.at.y,b.at.z};
            const Vec hit=stored.fingers[16*side+b.bone].at(local);
            const Vec drawn=shown.fingers[16*side+b.bone].at(local);
            worst=std::max(worst,1000*Pilot::norm(minus(at[k],hit)));
            if(b.digit<0)worst=std::max(worst,1000*Pilot::norm(minus(at[k],drawn)));
            if(k==0)visible=Pilot::norm(minus(drawn,Ignition::fingertip(g,side)));
        }
        const float tip=1000*Pilot::norm(minus(at[0],Ignition::fingertip(g,side)));
        if(!(worst<=.1f && tip<=7 && visible<=r[0])){
            std::printf("hand %d index %.3f: hull %.3f, contact %.2f, drawn %.2f mm vs pad %.2f mm\n",side,double(index),double(worst),double(tip),double(visible*1000),double(r[0]*1000));
            if(!before) ++bad;
        }
    }
    Dice d{std::mt19937(128)};
    Cabin c;
    c.voice.set(true);
    const Vec x{1,0,0};
    std::printf("%-17s %6s %6s %6s %6s | over the cap at the push, mm: middle 90%% most | not under it | turned, deg: middle most | leap mm\n","","hands","none","twice","others");
    // How the finger comes: 0 anywhere up to 65 degrees off the way in, on through the panel; 1 the same, gently: it stops 6 to 12 mm in;
    // 2 along the line of sight of a pilot who leans over to it, from above, as at the start of the run of 12-24.
    for(int k=0;k<Kinds;++k) if(k!=Com && k!=Toggle) for(int how=0;how<3;++how){
        std::vector<float> gaps,turns;
        int hands=0,none=0,twice=0,others=0,away=0,told=0;
        float leap=0;
        for(const auto& w:all()) if(w.kind==k) for(int n=0;n<(k==Nine || k==Tab?50:100);++n){
            Seen cap{};
            c.trace.reset();
            for(const auto& s:drawnCaps(c)) if(s.index==Cabin::index(w.kind,w.n)) cap=s;
            const int side=cap.face.x>0?1:0;
            const float in_=side?-1.f:1.f;     // towards the middle of the cabin
            Vec sight=unit(minus(cap.face,{side?.10f:-.10f,1.03f,.15f}));
            // The hand turned as an arm can turn it: the finger ahead and down, over to the middle more than out, the back of the hand up or out.
            Setup p{in_*d.in(-30,50),d.in(-70,15),in_*-1*d.in(-20,80),.15f,d.of(2)?1.f:d.in(.3f,1.f)};
            if(how==2) p={std::atan2(sight.x,sight.z)*deg+d.in(-15,15),std::asin(sight.y)*deg+d.in(-5,25),in_*-1*d.in(-10,60),d.in(.05f,.3f),d.in(.6f,1.f)};
            const GlovePose g=hand({},p);
            const Vec point=unit(g.basis.forward);
            if(dot(point,cap.push)<.42f) continue;
            const Vec tip=Ignition::fingertip(g,side),y{0,cap.push.z,-cap.push.y};
            const Vec to=plus(cap.face,plus(scale(x,cap.wide*d.in(-.7f,.7f)),scale(y,cap.high*d.in(-.7f,.7f))));
            const Vec way=how==2?unit(plus(sight,{d.in(-.1f,.1f),d.in(-.1f,.1f),d.in(-.1f,.1f)})):unit(plus(scale(cap.push,d.in(.4f,1)),scale(point,d.in(0,.6f))));
            const float past=how==1?d.in(.006f,.012f):d.in(.02f,.06f),speed=how==1?d.in(.05f,.4f):d.in(.15f,1.2f),dt=1/float(std::array{72,75,80,90}[size_t(d.of(4))]);
            c.ready(w);stop.reset();
            c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.voice.release();
            ++hands;
            Vec was{},wasReal{};
            bool any=false;
            int hit=0,wrong=0;
            float nearest=100;              // over its cap, since it has been on it
            SwitchMagnet magnet;
            const float tremble=d.in(.0003f,.0015f),beat=d.in(8,12)*6.2831853f,a_=d.in(0,6.28f);
            // In, a moment there, and out again.
            const float deepest=past/dot(way,cap.push),hold=.35f;
            const float start=-.13f,inTime=(deepest-start)/speed,all_=2*inTime+hold;
            for(float t=0;t<all_;t+=dt){
                const float s=t<inTime?start+t*speed:t<inTime+hold?deepest:deepest-(t-inTime-hold)*speed;
                const Vec shake{tremble*std::sin(beat*t+a_),tremble*std::sin(1.13f*beat*t),tremble*std::sin(.91f*beat*t+2*a_)};
                GlovePose pose[2]{};
                pose[side]=g;
                pose[side].basis.position=plus(shake,minus(plus(to,scale(way,s)),tip));
                const auto caps=drawnCaps(c);       // as they stand when they are pushed: a lever is somewhere else afterwards
                const GlovePose real=pose[side];
#if defined(DRAWN)
                if(!before) pose[side].basis.position=plus(pose[side].basis.position,stop.held(side));
#endif
                c.frame(pose,dt);
                pose[side]=real;
                FingerTouch on{};
                Vec aside[2]{};
                const auto of=[&](const auto& panel){
                    if(const auto q=panel.touch(side);q.on && !on.on) on=q;
                    if(const Vec v=panel.aside(side);dot(v,v)>dot(aside[side],aside[side])) aside[side]=v;
                };
                of(c.ignition);of(c.buttons);of(c.trace);of(c.aux);of(c.ally);of(c.nine);
                aside[side]=stop.calm(side,aside[side],magnet.shift(side),dt);
                magnet.update(pose,dt,aside,nullptr);
                stop.touch[0]=stop.touch[1]={};
                stop.touch[side]={on.on,on.face,on.push};
#if defined(DRAWN)
                stop.pulled[side]=magnet.shift(side);
                stop.touch[side].down=on.depth>=fingerfeel::now().fires;
                stop.toSwitch[side]=before?0.f:SwitchNear::of(Ignition::fingertip(pose[side],side));
#endif
                const bool free[2]{true,true};
                stop.update(pose,dt,free);
                Vec at[HandStop::count];float r[HandStop::count];
                HandStop::place(side,pose[side],at,r);
                if(any) leap=std::max(leap,1000*(Pilot::norm(minus(at[0],was))-Pilot::norm(minus(real.basis.position,wasReal))));
                was=at[0];wasReal=real.basis.position;any=true;
                if(!on.on) nearest=100;
                else nearest=std::min(nearest,1000*std::abs(dot(minus(on.face,at[0]),on.push)-r[0]));
                for(size_t i=0;i<c.count.size();++i) if(c.count[i]){
                    if(int(i)!=cap.index){++wrong;c.count[i]=0;continue;}
                    hit+=c.count[i];
                    c.count[i]=0;
                    if(hit>1) continue;
                    const FingerTouch q=on.on?on:FingerTouch{true,cap.face,cap.push};
                    const float then=1000*std::abs(dot(minus(q.face,at[0]),q.push)-r[0]);
                    const float gap=k==Desk && w.n==2?std::min(then,nearest):then;      // that one counts as the finger turns back
                    gaps.push_back(gap);
#if defined(DRAWN)
                    turns.push_back(stop.turned(side)*57.3f);
#endif
                    // Which one is right under the drawn fingertip.
                    int under=-1;
                    float best=.006f;
                    for(const auto& s:caps) if(std::abs(dot(minus(at[0],s.face),s.push))<.025f){
                        const Vec e=minus(at[0],s.face);
                        const float off=std::max(std::abs(e.x)-s.wide,std::abs(dot(e,{0,s.push.z,-s.push.y}))-s.high);
                        if(off<best){best=off;under=s.index;}
                    }
                    away+=under!=cap.index;
                    if((under!=cap.index || gap>3) && !before && told++<3) std::printf("  %s %d, way %d: yaw %.0f pitch %.0f roll %.0f grip %.2f, %.2f m/s, %.0f mm past: %.1f mm over it, under it %s\n",names[k],w.n,how,double(p.yaw),double(p.pitch),double(p.roll),double(p.grip),double(speed),double(past*1000),double(gap),under<0?"nothing":Cabin::label(size_t(under)).c_str());
                }
            }
            none+=!hit;twice+=hit>1;others+=wrong;
            if(!hit && !before && told++<3) std::printf("  %s %d, way %d: yaw %.0f pitch %.0f roll %.0f grip %.2f, %.2f m/s, %.0f mm past: not pushed\n",names[k],w.n,how,double(p.yaw),double(p.pitch),double(p.roll),double(p.grip),double(speed),double(past*1000));
        }
        std::sort(gaps.begin(),gaps.end());std::sort(turns.begin(),turns.end());
        const auto at=[](const std::vector<float>& v,float p){return v.empty()?-1.f:v[std::min(v.size()-1,size_t(p*float(v.size())))];};
        std::printf("%-15s %d %6d %6d %6d %6d | %5.1f %5.1f %5.1f | %4d | %5.1f %5.1f | %5.1f\n",names[k],how,hands,none,twice,others,double(at(gaps,.5f)),double(at(gaps,.9f)),double(at(gaps,1)),away,double(at(turns,.5f)),double(at(turns,1)),double(leap));
        bad+=none+twice+others+away+(at(gaps,1)>3) + (hands<20);
    }
    // And what is no push: the hand is in the panel up to 6 cm and goes on along it, over the caps, 1 to 4 cm beside where it went in.
    int slides=0,ghosts=0,told=0;
    for(int n=0;n<900;++n){
        const auto caps=drawnCaps(c);
        const auto& from=caps[size_t(d.of(int(caps.size())))];
        const auto& to=caps[size_t(d.of(int(caps.size())))];
        const Vec way=minus(to.face,from.face);
        const float length=Pilot::norm(way);
        if(from.push.y>-.3f || to.push.y>-.3f || (from.push.y<-.99f)!=(to.push.y<-.99f) || length<.02f || length>.25f || (from.face.x>0)!=(to.face.x>0)) continue;
        const int side=from.face.x>0?1:0;
        const float in_=side?-1.f:1.f,deep=d.in(.01f,.06f),speed=d.in(.1f,.8f),dt=1/75.f;
        const Setup p{in_*d.in(-30,50),d.in(-70,0),in_*-1*d.in(-20,80),.15f,d.in(.3f,1.f)};
        const GlovePose g=hand({},p);
        const Vec tip=Ignition::fingertip(g,side);
        c.ready({Mute,0});stop.reset();
        c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.trace.reset(true);c.voice.release();
        SwitchMagnet magnet;
        ++slides;
        int pushed=-1;
        for(float t=-.4f;t<length/speed;t+=dt){
            // Into the panel first, and only then along it.
            const Vec at_=plus(plus(from.face,scale(way,std::clamp(t*speed/length,0.f,1.f))),scale(from.push,std::min(deep,deep+(t+.05f)*.5f)));
            GlovePose pose[2]{};
            pose[side]=g;
            pose[side].basis.position=minus(at_,tip);
            const GlovePose real=pose[side];
#if defined(DRAWN)
            if(!before) pose[side].basis.position=plus(pose[side].basis.position,stop.held(side));
#endif
            c.frame(pose,dt);
            pose[side]=real;
            FingerTouch on{};
            Vec aside[2]{};
            const auto of=[&](const auto& panel){
                if(const auto q=panel.touch(side);q.on && !on.on) on=q;
                if(const Vec v=panel.aside(side);dot(v,v)>dot(aside[side],aside[side])) aside[side]=v;
            };
            of(c.ignition);of(c.buttons);of(c.trace);of(c.aux);of(c.ally);of(c.nine);
            aside[side]=stop.calm(side,aside[side],magnet.shift(side),dt);
            magnet.update(pose,dt,aside,nullptr);
            stop.touch[0]=stop.touch[1]={};
            stop.touch[side]={on.on,on.face,on.push};
#if defined(DRAWN)
            stop.pulled[side]=magnet.shift(side);
            stop.touch[side].down=on.depth>=fingerfeel::now().fires;
            stop.toSwitch[side]=before?0.f:SwitchNear::of(Ignition::fingertip(pose[side],side));
#endif
            const bool free[2]{true,true};
            stop.update(pose,dt,free);
            if(t<.02f){c.count.fill(0);continue;}       // what it went in at counts, once
            for(size_t i=0;i<30;++i) if(c.count[i] && int(i)!=from.index) pushed=int(i);
        }
        ghosts+=pushed>=0;
        if(pushed>=0 && !before && told++<4) std::printf("  along behind the panel from %s to %s, %.0f mm in: pushed %s\n",Cabin::label(size_t(from.index)).c_str(),Cabin::label(size_t(to.index)).c_str(),double(deep*1000),Cabin::label(size_t(pushed)).c_str());
    }
    std::printf("hands that slide along behind the panel: %d of %d pushed something\n",ghosts,slides);
    bad+=ghosts+(slides<100);
    });
    std::printf(before?"as it was\n":bad?"FAIL\n":"drawn push OK\n");
    return before?0:bad!=0;
}
