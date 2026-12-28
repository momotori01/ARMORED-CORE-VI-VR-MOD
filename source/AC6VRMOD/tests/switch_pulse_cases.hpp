#pragma once
#include "../src/switch_pulse.hpp"
#include <cstdio>

#define PULSE_CHECK(expr) do { if(!(expr)){ \
    std::fprintf(stderr,"%s:%d %s\n",__FILE__,__LINE__,#expr); return false; \
} } while(false)

inline bool switchPulseCases(){
    using namespace ac6;
    using A=AuxSwitches;
    const XINPUT_GAMEPAD idle{},pause=switchPad({},A::None,true);
    const auto purge=switchPad({},A::RightArm,false);
    const auto scan=switchPad({},A::Scan,false);
    auto exact=[](const XINPUT_STATE& state,const XINPUT_GAMEPAD& expected){
        auto& p=state.Gamepad;
        return p.wButtons==expected.wButtons && p.bLeftTrigger==expected.bLeftTrigger &&
               p.bRightTrigger==expected.bRightTrigger && p.sThumbLX==expected.sThumbLX &&
               p.sThumbLY==expected.sThumbLY && p.sThumbRX==expected.sThumbRX &&
               p.sThumbRY==expected.sThumbRY;
    };

    // The switch fires just after a poll. Run the publisher and game on
    // independent clocks, including 120 Hz publication vs 30 Hz game reads.
    for(int k=A::None;k<A::Count;++k){
        auto command=switchPad({},A::Slot(k),k==A::None);
        for(unsigned vr:{30u,60u,90u,120u}) for(unsigned game:{30u,60u,90u,120u}){
            SwitchPulse bus;
            bus.publish(&command,0,true);
            unsigned first=(1000+game-1)/game;
            unsigned frame=1;
            while(frame*1000/vr<=first) bus.publish(&idle,frame++*1000/vr,true);
            XINPUT_STATE received{};
            PULSE_CHECK(bus.read(received,first,true) && exact(received,command));
            unsigned release=frame*1000/vr;
            bus.publish(&idle,release,true);
            XINPUT_STATE up{};
            PULSE_CHECK(bus.read(up,release,true) && exact(up,idle));
            PULSE_CHECK(up.dwPacketNumber!=received.dwPacketNumber);
            for(unsigned i=1;i<=4;++i){
                unsigned now=release+i*1000/game;
                bus.publish(&idle,now,true);
                XINPUT_STATE later{};
                PULSE_CHECK(bus.read(later,now,true) && exact(later,idle));
                PULSE_CHECK(later.dwPacketNumber==up.dwPacketNumber);
            }
        }
        // A blind hold must expire even if the renderer keeps publishing zeros.
        SwitchPulse timeout;
        timeout.publish(&command,0,true);
        for(unsigned i=8;i<50;i+=8) timeout.publish(&idle,i,true);
        XINPUT_STATE sample{};
        PULSE_CHECK(timeout.read(sample,50,true) && exact(sample,idle));
        PULSE_CHECK(!timeout.read(sample,148,true)); // last publication at 48 ms

        // Multiple game polls before the next render must see the bridged
        // command once, followed by the neutral frame already submitted.
        SwitchPulse delayed;
        delayed.publish(&command,0,true);
        delayed.publish(&idle,8,true);
        XINPUT_STATE firstRead{},secondRead{};
        PULSE_CHECK(delayed.read(firstRead,12,true) && exact(firstRead,command));
        PULSE_CHECK(delayed.read(secondRead,13,true) && exact(secondRead,idle));
        PULSE_CHECK(firstRead.dwPacketNumber!=secondRead.dwPacketNumber);

        for(int reason=0;reason<4;++reason){
            SwitchPulse bus;
            bus.publish(&command,100,true);
            bus.publish(&idle,109,true);
            XINPUT_STATE untouched{};
            untouched.dwPacketNumber=71;
            if(reason==0) bus.publish(nullptr,110,true);
            if(reason==1) bus.publish(&idle,110,false);
            if(reason==2) PULSE_CHECK(!bus.read(untouched,110,false));
            if(reason==3) bus.cancel();
            PULSE_CHECK(!bus.read(untouched,112,true) && untouched.dwPacketNumber==71);
            bus.publish(&idle,118,true);
            PULSE_CHECK(bus.read(untouched,119,true) && exact(untouched,idle));
        }
        // A switch of the cabin goes through whatever a gamepad does, by itself and once.
        // Then the gamepad has the game again as it was.
        for(int conflict=0;conflict<5;++conflict){
            SwitchPulse bus;
            bus.publish(&command,0,true);
            XINPUT_STATE physical{};
            physical.dwPacketNumber=13;
            if(conflict==0) physical.Gamepad.wButtons=XINPUT_GAMEPAD_DPAD_LEFT;
            if(conflict==1) physical.Gamepad.wButtons=XINPUT_GAMEPAD_LEFT_SHOULDER;
            if(conflict==2) physical.Gamepad.bRightTrigger=31;
            if(conflict==3) physical.Gamepad.sThumbLX=-7801;
            if(conflict==4) physical.Gamepad.sThumbRY=7801;
            const auto original=physical;
            PULSE_CHECK(bus.read(physical,1,true) && exact(physical,command));
            bus.publish(&idle,8,true);
            for(unsigned now:{9u,10u,90u}){
                physical=original;
                bus.read(physical,now,true);
                PULSE_CHECK(exact(physical,original.Gamepad));
            }
            XINPUT_STATE neutral{};
            PULSE_CHECK(bus.read(neutral,91,true) && exact(neutral,idle));
        }
        SwitchPulse drift;
        drift.publish(&command,0,true);
        XINPUT_STATE noisy{};
        noisy.Gamepad.bLeftTrigger=noisy.Gamepad.bRightTrigger=30;
        noisy.Gamepad.sThumbRX=-70;
        PULSE_CHECK(drift.read(noisy,1,true) && exact(noisy,command));
    }

    XINPUT_GAMEPAD fire{},move{},select{},jump{};
    fire.bLeftTrigger=255;
    move.sThumbLY=18000;
    select.wButtons=XINPUT_GAMEPAD_DPAD_LEFT;
    jump.wButtons=XINPUT_GAMEPAD_A;
    for(auto next:{fire,move,select,jump,pause,scan,switchPad({},A::LeftShoulder,false)}){
        SwitchPulse bus;
        bus.publish(&purge,0,true);
        bus.publish(&idle,8,true);
        bus.publish(&next,16,true);
        XINPUT_STATE state{};
        PULSE_CHECK(bus.read(state,20,true) && exact(state,next));
        bus.publish(&idle,24,true);
        state={};
        PULSE_CHECK(bus.read(state,25,true) && exact(state,idle));
    }
    for(auto ordinary:{fire,move,select,jump}){
        SwitchPulse bus;
        bus.publish(&ordinary,0,true);
        bus.publish(&idle,8,true);
        XINPUT_STATE up{};
        PULSE_CHECK(bus.read(up,9,true) && exact(up,idle));
        bus.publish(&ordinary,16,true);
        XINPUT_STATE physical{};
        physical.Gamepad=select;
        PULSE_CHECK(bus.read(physical,17,true) && exact(physical,ordinary));
        XINPUT_STATE after{};
        PULSE_CHECK(bus.read(after,18,true) && exact(after,ordinary));
    }
    // Steam's own controls take the game at once (steamBusy). That must not turn a sustained VR weapon
    // into a new press after the player lets go. Test each weapon independently.
    constexpr WORD lb=XINPUT_GAMEPAD_LEFT_SHOULDER,rb=XINPUT_GAMEPAD_RIGHT_SHOULDER;
    for(XINPUT_GAMEPAD weapon:{XINPUT_GAMEPAD{lb},XINPUT_GAMEPAD{rb},
                               XINPUT_GAMEPAD{0,255,0},XINPUT_GAMEPAD{0,0,255}}){
        SwitchPulse bus;
        bus.publish(&weapon,0,true);
        XINPUT_STATE first{};
        PULSE_CHECK(bus.read(first,1,true) && exact(first,weapon));
        for(unsigned now:{10u,20u}){
            bus.publish(&weapon,now,true,{},0,true);
            XINPUT_STATE physical{173,{XINPUT_GAMEPAD_A,0,211}};
            auto raw=physical;
            PULSE_CHECK(!bus.read(physical,now+1,true));
            PULSE_CHECK(physical.dwPacketNumber==raw.dwPacketNumber && exact(physical,raw.Gamepad));
        }
        for(unsigned now:{30u,40u,170u}){
            bus.publish(&weapon,now,true);
            XINPUT_STATE neutral{};
            PULSE_CHECK(bus.read(neutral,now+1,true) && exact(neutral,idle));
        }
        bus.publish(&idle,180,true);
        bus.publish(&weapon,190,true);
        XINPUT_STATE again{};
        PULSE_CHECK(bus.read(again,191,true) && exact(again,weapon));
    }
    // Blocked weapons rearm separately. New controls and a deliberate
    // command must still reach the reader while others remain held.
    {
        SwitchPulse bus;
        XINPUT_GAMEPAD held{WORD(lb|rb),255,255};
        bus.publish(&held,0,true);
        bus.publish(&pause,10,true);
        bus.publish(&purge,20,true);
        bus.publish(&held,30,true);
        XINPUT_STATE received{};
        PULSE_CHECK(bus.read(received,31,true) && exact(received,purge));
        XINPUT_GAMEPAD partial{rb,30,31};
        bus.publish(&partial,40,true);
        XINPUT_STATE quiet{};
        PULSE_CHECK(bus.read(quiet,41,true) && exact(quiet,idle));
        held.wButtons|=XINPUT_GAMEPAD_A;
        bus.publish(&held,50,true);
        XINPUT_STATE next{};
        XINPUT_GAMEPAD expected{WORD(lb|XINPUT_GAMEPAD_A),255,0};
        PULSE_CHECK(bus.read(next,51,true) && exact(next,expected));
    }
    SwitchPulse choice;
    choice.publish(&select,0,true);
    XINPUT_STATE driftLeft{};
    driftLeft.Gamepad.bLeftTrigger=driftLeft.Gamepad.bRightTrigger=30;
    PULSE_CHECK(choice.read(driftLeft,1,true) && exact(driftLeft,select));
    // Invalid left+weapon states may never reach the pad, even for one poll.
    for(int i=0;i<4;++i){
        auto bad=purge;
        if(i==0) bad.bLeftTrigger=255;
        if(i==1) bad.bRightTrigger=1;
        if(i==2) bad.wButtons|=XINPUT_GAMEPAD_RIGHT_SHOULDER;
        if(i==3) bad.sThumbRX=10;
        SwitchPulse bus;
        bus.publish(&pause,0,true);
        bus.publish(&bad,5,true);
        XINPUT_STATE state{};
        PULSE_CHECK(!bus.read(state,6,true) && exact(state,idle));
    }
    for(auto command:{purge,pause}){
        SwitchPulse bus;
        for(unsigned t=0;t<=80;t+=10) bus.publish(&command,t,true);
        XINPUT_STATE state{};
        PULSE_CHECK(bus.read(state,81,true) && exact(state,idle));
        bus.publish(&idle,82,true);
        bus.publish(&command,90,true);
        PULSE_CHECK(bus.read(state,91,true) && exact(state,command));
    }
    SwitchPulse stick;
    HandInput missing[2]{};
    for(unsigned t=0;t<=80;t+=10){
        stick.publish(&scan,t,true);
        stick.checkHand(missing,{},{}); // A D-pad scan has no fingertip owner.
    }
    XINPUT_STATE down{};
    PULSE_CHECK(stick.read(down,81,true) && exact(down,scan));
    stick.publish(&idle,90,true);
    XINPUT_STATE up{};
    PULSE_CHECK(stick.read(up,91,true) && exact(up,idle));
    return true;
}

#undef PULSE_CHECK
