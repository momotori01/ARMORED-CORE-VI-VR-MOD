// CPU-only. Combined SCAN, ARM TRACE, session and pad delivery.
#include "switch_pulse.hpp"
#include "arm_trace_session.hpp"
#include "coop_messages.hpp"
#include <cstdio>
#include <cstdlib>
using namespace ac6;
namespace at=ac6::armtrace;
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"combined:%d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

static void session(){
    CoopLobby host(1,42);
    CoopGuest guest(2,42,1);
    constexpr CoopLobby::Member all[]={{1,true,true},{2,true,true}};
    CHECK(host.sync(42,1,1,true,{all,1}) && host.invited(2,true,true));
    CHECK(host.sync(42,1,1,true,all) && guest.sync(42,2,1,true,all));
    at::Rigs rigs{{
        {1,{-.45f,-1.f,-1.f,0},{.8f,.6f,.9f,1.5f},{}},
        {2,{-.85f,-.7f,-.6f,0},{.55f,1.f,.7f,1.f},{}}
    }};
    auto sample=[&](const auto& who,unsigned self,bool live=true){
        return at::Session::capture(who,self,100,27,live,rigs);
    };
    CHECK(!sample(host,1).current(100));
    CHECK(host.selectMission(3) && host.equipHost(10,2));
    CHECK(host.equipGuest(2,{42,2,host.session().revision(),1},20,2));
    auto plan=host.session().revision();
    CHECK(host.ready(2,{42,2,plan,1},true) && host.launch(plan,7));
    CHECK(!sample(guest,2).current(100));
    auto launch=coopwire::launch(host);
    CHECK(launch && coopwire::receiveLaunch(guest,1,7,plan,*launch));
    auto baseline=sample(host,1);
    CHECK(baseline.current(100) && !baseline.current(101) && sample(guest,2).current(100));
    CHECK(!sample(host,2).current(100) && !sample(guest,1).current(100));
    CHECK(!sample(host,1,false).current(100));
    CHECK(baseline.matches(sample(host,1)) && !baseline.matches(sample(guest,2)));
    ++rigs[1].binding;
    CHECK(!baseline.matches(sample(host,1)));
    rigs[0].binding=0;
    CHECK(!sample(host,1).current(100));
    rigs[0].binding=1;
    auto back=coopwire::garage(host);
    CHECK(back && coopwire::receiveGarage(guest,1,*back) && host.returnToGarage(7));
    CHECK(!sample(host,1).current(100) && !sample(guest,2).current(100));
}
static void simultaneous(int row,int side){
    AuxSwitches aux;
    ScanPanel scan;
    at::Panel panel;
    GlovePose hands[2]{};
    for(auto& g:hands){g.visible=true;g.index=.15f;}
    const int key=row?AuxSwitches::Auto:AuxSwitches::DeskAccess;
    const auto tip=panel.tip(side);
    for(auto a:std::array<XrVector2f,3>{{{-.06f,.05f},{-.012f,.003f},{.012f,-.009f}}}){
        hands[0].basis.position=hands[1].basis.position={};
        hands[0].basis.position=minus(plus(AuxSwitches::keyFace[key],scale(AuxSwitches::keyPush[key],a.x)),Ignition::fingertip(hands[0],0));
        hands[1].basis.position=minus(plus(tip,scale(VoicePanel::out,a.y)),Ignition::fingertip(hands[1],1));
        aux.update(hands,.01f);
        scan.update(.01f,true,hands,-1,aux.autoHand,aux.purging());
        panel.update(hands,.01f,true);
    }
    unsigned mask=panel.mask();
    CHECK(mask==(1u<<side) && scan.automatic==bool(row) && scan.request.live && scan.request.hand==(row?0:-1) && aux.access()==!row);
    panel.reset(true);
    CHECK(panel.mask()==mask && panel.red(side));
    panel.reset();
    CHECK(!panel.mask() && !panel.red(side));
    unsigned packed=unsigned(scan.pack(aux.packed())+float((4u|mask)<<21));
    CHECK((packed&7u)==1u && ((packed>>3)&255u)==(unsigned(key)|31u<<3) && ((packed>>11)&255u)==7u && ((packed>>19)&1u)==unsigned(row));
    CHECK((packed>>21)==(4u|mask));
    Buttons buttons[2]{};
    for(auto& b:buttons){b.stick={.5f,-1.f};b.trigger=1;b.primary=b.secondary=true;}
    auto live=at::pad(mask,{},buttons,AuxSwitches::RightShoulder);
    constexpr WORD ordinary=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_X;
    CHECK(live.wButtons==ordinary && !live.bLeftTrigger && !live.bRightTrigger);
    SwitchPulse pad;
    auto purge=switchPad({},AuxSwitches::LeftArm,false);
    pad.publish(&purge,1,true);
    XINPUT_GAMEPAD zero{};
    pad.publish(&zero,2,true,{},mask);
    XINPUT_STATE out{};
    CHECK(pad.read(out,3,true) && !out.Gamepad.wButtons && !out.Gamepad.bLeftTrigger);
    pad.publish(&live,5,true,scan.request,mask);
    out={};
    CHECK(pad.read(out,6,true) && out.Gamepad.wButtons==(ordinary|(row?XINPUT_GAMEPAD_DPAD_DOWN:0)));  // ACCESS does not scan
    CHECK(out.Gamepad.sThumbLX>0 && out.Gamepad.sThumbRX>0 && out.Gamepad.sThumbLY==-32767 && out.Gamepad.sThumbRY==-32767);
    pad.publish(&live,7,true,{-1,true},mask);
    out={};
    CHECK(pad.read(out,8,true) && out.Gamepad.wButtons==ordinary);
    // A gamepad takes over half a second after the hands were still, but cannot fire either shoulder or arm.
    XINPUT_STATE busy{};
    busy.Gamepad.bLeftTrigger=busy.Gamepad.bRightTrigger=255;
    busy.Gamepad.wButtons=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER|XINPUT_GAMEPAD_DPAD_LEFT|XINPUT_GAMEPAD_A;
    for(unsigned mode:{mask,0u}){
        pad.publish(&zero,510,true,{},mode);
        out=busy;
        CHECK(pad.read(out,511,true) && out.Gamepad.wButtons==XINPUT_GAMEPAD_A &&
              !out.Gamepad.bLeftTrigger && !out.Gamepad.bRightTrigger);
    }
    out={};CHECK(pad.read(out,512,true));
    out=busy;CHECK(!pad.read(out,513,true) && out.Gamepad.bLeftTrigger==255);
}
// CPU-only button edges at the panel output. No key, VR or game device.
static void scanScript(){
    for(int side:{0,1})for(unsigned mask:{0u,1u,2u,3u}){
        GlovePose g[2]{};
        g[side].visible=true;
        ScanPanel scan;
        SwitchPulse bus;
        Levers levers;
        Buttons controls[2]{};
        if(mask){
            controls[0].stick={.5f,-1.f};
            controls[1].stick={-.5f,-1.f};
            for(auto& b:controls){b.secondary=true;b.trigger=1;b.primary=true;}
        }
        for(int frame=0;frame<220;++frame){
            const bool manual=frame==0 || frame==170;
            const bool toggle=frame==10 || frame==160;
            scan.update(.01f,true,g,manual?side:-1,toggle?side:-1,false);
            const bool green=frame>=10 && frame<160;
            CHECK(scan.automatic==green && bool(unsigned(scan.pack(0))&ScanPanel::autoBit)==green);
            const auto pad=at::pad(mask,levers,controls);
            bus.publish(&pad,frame*10,true,scan.request,mask);
            XINPUT_STATE s{};
            CHECK(bus.read(s,frame*10+1,true));
            const bool edge=manual || frame==10 || frame==60 || frame==110;
            const auto& p=s.Gamepad;
            CHECK(p.wButtons==((mask?XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_A:0)|
                               (edge?XINPUT_GAMEPAD_DPAD_DOWN:0)));
            CHECK(!p.bLeftTrigger && !p.bRightTrigger &&
                  p.sThumbRY==(mask?-32767:0) && p.sThumbLY==p.sThumbRY);
        }
    }
    std::puts("PASS AC TEST CPU script: 8 SCAN/AUTO sequences, 500 ms, off on deadline, jump and free pitch");
}
int main(){
    session();
    scanScript();
    for(int row:{0,1}) for(int side:{0,1}) simultaneous(row,side);
    std::puts("PASS simultaneous scan/arm, packed display, VR movement + jump, physical weapon release, confirmed host/guest only");
}
