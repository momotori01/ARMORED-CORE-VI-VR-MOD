// Standalone CPU regression. No session, device or hook.
#include "controls_contacts.hpp"
#include "pad_delivery.hpp"
#include "steam_priority.hpp"
#include "locomotion_actor.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

namespace {
using namespace ac6;
using A=AuxSwitches;
namespace at=armtrace;
namespace lm=locomotion;
namespace ai=actor_identity;
#define EXPECT(x) do{if(!(x)){std::fprintf(stderr,"transitions:%d: %s\n",__LINE__,#x);std::exit(1);}}while(false)
constexpr WORD shoulders=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
constexpr WORD clicks=XINPUT_GAMEPAD_LEFT_THUMB|XINPUT_GAMEPAD_RIGHT_THUMB;
constexpr WORD jump=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_X;
constexpr WORD down=XINPUT_GAMEPAD_DPAD_DOWN;
constexpr WORD selectLeft=XINPUT_GAMEPAD_DPAD_LEFT;
const XINPUT_GAMEPAD idle{};
const XINPUT_GAMEPAD held{WORD(shoulders|clicks|jump|selectLeft),255,255};

#include "grip_clock_cases.hpp"
#include "pad_delivery_cases.hpp"
void steamControls(){
    namespace s=menu::steam;
    const WORD actions=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_B|XINPUT_GAMEPAD_X|clicks;
    const XINPUT_GAMEPAD vr{actions,0,0,-21000,14000,15000,27000};
    const auto same=[](XINPUT_GAMEPAD a,XINPUT_GAMEPAD b){return !std::memcmp(&a,&b,sizeof(a));};
    for(unsigned mask:{0u,1u,2u,3u}) for(int channel=0;channel<20;++channel){
        SteamPriority owner;
        SwitchPulse port;
        PadDelivery delivery;
        s::Sample sample{};
        for(auto& a:sample.sticks) a={6,0,0,1};
        for(auto& b:sample.buttons) b={0,1};
        auto centre=sample;
        XINPUT_STATE result{};
        auto send=[&](unsigned time,XINPUT_GAMEPAD pad,s::Status status,bool active){
            auto untouched=sample;
            bool busy=owner.active(status,sample);
            EXPECT(busy==active && !std::memcmp(&untouched,&sample,sizeof(sample)));
            EXPECT(delivery.publish(port,&pad,{0,active},mask,time,true,true,busy));
            result={};
            delivery.read(port,result,time+1,true,true);
        };
        EXPECT(!delivery.read(port,result,1,true,true));
        send(2,vr,s::Ok,false);EXPECT(same(result.Gamepad,vr));
        if(channel<14) sample.buttons[channel].state=1;
        else if(channel<18){
            auto& axis=sample.sticks[(channel-14)/2];
            (channel%2?axis.y:axis.x)=channel%2?-1.f:1.f;
        }
        if(channel<19){
            send(5,vr,channel==18?s::Ambiguous:s::Ok,true);
            EXPECT(same(result.Gamepad,idle));
            XINPUT_STATE physical{5,{XINPUT_GAMEPAD_B,0,0,0,-30000}};
            auto original=physical;
            delivery.read(port,physical,7,true,true);
            EXPECT(same(physical.Gamepad,original.Gamepad));
            if(channel<18){
                sample={};
                send(9,vr,s::Partial,true);
                EXPECT(same(result.Gamepad,idle));
                send(11,vr,s::OtherSet,true);
                EXPECT(same(result.Gamepad,idle));
            }
        }else{
            // A button of a gamepad while the hands hold theirs: they have the game (pad_turn.hpp).
            result={10,{XINPUT_GAMEPAD_BACK}};
            delivery.read(port,result,6,true,true);
            EXPECT(same(result.Gamepad,vr));
        }
        sample=centre;
        auto axes=vr;
        if(channel<19) axes.wButtons=0;
        send(15,vr,s::Ok,false);EXPECT(same(result.Gamepad,axes));
        auto left=vr;left.sThumbLX=left.sThumbLY=0;left.wButtons=0;
        send(17,left,s::Ok,false);EXPECT(same(result.Gamepad,left));
        send(19,vr,s::Ok,false);
        EXPECT(same(result.Gamepad,vr));
        send(21,idle,s::Ok,false);send(23,vr,s::Ok,false);
        EXPECT(same(result.Gamepad,vr));
    }
    for(int k=A::Scan;k<A::Count;++k){
        SwitchPulse port;
        auto cmd=switchPad({},A::Slot(k),false);
        port.publish(&cmd,0,true);
        port.publish(&cmd,10,true,{1,true},0,true);
        XINPUT_STATE st{};
        EXPECT(!port.read(st,11,true,false) && same(st.Gamepad,idle));
        port.publish(&idle,13,true);
        EXPECT(port.read(st,14,true) && same(st.Gamepad,idle));
    }
    {
        // A purge obscures the last ordinary VR buttons on the very pair
        // Steam takes priority. Do not re-fire them once Steam is idle.
        SwitchPulse port;
        XINPUT_GAMEPAD prior{actions,200,255};
        auto purge=switchPad({},A::RightArm,false);
        port.publish(&prior,0,true);
        XINPUT_STATE st{};
        EXPECT(port.read(st,1,true) && same(st.Gamepad,prior));
        port.publish(&purge,10,true,{},0,true);
        st={};EXPECT(!port.read(st,11,true) && same(st.Gamepad,idle));
        port.publish(&prior,20,true);
        EXPECT(port.read(st,21,true) && same(st.Gamepad,idle));
        port.publish(&idle,30,true);port.publish(&prior,40,true);
        st={};EXPECT(port.read(st,41,true) && same(st.Gamepad,prior));
    }
    std::puts("PASS 80 Steam/XInput priority sequences, both axes, boost/jump, missing samples, isolated scan and purge");
}
void physical(){
    // An unreleased arm plus a new shoulder-purge request must never
    // degrade to a plain shoulder attack on this or the following poll.
    for(int k=A::LeftArm;k<A::Count;++k){
        at::WeaponGate gate;
        auto prior=switchPad({},A::Slot(k),false);
        prior.wButtons&=~selectLeft;
        auto active=prior;
        EXPECT(gate.filter(1,active));
        active=prior;EXPECT(gate.filter(0,active));
        auto chord=held;
        EXPECT(gate.filter(0,chord));
        EXPECT(chord.wButtons==(clicks|jump) && !chord.bLeftTrigger && !chord.bRightTrigger);
        chord=held;chord.wButtons&=~selectLeft;
        EXPECT(gate.filter(0,chord));
        EXPECT(chord.wButtons==(clicks|jump) && !chord.bLeftTrigger && !chord.bRightTrigger);
        chord={};EXPECT(!gate.filter(0,chord));
        chord=held;EXPECT(!gate.filter(0,chord));
    }
    for(unsigned mask:{1u,2u,3u}) for(int gap=0;gap<4;++gap){
        SwitchPulse port;
        port.publish(&idle,1,true,{},mask);
        XINPUT_STATE st{};
        if(gap==1) EXPECT(port.read(st,2,true));
        if(gap==2) EXPECT(port.read(st,2,true,false));
        if(gap==3){
            EXPECT(!port.read(st,101,true));
            st.Gamepad=held;
            EXPECT(port.read(st,102,true));
            EXPECT(st.Gamepad.wButtons==(clicks|jump) && !st.Gamepad.bLeftTrigger && !st.Gamepad.bRightTrigger);
        }
        port.publish(&idle,110,true);
        st={};EXPECT(port.read(st,111,true,false)); // disconnected is not released
        st.Gamepad=held;
        EXPECT(port.read(st,112,true));
        EXPECT(st.Gamepad.wButtons==(clicks|jump) && !st.Gamepad.bLeftTrigger && !st.Gamepad.bRightTrigger);
        st={}; EXPECT(port.read(st,113,true));
        st.Gamepad=held;
        EXPECT(!port.read(st,114,true) && !std::memcmp(&st.Gamepad,&held,sizeof(held)));
        port.publish(&held,120,true,{},mask);
        st={}; EXPECT(port.read(st,121,true));
        EXPECT(st.Gamepad.wButtons==(clicks|jump) && !st.Gamepad.bLeftTrigger && !st.Gamepad.bRightTrigger);
        for(int k=A::LeftArm;k<A::Count;++k){
            auto event=switchPad({},A::Slot(k),false);
            port.publish(&idle,130+k*10,true,{},mask);
            port.publish(&event,131+k*10,true);
            st={}; EXPECT(port.read(st,132+k*10,true));
            EXPECT(!std::memcmp(&st.Gamepad,&event,sizeof(event)));
        }
    }
    std::puts("PASS physical priority, no poll, disconnect, timeout, explicit VR release and purge");
}
void menus(){
    // The game's menu opens and closes while ARM TRACE stays on. Not all at once: with a weapon
    // button the D-pad's left is a purge.
    const auto same=[](XINPUT_GAMEPAD a,XINPUT_GAMEPAD b){return !std::memcmp(&a,&b,sizeof(a));};
    for(const auto& turn:{XINPUT_GAMEPAD{shoulders,255,255},XINPUT_GAMEPAD{selectLeft}})
    for(unsigned trace:{0u,1u,2u,3u}) for(bool stopped:{false,true}) for(bool vr:{false,true}){
        SwitchPulse port;
        PadDelivery delivery;
        ULONGLONG now=1;
        XINPUT_STATE st{};
        // One frame: the add-on publishes, the game polls. `vr`: the buttons come from the controllers.
        auto frame=[&](bool menu,XINPUT_GAMEPAD pad){
            now+=10;
            EXPECT(delivery.publish(port,vr?&pad:&idle,{},at::padTrace(trace,menu,stopped),now,true,true,false,stopped));
            st={};
            if(!vr) st.Gamepad=pad;
            delivery.read(port,st,now+1,true,true);
            return st.Gamepad;
        };
        delivery.read(port,st,now,true,true);
        // In flight the traced arm leaves nothing of it. Left alone on the player's own pad is no weapon.
        const auto& flight=trace && (vr || turn.wButtons!=selectLeft)?idle:turn;
        frame(false,idle);
        EXPECT(same(frame(false,turn),flight));
        const auto carried=frame(true,turn);          // held since before the menu
        if(!vr) EXPECT(same(carried,flight));
        frame(true,idle);
        const auto turned=frame(true,turn);
        EXPECT(same(turned,stopped?turn:flight));
        EXPECT(same(frame(false,turn),flight));       // still held as the menu closes
        frame(false,idle);
        EXPECT(same(frame(false,turn),flight));
    }
    std::puts("PASS the game's menu gets the whole pad during ARM TRACE, the weapons stay still around it");
}
void gestures(){
    for(int k=A::LeftArm;k<A::Count;++k) for(int hand:{0,1}) for(bool thumb:{false,true}){
        control_tests::SeatInput seat;
        auto frame=[&](float z,bool allow){
            seat.rocker(hand,A::Slot(k),z,thumb);
            seat.poses[hand].update(seat.raw[hand],seat.pair.panel);
            seat.aux.update(seat.poses,.01f,true,allow);
            return seat.aux.pulse;
        };
        for(float z:{-.060f,-.012f,.002f}) EXPECT(frame(z,true)==A::None);
        for(int n=0;n<74;++n) EXPECT(frame(.002f,true)==A::None);
        EXPECT(seat.aux.progress==0);
        for(int n=0;n<110;++n) EXPECT(frame(.012f,false)==A::None && !seat.aux.purging());
        for(int n=0;n<110;++n) EXPECT(frame(.012f,true)==A::None);
        for(float z:{-.060f,-.012f}) EXPECT(frame(z,true)==A::None);
        EXPECT(frame(.012f,true)==k && seat.aux.progress==1);
        for(int n=0;n<75;++n) EXPECT(frame(.012f,true)==A::None);
    }
    for(Vec key:{ScanPanel::lower,ScanPanel::upper}){
        control_tests::SeatInput s;
        for(float z:{-.060f,-.012f,.012f}){
            s.target(0,plus(key,scale(ScanPanel::push,z)));
            s.poses[0].update(s.raw[0],s.pair.panel);
            s.aux.update(s.poses,.01f,true,false);
        }
        const bool below=key.y==ScanPanel::lower.y;
        EXPECT((below?s.aux.tagHand:s.aux.detachHand)==0 && (below?s.aux.detachHand:s.aux.tagHand)<0 && s.aux.pulse==A::None && !s.aux.access());
    }
    std::puts("PASS 16 purge transitions, interrupted before threshold, first full sample only, LEVER DETACH and ALLY TAG live");
}
void freeControls(){
    HandInput hand{};hand.tracked=hand.oriented=true;
    for(int side=0;side<2;++side)for(bool lever:{false,true})for(unsigned mask:{1u,2u,3u}){
        at::HandGate gate;
        Buttons heldInput{{0,-1},1,true,true,false},b=heldInput;
        gate.filter(b,hand,lever,false);
        b=heldInput;gate.filter(b,hand,false,true);
        EXPECT(!b.stick.y && !b.trigger && !b.secondary && b.primary==lever);
        for(int fault=0;fault<3;++fault){
            b={};gate.filter(b,hand,false,true);
            b=heldInput;gate.filter(b,hand,false,true);
            Buttons inputs[2]{};inputs[side]=b;
            const auto p=at::pad(mask,{},inputs);
            EXPECT((side?p.sThumbRY:p.sThumbLY)==-32767 &&
                   p.wButtons==(side?XINPUT_GAMEPAD_A:XINPUT_GAMEPAD_X) &&
                   !p.bLeftTrigger && !p.bRightTrigger);
            auto h=hand;b=heldInput;
            if(fault==0) h.tracked=false;
            if(fault==1){b={};b.primaryValid=b.stickValid=false;}
            gate.filter(b,h,false,true,fault==2);
            EXPECT(!b.stick.y && !b.primary);
            b=heldInput;gate.filter(b,hand,false,true);
            EXPECT(!b.stick.y && !b.primary);
        }
        b=heldInput;gate.filter(b,hand,true,false);
        EXPECT(!b.stick.y && !b.secondary && !b.trigger && !b.primary);
        b={};gate.filter(b,hand,true,false);
        b=heldInput;gate.filter(b,hand,true,false);
        EXPECT(b.stick.y==-1 && b.secondary && b.trigger && b.primary);
    }
    for(unsigned mask:{0u,1u,2u,3u}){
        SwitchPulse port;
        XINPUT_GAMEPAD vr{jump};
        port.publish(&vr,1,true,{},mask);
        XINPUT_STATE s{};
        EXPECT(port.read(s,2,true) && s.Gamepad.wButtons==jump);
        s={};s.Gamepad.wButtons=XINPUT_GAMEPAD_B;       // a gamepad cannot interrupt a held boost
        EXPECT(port.read(s,3,true) && s.Gamepad.wButtons==jump);
        port.publish(&vr,4,true,{},mask);
        s={};EXPECT(port.read(s,5,true) && s.Gamepad.wButtons==jump);
        port.publish(&idle,6,true,{},mask);
        s={};EXPECT(port.read(s,7,true) && !s.Gamepad.wButtons);
        port.publish(&vr,8,true,{},mask);
        s={};EXPECT(port.read(s,9,true) && s.Gamepad.wButtons==jump);
    }
    std::puts("PASS hands-free stick mapping, 36 contact/interrupt cases and 4 held boosts beside a gamepad");
}
void guard(){
    HandInput tracked{};tracked.tracked=tracked.oriented=true;
    {
        at::HandGate filter;
        Buttons raw{{0,1},1,false,true,true};     // both weapons and the press of the stick
        for(bool interrupted:{true,false}){
            auto b=raw;filter.filter(b,tracked,true,false,interrupted);
            EXPECT(!b.trigger && !b.secondary && !b.click && !b.stick.y);
        }
        Buttons b{};filter.filter(b,tracked,true,false);
        b=raw;filter.filter(b,tracked,true,false);
        // A thumb that presses the stick in leans on it: nothing by that, until it has come back.
        EXPECT(b.trigger && b.secondary && b.click && !b.stick.y);
        b=raw;b.click=false;filter.filter(b,tracked,true,false);
        EXPECT(b.trigger && b.secondary && !b.click && !b.stick.y);
        b={};filter.filter(b,tracked,true,false);
        b=raw;b.click=false;filter.filter(b,tracked,true,false);
        EXPECT(b.trigger && b.secondary && b.stick.y);
    }
    for(int bad=0;bad<4;++bad){
        at::HandGate filter;
        Buttons pressed{{-1.f,0},1,true,true,true},b=pressed;
        filter.filter(b,tracked,false,true);
        EXPECT(!b.secondary && !b.trigger && b.primary && b.stick.x==-1);
        b=pressed;
        filter.filter(b,tracked,false,false);
        EXPECT(!b.trigger && !b.primary && !b.click && !b.stick.x);
        auto h=tracked;
        b={};
        if(bad==0) h.tracked=false;
        if(bad==1) h.rotation.w=NAN;
        if(bad==2) h.pressure=NAN;
        if(bad==3){b.trigger=1;b.secondaryValid=b.clickValid=b.stickValid=false;}
        filter.filter(b,h,true,false);
        b=pressed;filter.filter(b,tracked,true,false);
        EXPECT(!b.trigger && !b.secondary && !b.click && !b.stick.x);
        b={};filter.filter(b,tracked,true,false);
        b=pressed;filter.filter(b,tracked,true,false);
        EXPECT(b.trigger==1 && b.secondary && b.click && !b.stick.x);
        b={};filter.filter(b,tracked,true,false);
        b=pressed;b.click=false;filter.filter(b,tracked,true,false);
        EXPECT(b.trigger==1 && b.secondary && b.stick.x==-1);
    }
    for(int interrupt=0;interrupt<4;++interrupt){
        SwitchPulse port;
        XINPUT_GAMEPAD vr{WORD(clicks|shoulders),255,255};
        port.publish(&vr,1,true);
        XINPUT_STATE st{};
        EXPECT(port.read(st,2,true) && (st.Gamepad.wButtons&clicks)==clicks);
        if(interrupt<2){
            auto edge=switchPad({},A::RightArm,interrupt==0);
            port.publish(&edge,3,true);
            st={};EXPECT(port.read(st,4,true) && !(st.Gamepad.wButtons&clicks));
        }else if(interrupt==2){
            // Steam's own controls have the game for a moment.
            port.publish(&vr,3,true,{},0,true);
            st={0,{XINPUT_GAMEPAD_A}};
            EXPECT(!port.read(st,4,true) && st.Gamepad.wButtons==XINPUT_GAMEPAD_A);
        }else {st={};EXPECT(!port.read(st,101,true));}
        port.publish(&vr,102,true);
        st={};EXPECT(port.read(st,103,true) && !st.Gamepad.wButtons && !st.Gamepad.bRightTrigger && !st.Gamepad.bLeftTrigger);
        port.publish(&idle,104,true);port.publish(&vr,105,true);
        st={};EXPECT(port.read(st,106,true) && st.Gamepad.wButtons==vr.wButtons);
    }
    std::puts("PASS lost grip/action/pose, stale stick deflection, no synthetic L3/R3 or weapon re-press");
}
void movement(const char* file){
    std::ifstream input;
    std::string line;
    if(file){input.open(file);EXPECT(std::getline(input,line));}
    int rows=0,edges=0,last=0;
    SwitchPulse overlay;
    while(true){
        float x=rows%2?1.f:-1.f,y=0,rx=0,ry=0;
        int r3=rows==4,a=rows==6;
        if(file){
            if(!std::getline(input,line)) break;
            int frame,ms;
            std::istringstream row(line);
            EXPECT(row>>frame>>ms>>x>>y>>rx>>ry>>r3>>a);
        }else if(rows==100) break;
        Buttons b[2]{};
        b[0].stick={x,y};b[1].stick={rx,ry};
        b[1].click=r3!=0;b[1].secondary=a!=0;
        auto out=at::pad(1,{},b);
        const bool scan=rows%50==0;
        overlay.publish(&out,rows*10,true,{scan?1:-1,true},1);
        XINPUT_STATE state{};
        EXPECT(overlay.read(state,rows*10+1,true));
        auto expected=out;if(scan)expected.wButtons|=down;
        EXPECT(!std::memcmp(&expected,&state.Gamepad,sizeof(expected)));
        int button=(state.Gamepad.wButtons&XINPUT_GAMEPAD_RIGHT_THUMB)!=0;
        EXPECT(button==r3);
        if(button && !last) ++edges;
        last=button;
        // Synthetic authoritative updates. No inferred owner, sight or lock from the file.
        const ai::Revision stamp{5,std::uint64_t(rows+1),XrTime(100+rows)};
        ai::Actor roster[]={{stamp,17,29,8070},{stamp,31,0,8070,17,ai::Relation::hostile}};
        ai::Snapshot snapshot{{stamp,29,17},roster,{}};
        const lm::Step key{5,stamp.update,17};
        const lm::Aim aim{key,.6f,.8f};
        auto move=padMovement(key,state.Gamepad,0);
        EXPECT(move);
        auto apply=[&](lm::Command& result){
            return lm::resolveActor(lm::resolve,stamp,snapshot,lm::Mode::walking,true,true,*move,aim,result);
        };
        lm::Command first{key};
        for(auto lock:{ai::State::unknown,ai::State::locked,ai::State::released}){
            snapshot.fcs={stamp,17,lock==ai::State::locked?31u:0u,lock};
            lm::Command motor{key};
            EXPECT(apply(motor)==lm::Result::applied);
            if(lock==ai::State::unknown) first=motor;
            EXPECT(first==motor && motor.front.x==aim.x && motor.front.z==aim.z);
            EXPECT(std::abs(motor.travel.x*aim.x+motor.travel.z*aim.z-move->forward)<.00001f);
            EXPECT(std::abs(motor.travel.x*aim.z-motor.travel.z*aim.x-move->right)<.00001f);
        }
        lm::Command motor{key};
        const auto before=motor;
        roster[1].controller=29;
        EXPECT(apply(motor)==lm::Result::unknownOwner && motor==before);
        roster[1].controller=0;move->stamp.update++;
        EXPECT(apply(motor)==lm::Result::stale && motor==before);
        ++rows;
    }
    if(file) EXPECT(rows==3376 && edges==3);
    std::printf("PASS %d samples / %d R3 edges / %d synthetic lock states, duplicate owner and stale update refused\n",rows,edges,rows*3);
}
}
int main(int argc,char** argv){
    steamControls();padDelivery();traceByHold();gripClock();physical();menus();gestures();guard();freeControls();movement(argc>1?argv[1]:nullptr);
}
