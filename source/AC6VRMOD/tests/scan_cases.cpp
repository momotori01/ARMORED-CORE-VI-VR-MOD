// CPU-only. Pass offline/addons/cockpit.ac6mesh for the stock asset checks.
// AC6VR_SCAN_CONNECTED enables the auxiliary-switch and pad integration tests.
#include "../src/scan_mesh.hpp"
#include "../src/scan_pad.hpp"
#include "../src/switch_pulse.hpp"
#ifdef AC6VR_SCAN_CONNECTED
#include "controls_contacts.hpp"
#include "../src/pad_delivery.hpp"
#endif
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
#include <cstring>
#include <fstream>

using namespace ac6;
#define CHECK(expr) do {if(!(expr)){std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#expr);std::exit(1);}}while(0)
namespace {
void asset(const char* file){
    std::ifstream in(file,std::ios::binary);
    char tag[8]{};
    unsigned n{};
    CHECK(in.read(tag,8) && !std::memcmp(tag,"AC6CAB03",8));
    CHECK(in.read(reinterpret_cast<char*>(&n),4) && n==PurgeMount::stockVertices);
    std::vector<PurgeMount::Vertex> raw(n);
    CHECK(in.read(reinterpret_cast<char*>(raw.data()),n*sizeof(raw[0])));
    auto mapped=raw;
    mapped[3*34028].pos.y+=.01f;
    CHECK(!ScanMount::map(mapped) && mapped[3*32540].part==0);
    mapped=raw;
    CHECK(ScanMount::map(mapped));
    unsigned counts[41]{};
    for(unsigned i=0;i<n;++i){
        CHECK(!std::memcmp(&raw[i],&mapped[i],8*sizeof(float)));
        if(mapped[i].part!=raw[i].part){
            int id=int(mapped[i].part);
            CHECK(id==26 || id==39 || id==40);
            ++counts[id];
        }
    }
    CHECK(counts[26]==114 && counts[39]==114 && counts[40]==360);
    CHECK(mapped[3*33758].part==0); // former keypad position
    CHECK(PurgeMount::map(mapped));
    std::puts("PASS CAB03: 2 original caps + 3 lenses, geometry and UV unchanged");
}
void timing(){
    GlovePose poses[2]{};
    poses[0].visible=poses[1].visible=true;
    for(int hz:{30,60,72,80,90,100,120,144}){
        ScanPanel panel;
        auto update=[&](int manual,int toggle,bool purging=false){
            panel.update(1.f/hz,true,poses,manual,toggle,purging);
            return panel.request.hand;
        };
        CHECK(update(-1,1)==1 && panel.automatic);
        CHECK(panel.pack(0)==float(1<<19));
        for(int n=1;n<=hz*5;++n) CHECK(update(-1,-1)==(n%(hz/2)?-1:1));
        CHECK(update(0,-1)==0);
        for(int n=1;n<hz/2;++n) CHECK(update(-1,-1)==-1);
        CHECK(update(-1,-1,true)==-1 && !panel.request.live);
        for(int n=1;n<hz/2;++n) CHECK(update(-1,-1)==-1);
        CHECK(update(-1,-1)==1);
        CHECK(update(-1,0)==-1 && !panel.request.live && !panel.automatic);
        CHECK(update(-1,1)==1);
        poses[1].visible=false;
        for(int n=0;n<hz;++n) CHECK(update(-1,-1)==-1 && panel.automatic);  // AUTO is a switch: it waits for the hand
        poses[1].visible=true;
        for(int n=1;n<hz/2;++n) CHECK(update(-1,-1)==-1);
        CHECK(update(-1,-1)==1 && panel.automatic);
        CHECK(update(-1,1)==-1 && !panel.automatic);
        for(float dt:{0.f,-1.f,.201f,std::numeric_limits<float>::quiet_NaN()}){
            CHECK(update(-1,1)==1);
            panel.update(dt,true,poses,-1,-1,false);
            CHECK(!panel.request.live && panel.automatic);  // time that cannot be: nothing goes out, the switch stays
            CHECK(update(-1,1)==-1 && !panel.automatic);
        }
        // The squad's pause, a menu, a new middle of the seat: it rests, and begins its interval again after it.
        CHECK(update(-1,1)==1);
        panel.rest();
        CHECK(panel.automatic && !panel.request.live);
        for(int n=1;n<hz/2;++n) CHECK(update(-1,-1)==-1);
        CHECK(update(-1,-1)==1);
        CHECK(update(-1,1)==-1 && !panel.automatic);
        CHECK(update(-1,0)==0);
        panel.update(.01f,false,poses,-1,-1,false);
        CHECK(!panel.request.live && !panel.automatic);
    }
    std::puts("PASS immediate + 500 ms, manual reset, purge exclusion, disable, tracking loss, 30-144 Hz");
}
void delivery(){
    XINPUT_GAMEPAD live{};
    live.sThumbLX=8100;
    live.sThumbRY=-12345;
    live.bRightTrigger=193;
    live.wButtons=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_LEFT_SHOULDER;
    for(int bit:{XINPUT_GAMEPAD_START,XINPUT_GAMEPAD_BACK,XINPUT_GAMEPAD_DPAD_UP,
                  XINPUT_GAMEPAD_DPAD_LEFT,XINPUT_GAMEPAD_DPAD_RIGHT,XINPUT_GAMEPAD_DPAD_DOWN}){
        ScanDelivery scan;
        DWORD serial{};
        scan.publish({0,true},live,10);
        XINPUT_GAMEPAD other{};other.wButtons=WORD(bit);
        scan.publish({-1,true},other,11);
        auto read=live;
        scan.read(read,12,serial);
        CHECK(!std::memcmp(&live,&read,sizeof(read)) && serial==0);
    }
    ScanDelivery scan;
    DWORD serial{};
    scan.publish({1,true},live,0);
    auto copy=live;
    scan.read(copy,50,serial);
    CHECK(!std::memcmp(&copy,&live,sizeof(copy)) && !serial);
    scan.publish({1,true},live,55);
    scan.publish({},live,56);
    scan.read(copy,57,serial);
    CHECK(!serial);
    scan.publish({1,true},live,58);
    HandInput lost[2]{};
    scan.checkHand(lost);
    scan.read(copy,59,serial);
    CHECK(!serial);
    std::puts("PASS D-pad / menu / timeout / cancellation interlocks");
}
#ifdef AC6VR_SCAN_CONNECTED
void interlocks(){
    using A=AuxSwitches;
    constexpr WORD down=XINPUT_GAMEPAD_DPAD_DOWN;
    for(int side:{0,1})for(bool thumb:{false,true})for(int k=A::LeftArm;k<A::Count;++k){
        control_tests::SeatInput s;
        s.ignition.running();
        ScanPanel scan;
        SwitchPulse overlay;
        PadDelivery pad;
        Buttons buttons[2]{};
        ULONGLONG now=0;
        auto frame=[&](bool enabled=true){
            now+=10;
            overlay.observe(s.raw,buttons,s.levers,s.pair.panel,now,s.aux,s.ignition);
            s.frame();
            auto& a=s.aux;
            if(!enabled)a.reset();
            scan.update(.01f,enabled,s.poses,-1,a.autoHand,a.purging());
            auto out=armtrace::pad(0,s.levers,buttons,a.pulse==A::Scan?A::None:a.pulse,s.ignition.pausePulse);
            CHECK(pad.publish(overlay,enabled?&out:nullptr,scan.request,0,now,true,true)==enabled);
            XINPUT_STATE poll{};
            pad.read(overlay,poll,now+1,true,true);
            return poll.Gamepad;
        };
        auto cap=[&](int key,float z){s.target(side,plus(A::keyFace[key],scale(A::keyPush[key],z)));};
        const auto slot=A::Slot(k);
        for(float z:{-.06f,-.012f,.012f}){
            cap(A::Auto,z);
            CHECK(frame().wButtons==(z>0?down:0));
        }
        cap(A::Auto,-.060f);
        s.rocker(1-side,slot,-.060f,thumb);
        for(int n=1;n<50;++n)CHECK(!frame().wButtons);
        // Precisely the AUTO deadline. Neither a conflicting digit nor an
        // unarmed finger left on a rocker is a new purge press.
        cap(A::DeskAccess,-.012f);
        s.rocker(1-side,slot,-.012f,thumb);
        for(int n=0;n<135;++n){
            if(n==15)cap(A::DeskAccess,-.060f);
            if(n==30)s.rocker(1-side,slot,.012f,thumb);
            const auto p=frame();
            CHECK(!p.wButtons && !p.bLeftTrigger && !p.bRightTrigger && !scan.request.live);
            CHECK(scan.automatic && !s.aux.packed());
        }
        // Fully withdraw and then make a single deliberate purge.
        for(float z:{-.06f,-.012f,.002f}){
            s.rocker(1-side,slot,z,thumb);
            CHECK(!frame().wButtons);
        }
        s.rocker(1-side,slot,.012f,thumb);
        const auto expected=switchPad({},slot,false),actual=frame();
        CHECK(!std::memcmp(&actual,&expected,sizeof(expected)));
        for(int n=0;n<75;++n)CHECK(!frame().wButtons);
        s.rocker(1-side,slot,-.060f,thumb);
        for(int n=1;n<50;++n)CHECK(!frame().wButtons);
        CHECK(frame().wButtons==down);
        // The other index goes missing just as the AUTO owner touches a
        // rocker. Inhibition must not depend on the order of the four digits.
        s.target(1-side,plus(A::keyFace[A::DeskAccess],scale(DeskKeys::push,-.060f)));
        for(int n=1;n<49;++n)CHECK(!frame().wButtons);
        s.target(1-side,plus(A::keyFace[A::DeskAccess],scale(DeskKeys::push,-.012f)));
        CHECK(!frame().wButtons && s.aux.atDesk(1-side) && !s.aux.hover[A::Scan]);
        s.raw[1-side]={};
        s.rocker(side,slot,-.012f,thumb);
        CHECK(!frame().wButtons && scan.automatic && !scan.request.live);
        cap(A::Auto,.012f);
        CHECK(!frame(false).wButtons && !scan.automatic && scan.pack(0)==0);
        for(int n=0;n<100;++n)CHECK(!frame().wButtons && !scan.automatic);
    }
    std::puts("PASS AUTO contact cancellation, 16 index/thumb purges, 500 ms restart, disarm and held return");
}
void stickReturn(){
    constexpr WORD down=XINPUT_GAMEPAD_DPAD_DOWN;
    for(int fault=0;fault<8;++fault)for(bool mixed:{false,true}){
        if(fault==7 && mixed)continue; // Only an isolated down has a 50 ms lifetime.
        SwitchPulse port;
        Levers grip;
        grip.side[0].latched=true;
        if(mixed)grip.side[0].axis={.5f,0};
        Buttons buttons[2]{};
        buttons[0].stick={0,-1};                       // down is the repair kit (BACKLOG 182), and no scan
        CHECK(typeA(grip,buttons).wButtons==XINPUT_GAMEPAD_DPAD_UP);
        buttons[0].stick={0,1};
        auto held=typeA(grip,buttons);
        CHECK(held.wButtons==down);
        auto poll=[&](unsigned t,bool expected){
            XINPUT_STATE state{};
            CHECK(port.read(state,t,true));
            CHECK(state.Gamepad.wButtons==(expected?down:0) && state.Gamepad.sThumbLX==held.sThumbLX);
        };
        port.publish(&held,0,true);
        poll(1,true);
        if(!fault){
            XINPUT_STATE physical{17,{XINPUT_GAMEPAD_A}};
            // 111 (pad_turn.hpp): the hand holds its lever, so the hands have the game and a button of the gamepad changes nothing.
            CHECK(port.read(physical,2,true) && physical.Gamepad.wButtons==down && physical.Gamepad.sThumbLX==held.sThumbLX);
            continue;
        }else if(fault==1)port.publish(nullptr,2,true);
        else if(fault==2)port.publish(&held,2,false);
        else if(fault==3){
            XINPUT_STATE empty{};
            CHECK(!port.read(empty,100,true));
        }else if(fault==6){
            control_tests::SeatInput seat;
            port.observe(seat.raw,buttons,grip,seat.pair.panel,2,seat.aux,seat.ignition);
            port.publish(&held,102,true);
            CHECK(!port.accepted());
        }else if(fault==7){
            poll(50,false);
        }else{
            auto edge=switchPad({},AuxSwitches::RightArm,fault==4);
            port.publish(&edge,2,true);
            XINPUT_STATE cmd{};
            CHECK(port.read(cmd,3,true) && !std::memcmp(&cmd.Gamepad,&edge,sizeof(edge)));
        }
        unsigned start=fault==3?101:fault==6?103:fault==7?51:4;
        for(unsigned i=0;i<12;++i){
            port.publish(&held,start+i*10,true);
            poll(start+i*10+1,false);
        }
        XINPUT_GAMEPAD released{};
        port.publish(&released,start+120,true);
        port.publish(&held,start+130,true);
        poll(start+131,true);
    }
    // A weapon that is let go during the scan and pressed again before the thumb is back fires again.
    for(bool alone:{false,true}){
        SwitchPulse port;
        XINPUT_GAMEPAD fire{};fire.wButtons=down|XINPUT_GAMEPAD_RIGHT_SHOULDER;fire.bRightTrigger=255;
        XINPUT_GAMEPAD scan{};scan.wButtons=down;
        if(!alone) scan.sThumbLX=9000;
        unsigned t=0;
        for(const auto* p:{&fire,&scan,&fire}){
            port.publish(p,t+=10,true);
            XINPUT_STATE s{};
            CHECK(port.read(s,t+1,true) && s.Gamepad.wButtons==p->wButtons && s.Gamepad.bRightTrigger==p->bRightTrigger);
        }
    }
    std::puts("PASS held lever D-pad cannot restart after takeover, disable, focus, timeout, pause or purge");
}
GlovePose touch(int hand,Vec cap,float depth,Vec push=ScanPanel::push){
    GlovePose g{};
    g.visible=true;g.index=.15f;
    g.basis.position=minus(plus(cap,scale(push,depth)),Ignition::fingertip(g,hand));
    return g;
}
GlovePose touch(int hand,int key,float depth){return touch(hand,AuxSwitches::keyFace[key],depth,AuxSwitches::keyPush[key]);}
// What the shader is told of a key: 0 up, 31 down.
int inBy(int number,int key){
    int in=0;
    if((number&7)==1) for(int at:{3,11}) if((number>>at&7)==key) in=std::max(in,number>>at>>3&31);
    return in;
}
void gestures(){
    using A=AuxSwitches;
    for(int side:{0,1}) for(int key:{int(A::DeskAccess),int(A::Auto)}){
        const bool row=key==A::Auto;
        const Vec cap=A::keyFace[key];
        GlovePose poses[2]{};
        A a{};
        ScanPanel s{};
        auto step=[&](float z,bool live=true){
            poses[side]=touch(side,cap,z,A::keyPush[key]);
            a.update(poses,.01f,live);
            CHECK(a.tagHand<0 && a.detachHand<0 && a.repairHand<0 && !a.repair());
            s.update(.01f,live,poses,-1,a.autoHand,a.purging());
            return s.request.hand;
        };
        CHECK(step(-.010f)==-1 && step(.012f)==-1);
        CHECK(step(-.060f)==-1 && step(-.012f)==-1 && step(.0025f)==-1 && !a.access());
        CHECK(std::abs(a.in(key)-.5f)<.001f && std::abs(inBy(int(a.packed()),key)-15.5f)<1 && a.travel[A::Scan]==0);
        CHECK(step(.012f)==(row?side:-1) && s.automatic==bool(row) && a.access()==!row);  // ACCESS does not scan
        CHECK(a.pulse==(row?A::None:A::Scan) && a.pulseHand()==(row?-1:side));
        if(!row) CHECK(minus(a.pulseAt(),cap).x==0 && minus(a.pulseAt(),cap).z==0);
        CHECK((int(s.pack(a.packed()))>>19)==int(row));
        CHECK(inBy(int(s.pack(a.packed()))&~int(ScanPanel::autoBit),key)==31);
        for(int n=1;n<=100;++n) CHECK(step(.012f)==(row && !(n%50)?side:-1) && a.access()==!row);
        CHECK(step(-.060f)==-1 && step(-.012f)==-1 && step(.012f)==-1 && a.access()==!row);
        CHECK(!s.automatic);
        CHECK(step(.012f,false)==-1 && !a.access() && step(.012f)==-1 && !a.access());
        // No contact at the former numeric key, even on a full gesture.
        poses[side]={};a.update(poses,.1f);
        for(float z:{-.060f,-.012f,.012f}){poses[side]=touch(side,{.35026f,.58012f,.41889f},z);a.update(poses,.01f);CHECK(!a.packed() && a.pulse==A::None && a.autoHand<0);}
    }
    // ALLY TAG and LEVER DETACH: once for a push, however long it is held, and nothing else. The settings are the add-on's.
    for(int side:{0,1}) for(int key:{int(A::Tag),int(A::Detach)}){
        GlovePose poses[2]{};
        A a{};
        int swaps=0;
        auto step=[&](float z){poses[side]=touch(side,key,z);a.update(poses,.01f);swaps+=(key==A::Tag?a.tagHand:a.detachHand)==side;CHECK((key==A::Tag?a.detachHand:a.tagHand)<0 && a.pulse==A::None && a.autoHand<0 && !a.access() && !a.repair());};
        for(int n=1;n<=3;++n){
            step(-.060f);step(-.012f);
            CHECK(swaps==n-1 && !inBy(int(a.packed()),key));
            for(int k=0;k<100;++k) step(.012f);
            CHECK(swaps==n && a.in(key)==1 && inBy(int(a.packed()),key)==31);
        }
    }
    // Two hands at two keys have nothing to do with each other.
    for(int left:{int(A::Detach),int(A::Tag),int(A::DeskAccess),int(A::Auto),int(A::Repair)}) for(int right:{int(A::Detach),int(A::Tag),int(A::DeskAccess),int(A::Auto),int(A::Repair)}) for(int later:{0,3,40}){
        A a{};
        int got[A::Keys]{},kits=0;
        bool kit=false,open=false;
        int opens=0;
        for(int n=0;n<140;++n){
            GlovePose poses[2]{};
            const auto way=[](int t){return t<0?-.060f:t<8?-.060f+.009f*float(t):t<80?.012f:-.060f;};
            poses[0]=touch(0,left,way(n-2));poses[1]=touch(1,right,way(n-2-later));
            a.update(poses,.01f);
            got[A::DeskAccess]+=a.pulse==A::Scan;got[A::Detach]+=a.detachHand>=0;got[A::Tag]+=a.tagHand>=0;got[A::Auto]+=a.autoHand>=0;got[A::Repair]+=a.repairHand>=0;
            if(a.repair() && !kit) ++kits;
            kit=a.repair();
            if(a.access() && !open) ++opens;
            open=a.access();
            if(n>20+later && n<80) CHECK(a.in(left)==1 && a.in(right)==1 && inBy(int(a.packed()),left)==31 && inBy(int(a.packed()),right)==31);
        }
        for(int k=0;k<A::Keys;++k) CHECK(got[k]==(left==k || right==k?1:0));
        CHECK(opens==(left==A::DeskAccess || right==A::DeskAccess?1:0) && kits==(left==A::Repair || right==A::Repair?1:0) && !a.packed());
    }
    for(int mode=1;mode<5;++mode){
        A a{};
        for(float z:{-.060f,-.012f,.012f,.014f}){
            GlovePose poses[2]{touch(0,A::Auto,z),{}};
            if(mode==1) poses[1]=touch(1,A::buttons[A::LeftArm],z,A::push[A::LeftArm]);    // a purge rocker beside anything else: neither
            if(mode==2) poses[0].actuator[3]=1;
            if(mode==3 && z==.012f) poses[0].visible=false;
            if(mode==4) poses[0].index=1;
            a.update(poses,.01f);
            CHECK(a.pulse==A::None && a.autoHand<0 && !a.access());
        }
    }
    std::puts("PASS index L/R, half travel, hold, withdrawal, old key inactive, crossings, pause, grip");
}
// From in front of one key to behind the other in a single picture. What counts is where the finger goes through the panel: the key on
// whose side of the middle that is, and never both. In the very middle no hand can be told to have meant one of them, and the
// rounding of its place decides: one or none.
void between(){
    using A=AuxSwitches;
    const Vec apart=minus(ScanPanel::lower,ScanPanel::upper);
    const float length=std::sqrt(dot(apart,apart));
    for(int side:{0,1}) for(int row:{0,1}) for(float off:{-.004f,-.001f,0.f,.001f,.004f}){
        A a{};
        int swaps=0,detaches=0;
        for(float z:{-.060f,-.012f,.012f,.014f,.014f}){
            const Vec key=(z<0)==bool(row)?ScanPanel::lower:ScanPanel::upper;
            GlovePose poses[2]{};
            poses[side]=touch(side,plus(key,scale(apart,off/length)),z);
            a.update(poses,.01f);
            swaps+=a.tagHand>=0;
            detaches+=a.detachHand>=0;
        }
        CHECK(swaps+detaches<=1);
        if(off!=0) CHECK(swaps==(off>0) && detaches==(off<0));
    }
    std::puts("PASS between LEVER DETACH and ALLY TAG: the one on whose side the finger goes in, never both");
}
void accessKey(){
    using A=AuxSwitches;
    for(int side:{0,1}) for(int key:{int(A::DeskAccess)}) for(int hz:{60,72,90,120}){
        A a{};
        GlovePose poses[2]{};
        const float dt=1.f/hz;
        auto step=[&](float z){poses[side]=touch(side,key,z);a.update(poses,dt);return a.access();};
        auto away=[&]{int n=0;while(step(-.060f)) CHECK(++n<100);return n;};
        const int least=int(std::ceil(A::tap*hz-.001f))-1;
        // Only touched: nothing. A press of one frame lasts long enough for a game of 30 frames a second.
        CHECK(!step(-.060f) && !step(-.012f) && !step(.001f) && !step(-.012f));
        CHECK(step(.012f));
        int n=away();
        CHECK(n>=least && n<=least+1 && n*dt>.12f);
        // Held for five seconds, with a finger that comes up by less than half the travel.
        CHECK(!step(-.012f) && step(.012f));
        for(n=0;n<5*hz;++n) CHECK(step(n%7<3?.003f:.012f) && a.pulse==A::None);
        // Up past the half: it ends after the shortest press. Down to the bottom again, without a new approach: it goes on.
        for(n=0;step(-.003f);) CHECK(++n<100);
        CHECK(n>=least && n<=least+1 && !step(.003f) && step(.012f));
        away();
        // A finger of the other hand on a purge rocker ends it at once. So does whatever puts the desk to rest.
        CHECK(!step(-.012f) && step(.012f));
        const Vec rocker=A::buttons[A::LeftArm];
        auto other=touch(1-side,rocker,0);
        other.basis.position=plus(other.basis.position,minus(plus(rocker,scale(A::push[A::LeftArm],-.012f)),Ignition::fingertip(other,1-side)));
        poses[1-side]=other;
        CHECK(!step(.012f) && a.purging());
        poses[1-side]={};
        CHECK(!step(-.060f) && !step(-.012f) && step(.012f));
        a.update(poses,dt,false);
        CHECK(!a.access() && !step(.012f));
        // The hand is out of sight: no longer than the shortest press.
        CHECK(!step(-.060f) && !step(-.012f) && step(.012f));
        poses[side].visible=false;
        a.update(poses,dt);
        CHECK(!a.access());
    }
    std::puts("PASS ACCESS: held as long as the finger, 0.15 s at least, off with a purge, a pause and a lost hand");
}
void bus(){
    HandInput hands[2]{};
    hands[1].tracked=hands[1].oriented=true;
    for(unsigned vr:{30u,60u,90u,120u}) for(unsigned game:{30u,60u,90u,120u}){
        SwitchPulse port;
        XINPUT_GAMEPAD p{};
        p.bRightTrigger=217;
        p.wButtons=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_A;
        p.sThumbLX=-10200;p.sThumbRY=2340;
        port.publish(&p,0,true,{1,true});
        unsigned frame=1,poll=(1000+game-1)/game;
        while(frame*1000/vr<=poll){
            p.sThumbLX+=10;
            port.checkHand(hands,{},{});
            port.publish(&p,frame++*1000/vr,true,{-1,true});
        }
        XINPUT_STATE read{};
        CHECK(port.read(read,poll,true));
        auto expected=p;
        expected.wButtons|=XINPUT_GAMEPAD_DPAD_DOWN;
        CHECK(!std::memcmp(&read.Gamepad,&expected,sizeof(p)));
        unsigned now=frame*1000/vr;
        port.publish(&p,now,true,{-1,true});
        XINPUT_STATE up{};
        CHECK(port.read(up,now,true) && up.dwPacketNumber!=read.dwPacketNumber);
        CHECK(!std::memcmp(&up.Gamepad,&p,sizeof(p)));
    }
    for(unsigned reason=0;reason<6;++reason){
        SwitchPulse port;
        XINPUT_GAMEPAD p{};
        port.publish(&p,0,true,{1,true});
        XINPUT_STATE st{};
        if(reason==0)port.publish(nullptr,1,true);
        if(reason==1)port.publish(&p,1,false);
        if(reason==2){auto lost=HandInput{};HandInput pair[2]{hands[1],lost};port.checkHand(pair,{},{});}
        if(reason==3){
            st.Gamepad.wButtons=XINPUT_GAMEPAD_DPAD_LEFT;
            CHECK(!port.read(st,1,true) && st.Gamepad.wButtons==XINPUT_GAMEPAD_DPAD_LEFT);
        }
        if(reason>=4){
            p=switchPad({},AuxSwitches::RightArm,reason==5);
            port.publish(&p,1,true,{-1,true});
        }
        st={};
        if(port.read(st,2,true)) CHECK(!std::memcmp(&p,&st.Gamepad,sizeof(p)));
        else CHECK(reason<2);
    }
    std::puts("PASS live movement and held weapons preserved at 16 XR/game rate pairs, physical priority");
}
#endif
}
int main(int argc,char** argv){
    if(argc>1) asset(argv[1]);
    timing();delivery();
#ifdef AC6VR_SCAN_CONNECTED
    everySize([]{gestures();between();accessKey();bus();interlocks();stickReturn();});
#endif
}
