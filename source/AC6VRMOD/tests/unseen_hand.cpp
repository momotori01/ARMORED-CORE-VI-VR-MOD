// A hand that goes out of the sight of the headset's cameras while it holds a stick, and the presses of one thumb that
// used to come out as something else. From the sampled hand to the pad the game reads. CPU only.
#include "lean_hand.hpp"
#include "arm_trace_controls.hpp"
#include "controllers.hpp"
#include "switch_pulse.hpp"
#include <cstdio>
#include <cstring>

namespace {
using namespace ac6;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"unseen_hand:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float frame=1.f/90;

struct Pilot {
    Pair pair{};
    HandInput raw[2]{};
    Buttons b[2]{};
    Levers levers{};
    armtrace::HandGate gate[2];
    SwitchPulse port;
    AuxSwitches aux{};
    Ignition ignition{};
    ULONGLONG t=1000;
    bool gone[2]{};
    float out[2]{};
    Vec by[2]{};
    float open,shut;
    Pilot(bool force,bool toggle):open(0),shut(force?.10f:.75f){
        pair.panel={{0,0,0,1},{0,0,-2}};
        levers.toggle=toggle;
        for(int i=0;i<2;++i) raw[i].force=force;
        step();
    }
    // One sample of the runtime and one picture. What the game reads right after the picture.
    XINPUT_GAMEPAD step(unsigned trace=0){
        for(int i=0;i<2;++i){
            auto& h=raw[i];
            h.tracked=h.oriented=!gone[i];
            out[i]=gone[i]?out[i]+frame:0;
            // As Display::sampleGrips: only a hand on a stick, or under ARM TRACE, goes on without a place.
            h.unseen=gone[i] && (levers.side[i].latched || trace)?out[i]:0;
            h.position=gone[i]?Vec{}:Camera{}.fromXR(minus(plus(grips[i],by[i]),eyePoint));
            h.rotation=leansWith(by[i],levers.side[i].twist);
            h.trigger=b[i].trigger;
        }
        t+=11;
        port.observe(raw,b,levers,pair.panel,t,aux,ignition);
        XINPUT_STATE between{};
        port.read(between,t,true);
        early=between.Gamepad;
        if(trace) levers.clear(); else levers.update(raw,pair);
        Buttons use[2]{b[0],b[1]};
        for(int i=0;i<2;++i) gate[i].filter(use[i],raw[i],levers.side[i].latched,trace!=0);
        const auto p=armtrace::pad(trace,levers,use);
        port.publish(&p,++t,true,{},trace);
        XINPUT_STATE s{};
        port.read(s,t,true);
        return s.Gamepad;
    }
    XINPUT_GAMEPAD early{};    // and between the next sample and its picture
    XINPUT_GAMEPAD wait(float seconds){XINPUT_GAMEPAD p{};for(float s=0;s<seconds;s+=frame) p=step();return p;}
    void take(){
        for(auto& h:raw) h.pressure=open;
        step();
        for(auto& h:raw) h.pressure=shut;
        step();
        if(levers.toggle){for(auto& h:raw) h.pressure=open;step();}
        step();
    }
};
bool fires(const XINPUT_GAMEPAD& p,int i){return (i?p.bRightTrigger:p.bLeftTrigger)==255;}
SHORT way(const XINPUT_GAMEPAD& p,int i){return i?p.sThumbRX:p.sThumbLX;}

bool held(){
    for(bool force:{true,false}) for(bool toggle:{false,true}) for(bool twist:{false,true}) for(int i:{0,1}){
        Pilot s(force,toggle);
        s.levers.select(false,twist);
        s.take();
        REQUIRE(s.levers.side[0].latched && s.levers.side[1].latched);
        s.by[0]={.05f,0,0};s.by[1]={twist?0:.05f,0,.05f};
        s.step();
        for(auto& b:s.b) b.trigger=1;
        const auto before=s.step();
        REQUIRE(fires(before,0) && fires(before,1) && way(before,0)>10000 && (twist || way(before,1)>10000) && before.sThumbRY<-10000);
        // Out of sight: nothing changes, neither in the picture nor between two of them.
        s.gone[i]=true;
        for(int n=0;n<int(.45f/frame);++n){
            const auto p=s.step();
            REQUIRE(!std::memcmp(&p,&before,sizeof(p)) && !std::memcmp(&s.early,&before,sizeof(p)));
        }
        // Its buttons go on meaning what they say.
        s.b[i].trigger=0;
        auto p=s.step();
        REQUIRE(!fires(p,i) && fires(p,1-i));
        s.b[i].trigger=1;s.b[i].primary=true;s.b[i].secondary=true;
        p=s.step();
        REQUIRE(fires(p,i) && (p.wButtons&(i?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER)) &&
                (p.wButtons&(i?XINPUT_GAMEPAD_A:XINPUT_GAMEPAD_X)));
        s.b[i].primary=s.b[i].secondary=false;
        // The turn ends by itself, without a jump; walking on goes on longer.
        SHORT last=before.sThumbRY;
        for(int n=0;n<int(.5f/frame);++n){
            p=s.step();
            if(i){REQUIRE(p.sThumbRY>=last && p.sThumbRY-last<4000);last=p.sThumbRY;}
            else REQUIRE(way(p,0)==way(before,0));
        }
        if(i) REQUIRE(!p.sThumbRY && !p.sThumbRX);
        p=s.wait(2);
        REQUIRE(i?way(p,0)==way(before,0) && !p.sThumbRY:way(p,0)==way(before,0));
        p=s.wait(2);
        REQUIRE((i || !way(p,0)) && s.levers.side[i].latched && fires(p,i));
        // Seen again: the hand is where it is, and still on the stick.
        s.gone[i]=false;
        p=s.step();
        REQUIRE(!std::memcmp(&p,&before,sizeof(p)));
        // Somewhere else by now, and still closed: it holds the stick.
        s.gone[i]=true;s.step();
        s.by[i]={0,.40f,0};s.gone[i]=false;
        REQUIRE(fires(s.step(),i) && s.levers.side[i].latched);
    }
    return true;
}
bool letGo(){
    for(bool force:{true,false}) for(bool toggle:{false,true}) for(int i:{0,1}){
        Pilot s(force,toggle);
        s.take();
        s.by[i]={0,0,.05f};
        s.b[i].trigger=1;
        REQUIRE(fires(s.step(),i));
        s.gone[i]=true;
        s.wait(.2f);
        // Opening the hand lets go, seen or not; with the toggle it is the next squeeze.
        s.raw[i].pressure=toggle?s.shut:s.open;
        auto p=s.step();
        REQUIRE(!fires(s.early,i) && !fires(p,i) && !p.sThumbLY && !p.sThumbRY && !s.levers.side[i].latched);
        // It cannot take hold where nobody sees it, and not by coming back closed.
        s.raw[i].pressure=s.open;s.step();
        s.raw[i].pressure=s.shut;s.wait(.1f);
        REQUIRE(!s.levers.side[i].latched);
        s.gone[i]=false;
        REQUIRE(!fires(s.wait(.1f),i) && !s.levers.side[i].latched);
        s.raw[i].pressure=s.open;s.step();
        s.raw[i].pressure=s.shut;s.step();
        REQUIRE(s.levers.side[i].latched && !fires(s.step(),i));          // the trigger was held all along: a new pull
        s.b[i].trigger=0;s.step();s.b[i].trigger=1;
        REQUIRE(fires(s.step(),i));
        // A controller that does not answer (switched off, asleep) holds nothing.
        s.gone[i]=true;s.step();
        s.raw[i].unseen=0;
        HandInput none[2]{s.raw[0],s.raw[1]};
        none[i]={};
        s.levers.update(none,s.pair);
        REQUIRE(!s.levers.side[i].latched && !s.levers.side[i].axis.x && !s.levers.side[i].axis.y);
    }
    // A hand on nothing that was never seen takes nothing.
    Pilot s(true,false);
    s.gone[0]=s.gone[1]=true;
    for(auto& h:s.raw) h.pressure=1;
    REQUIRE(!s.wait(.2f).wButtons && !s.levers.side[0].latched && !s.levers.side[1].latched);
    return true;
}
bool traced(){
    // Both hands free, the thumbs fly. Arms that swing leave the cameras' sight all the time.
    for(int i:{0,1}){
        Pilot s(true,false);
        for(auto& b:s.b) b.stick={};
        s.step(armtrace::both);s.step(armtrace::both);
        s.b[i].stick={0,1};
        auto p=s.step(armtrace::both);
        REQUIRE((i?p.sThumbRY:p.sThumbLY)==32767);
        s.gone[0]=s.gone[1]=true;
        for(int n=0;n<200;++n){
            p=s.step(armtrace::both);
            REQUIRE((i?p.sThumbRY:p.sThumbLY)==32767 && !p.wButtons);
        }
        s.b[i].trigger=1;s.b[i].secondary=true;
        p=s.step(armtrace::both);
        REQUIRE(!p.bLeftTrigger && !p.bRightTrigger && !p.wButtons);      // still no weapon
    }
    return true;
}
// Pressing a stick in leans it. The press counts, the lean does not until the stick has come back.
bool pressed(){
    for(int i:{0,1}){
        const WORD click=i?XINPUT_GAMEPAD_RIGHT_THUMB:XINPUT_GAMEPAD_LEFT_THUMB,up=i?XINPUT_GAMEPAD_B:XINPUT_GAMEPAD_DPAD_DOWN;
        Pilot s(true,false);
        s.take();
        s.b[i].stick={0,1};
        REQUIRE(s.step().wButtons==up);
        s.b[i].stick={};s.step();
        s.b[i].click=true;
        REQUIRE(s.step().wButtons==click);
        s.b[i].stick={0,.9f};
        REQUIRE(s.step().wButtons==click);
        s.b[i].click=false;
        REQUIRE(!s.step().wButtons);
        s.b[i].stick={};s.step();
        s.b[i].stick={0,.9f};
        REQUIRE(s.step().wButtons==up);
        // Flying with the thumbs, a press must not stop the AC.
        Pilot f(true,false);
        f.step(armtrace::both);
        f.b[i].stick={0,1};f.b[i].click=true;
        f.step(armtrace::both);
        f.b[i].click=false;f.step(armtrace::both);
        f.b[i].click=true;
        const auto p=f.step(armtrace::both);
        REQUIRE((i?p.sThumbRY:p.sThumbLY)==32767 && p.wButtons==click);
    }
    return true;
}
bool wand(int hand){
    const unsigned brief=hand?350:600;      // the left one is a repair kit when it is held (BACKLOG 182)
    using namespace controllers;
    PadZone z;
    MenuTap tap;
    Buttons b;
    uint64_t ms=1000;
    const auto go=[&](XrVector2f at,bool press,bool menu,bool sides=true,unsigned by=11){
        ms+=by;
        const Pad p{at,true,press,menu,true};
        b={};
        face(z,p,false,false,b,sides,tap.step(p,ms,hand));
        return b.stick.y;
    };
    REQUIRE(!go({},false,false));
    // The menu button alone: up, for a tenth of a second after it was let go.
    REQUIRE(!go({},false,true) && !go({},false,true,true,200) && go({},false,false)==1 && go({},false,false,true,80)==1 && !go({},false,false,true,30));
    // Held: down, from then on until it is let go, and no up after it.
    REQUIRE(!go({},false,true) && !go({},false,true,true,brief-10) && go({},false,true)==-1 && go({},false,true,true,5000)==-1 && !go({},false,false));
    // The pad pressed in the middle of it is what it is with the menu button, and ends it.
    REQUIRE(!go({},false,true) && go({},false,true,true,brief+50)==-1 && go({0,.8f},true,true)==1 && !go({},false,true) && !go({},false,true,true,900) && !go({},false,false));
    // With the pad it is what it was, and nothing more when it is let go.
    REQUIRE(!go({},false,true) && go({0,.8f},true,true)==1 && !go({0,.8f},false,true) && !go({},false,false));
    REQUIRE(!go({},false,true) && go({0,-.8f},true,true)==-1 && !go({},false,true) && !go({},false,false));
    // Who holds it and takes half a second to reach the rim has said nothing on the way: on the left that would be a kit.
    REQUIRE(!go({},false,true) && (hand || !go({},false,true,true,500)) && go({0,.8f},true,true)==1 && !go({},false,true) && !go({},false,false));
    // The pad first: a shoulder weapon, and nothing after it.
    REQUIRE(!go({0,.8f},true,false) && b.secondary && !go({0,.8f},true,true) && b.secondary && !go({0,.8f},false,true) && !go({},false,false));
    // A press of the pad right after the tap is that press alone.
    REQUIRE(!go({},false,true) && go({},false,false)==1 && !go({0,.8f},true,false) && b.secondary);
    go({},false,false);
    // The rim's sides choose, on the left. On the right they belong to the two halves.
    go({-.8f,.1f},true,false);REQUIRE(b.stick.x==-1 && !b.secondary && !b.primary);go({},false,false);
    for(float x:{-.8f,.8f}){
        go({x,.1f},true,false,false);REQUIRE(!b.stick.x && b.secondary && !b.primary && !b.click);go({},false,false);
        go({x,-.1f},true,false,false);REQUIRE(!b.stick.x && !b.secondary && b.primary && !b.click);go({},false,false);
    }
    go({.2f,.1f},true,false,false);REQUIRE(b.click && !b.secondary);go({},false,false);
    // Held as the hand takes the stick: nothing, until it was let go once.
    tap={};
    REQUIRE(!go({},false,true) && !go({},false,false) && !go({},false,true) && go({},false,false)==1);
    // Free hands: the pad is the stick, the menu button nothing.
    Buttons f;
    const Pad p{{.1f,.2f},true,false,false,true};
    for(int menu:{1,-1}) face(z={},p,false,true,f,true,menu);
    REQUIRE(f.stick.x==.1f && f.stick.y==.2f);
    return true;
}
bool drawn(){
    // The glove stays on the stick, with the finger on the trigger.
    HandInput h;
    h.unseen=.1f;h.trigger=1;
    GlovePose g;
    g.update(h,{{0,0,0,1},{0,0,-2}});
    REQUIRE(!g.visible);
    g.unseen(h);
    g.onHandle(1,{.5f,0},false);
    GlovePose want;
    h.tracked=h.oriented=true;
    h.position=Camera{}.fromXR(minus(grips[1],eyePoint));
    want.update(h,{{0,0,0,1},{0,0,-2}});
    want.onHandle(1,{.5f,0},false);
    REQUIRE(g.visible && want.visible && g.index==want.index && g.grip==want.grip && !std::memcmp(&g.basis,&want.basis,sizeof(Camera)));
    return true;
}
}
int main(){
    if(!held() || !letGo() || !traced() || !pressed() || !wand(0) || !wand(1) || !drawn()) return 1;
    std::puts("unseen hand OK");
    return 0;
}
