#pragma once
#include "../src/switch_pulse.hpp"
#include <cstdio>
#include <limits>

namespace control_tests {
using namespace ac6;
using A=AuxSwitches;
using I=Ignition;

#define CONTACT_CHECK(expr) do { if(!(expr)){ \
    std::fprintf(stderr,"%s:%d %s\n",__FILE__,__LINE__,#expr);return false; \
} } while(false)

// Use the same order as Cockpit::track, including the conversion from XR
// controller poses and the separate, magnetically corrected drawing poses.
struct SeatInput {
    Pair pair{};
    HandInput raw[2]{};
    GlovePose poses[2]{};
    Levers levers{};
    I ignition{};
    A aux{};
    SeatInput(){pair.panel={{0,0,0,1},{0,0,-2}};}
    void target(int side,Vec p,bool thumb=false){
        auto& h=raw[side];
        h={};
        h.oriented=h.tracked=h.force=true;
        h.trigger=thumb?.9f:0.f;
        h.pressure=.04f;
        if(thumb) h.rotation={0,0,1,0};
        GlovePose g;
        g.update(h,pair.panel);
        Vec tip=thumb?A::thumbtip(g,side):I::fingertip(g,side);
        Vec wrist=minus(p,minus(tip,g.basis.position));
        h.position=Camera{}.fromXR(minus(wrist,eyePoint));
    }
    void key(int side,int k,float depth){
        target(side,plus(I::buttons[k],scale(I::push[k],depth)));
    }
    void rocker(int side,A::Slot k,float depth,bool thumb=false){
        target(side,plus(A::buttons[k],scale(A::push[k],depth)),thumb);
    }
    void frame(float dt=.01f){
        if(ignition.reveal<1) levers.clear();
        else levers.update(raw,pair);
        for(int i=0;i<2;++i){
            poses[i].update(raw[i],pair.panel);
            if(levers.side[i].latched) poses[i].onHandle(i,levers.side[i].axis,raw[i].click);
        }
        ignition.update(poses,dt);
        aux.update(poses,dt,ignition.reveal==1 && !ignition.pausePulse);
    }
    void press(int side,int k){
        for(float d:{-.060f,-.012f,.012f}){key(side,k,d);frame();}
    }
};

inline bool crossing(){
    // Both hands on one cap: one push, whichever hand is first, and the second adds nothing.
    for(int k=0;k<I::Count;++k) for(int side:{0,1}) for(bool together:{false,true}){
        SeatInput s;
        if(k==I::Starter) s.ignition.running();
        int pulses=0;
        const auto frame=[&]{s.frame();pulses+=s.ignition.pausePulse;};
        s.key(0,k,-.060f);s.key(1,k,-.060f);frame();
        s.key(side,k,-.012f);if(together) s.key(1-side,k,-.012f);
        frame();
        CONTACT_CHECK(s.ignition.hover[k] && !s.ignition.travel[k]);
        s.key(side,k,.012f);s.key(1-side,k,together?.012f:-.012f);frame();
        CONTACT_CHECK(s.ignition.travel[k]==1 && pulses==(k==I::Starter));
        s.key(1-side,k,.012f);frame();
        for(int j=0;j<20;++j) frame();
        CONTACT_CHECK(pulses==(k==I::Starter) && (k==I::Starter || s.ignition.travel[k]==1));
        // Both away, and one comes again.
        s.key(0,k,-.060f);s.key(1,k,-.060f);frame();
        for(float d:{-.012f,.012f}){s.key(1-side,k,d);frame();}
        CONTACT_CHECK(pulses==2*(k==I::Starter));
    }
    return true;
}

inline bool restart(){
    // Any order: steps without a common divisor visit all of the switches.
    for(int side:{0,1}) for(int first=0;first<I::switches;++first) for(int step:{1,3,5,7}){
        SeatInput s;
        for(int cycle=0;cycle<2;++cycle){
            s.ignition.reset();
            s.aux.reset();
            s.key(side,I::Starter,.012f);s.frame();
            CONTACT_CHECK(!s.ignition.powered && !s.ignition.pausePulse);
            // One hand may cross the centre to operate any preparation key.
            for(int i=0;i<I::switches;++i){
                s.press(1-side,(first+i*step)%I::switches);
                CONTACT_CHECK(!s.ignition.powered && s.ignition.ready()==(i==I::switches-1));
                if(i==I::switches-2){
                    // One short of all: the starter takes no stroke.
                    s.press(side,I::Starter);
                    CONTACT_CHECK(!s.ignition.powered && !s.ignition.travel[I::Starter] && s.ignition.starterLamp(.175)==0);
                }
            }
            s.press(side,I::Starter);
            CONTACT_CHECK(s.ignition.powered && !s.ignition.pausePulse);
            for(int i=0;i<66;++i){s.frame(.1f);CONTACT_CHECK(!s.ignition.pausePulse);}
            CONTACT_CHECK(s.ignition.reveal==1);
            s.press(side,I::Starter);
            CONTACT_CHECK(s.ignition.pausePulse);
            s.frame();
            CONTACT_CHECK(!s.ignition.pausePulse);
        }
    }
    return true;
}

inline bool duplicateSample(){
    for(float dt:{0.f,-.001f,.201f,std::numeric_limits<float>::quiet_NaN(),
                  std::numeric_limits<float>::infinity()}){
        SeatInput s;
        s.ignition.running();
        s.key(1,I::Starter,-.060f);s.frame();
        s.key(1,I::Starter,-.012f);s.frame();
        s.key(1,I::Starter,.012f);s.frame(dt);
        CONTACT_CHECK(!s.ignition.pausePulse);
        s.frame();
        CONTACT_CHECK(!s.ignition.pausePulse);
        s.press(1,I::Starter);
        CONTACT_CHECK(s.ignition.pausePulse);
    }
    return true;
}

inline bool consecutive(){
    // When all digits have withdrawn, a different, already clear digit may
    // approach on the next frame. No extra empty frame should be necessary.
    for(int side:{0,1}) for(bool thumb:{false,true}){
        SeatInput s;
        s.ignition.running();
        s.rocker(1-side,A::RightArm,-.060f,!thumb);
        for(float d:{-.060f,-.012f,.012f}){
            s.rocker(side,A::LeftArm,d,thumb);s.frame();
        }
        CONTACT_CHECK(s.aux.pulse==A::LeftArm);
        s.rocker(side,A::LeftArm,-.060f,thumb);s.frame();
        s.rocker(1-side,A::RightArm,-.012f,!thumb);s.frame();
        CONTACT_CHECK(s.aux.hover[A::RightArm] && s.aux.progress==0);
        s.rocker(1-side,A::RightArm,.012f,!thumb);s.frame();
        CONTACT_CHECK(s.aux.pulse==A::RightArm);
    }
    // A single free hand may move from index to thumb on the next key.
    for(int side:{0,1}){
        SeatInput s;
        s.ignition.running();
        for(float d:{-.060f,-.012f,.012f}){s.rocker(side,A::RightArm,d);s.frame();}
        CONTACT_CHECK(s.aux.pulse==A::RightArm);
        s.rocker(side,A::RightArm,-.060f);s.frame();
        s.rocker(side,A::LeftArm,-.012f,true);s.frame();
        CONTACT_CHECK(s.aux.hover[A::LeftArm] && !s.aux.progress);
        s.rocker(side,A::LeftArm,.012f,true);s.frame();
        CONTACT_CHECK(s.aux.pulse==A::LeftArm);
    }
    return true;
}

inline bool gripExit(){
    // The running starter is within reach of the right lever. Test a normal
    // release and a forced release on crossing over from the left lever.
    for(int side:{0,1}) for(bool toggle:{false,true}){
        SeatInput s;
        s.ignition.running();
        s.levers.toggle=toggle;
        s.key(side,I::Starter,-.060f);s.frame();
        auto& h=s.raw[side];
        h.position=Camera{}.fromXR(minus(grips[side],eyePoint));
        h.pressure=.10f;s.frame();
        CONTACT_CHECK(s.levers.side[side].latched);
        s.key(side,I::Starter,-.012f);
        h.pressure=toggle?0.f:.10f;s.frame();
        CONTACT_CHECK(s.levers.side[side].latched);     // the hand reaches over, the stick stays in it
        // Let go of only now, or already with the crossing over: then it goes on at once.
        if(side==0){CONTACT_CHECK(!s.ignition.hover[I::Starter]);s.key(side,I::Starter,.012f);}
        h.pressure=toggle?.10f:0.f;s.frame();
        CONTACT_CHECK(!s.levers.side[side].latched && !s.ignition.hover[I::Starter] && !s.ignition.pausePulse);
        s.key(side,I::Starter,.012f);s.frame();
        CONTACT_CHECK(!s.ignition.pausePulse && !s.ignition.travel[I::Starter]);
        s.press(side,I::Starter);
        CONTACT_CHECK(s.ignition.pausePulse);
    }
    for(int side:{0,1}) for(bool toggle:{false,true}) for(bool thumb:{false,true}){
        // The scan key beside the right stick uses the index only.
        if(side && thumb) continue;
        auto k=side?A::Scan:A::RightArm;
        SeatInput s;
        s.ignition.running();
        s.levers.toggle=toggle;
        s.rocker(side,k,-.060f,thumb);s.frame();
        auto& h=s.raw[side];
        h.position=Camera{}.fromXR(minus(grips[side],eyePoint));
        h.pressure=.10f;s.frame();
        CONTACT_CHECK(s.levers.side[side].latched);
        s.rocker(side,k,-.012f,thumb);
        h.pressure=toggle?0.f:.10f;s.frame();
        CONTACT_CHECK(s.levers.side[side].latched && !s.aux.packed());
        h.pressure=toggle?.10f:0.f;s.frame();
        CONTACT_CHECK(!s.levers.side[side].latched && !s.aux.packed());
        s.rocker(side,k,.012f,thumb);
        for(int i=0;i<9;++i){s.frame(.125f);CONTACT_CHECK(!s.aux.packed() && s.aux.pulse==A::None);}
        for(float d:{-.060f,-.012f,.012f}){s.rocker(side,k,d,thumb);s.frame();}
        CONTACT_CHECK(k==A::Scan?s.aux.detachHand==side && s.aux.pulse==A::None:s.aux.pulse==k);
    }
    return true;
}

inline bool pendingHandLoss(){
    for(int side:{0,1}) for(int key:{0,1,2,3}) for(int fault:{0,1,2}){
        SeatInput s;
        s.ignition.running();
        const bool pause=key==0;
        const auto slot=key==1?A::Scan:A::RightShoulder;
        s.key(1-side,I::Starter,-.060f);
        for(float z:{-.060f,-.012f,.012f}){
            if(pause) s.key(side,I::Starter,z);
            else if(key==1) s.target(side,plus(A::keyFace[A::DeskAccess],scale(DeskKeys::push,z)));
            else s.rocker(side,slot,z,key==3);
            s.frame();
        }
        CONTACT_CHECK(pause?s.ignition.pauseHand()==side:s.aux.pulseHand()==side);
        SwitchPulse bus;
        auto event=switchPad({},s.aux.pulse,s.ignition.pausePulse);
        bus.publish(&event,0,true);
        if(fault==0) s.raw[side].tracked=false;
        if(fault==1) s.raw[1-side].tracked=false;
        bus.checkHand(s.raw,s.aux,s.ignition);
        s.frame();
        XINPUT_GAMEPAD neutral{};
        bus.publish(&neutral,10,true);
        if(fault==2) s.raw[side].oriented=false;
        bus.checkHand(s.raw,s.aux,s.ignition);
        s.raw[side].tracked=s.raw[side].oriented=true;
        bus.checkHand(s.raw,s.aux,s.ignition);
        XINPUT_STATE state{};
        CONTACT_CHECK(bus.read(state,12,true));
        CONTACT_CHECK(state.Gamepad.wButtons==(fault==1?event.wButtons:0));
        state={};
        CONTACT_CHECK(bus.read(state,13,true) && !state.Gamepad.wButtons);
        XINPUT_GAMEPAD move{};
        move.sThumbLY=12345;
        move.wButtons=XINPUT_GAMEPAD_A;
        bus.publish(&move,14,true);
        s.raw[side]={};
        bus.checkHand(s.raw,s.aux,s.ignition);
        state={};
        CONTACT_CHECK(bus.read(state,15,true) && state.Gamepad.sThumbLY==12345 &&
                      state.Gamepad.wButtons==XINPUT_GAMEPAD_A);
    }
    return true;
}

inline bool interruptedWeapon(){
    for(int side:{0,1}) for(bool shoulder:{false,true}) for(bool pause:{false,true})
    for(bool late:{false,true}){
        SeatInput s;
        s.ignition.running();
        SwitchPulse bus;
        Buttons buttons[2]{};
        auto& h=s.raw[side];
        h.tracked=h.oriented=h.force=true;
        h.position=Camera{}.fromXR(minus(grips[side],eyePoint));
        ULONGLONG stamp=0;
        auto submit=[&](){
            s.frame();
            auto out=switchPad(typeA(s.levers,buttons),s.aux.pulse,s.ignition.pausePulse);
            bus.publish(&out,stamp+=10,true);
        };
        auto read=[&](XINPUT_GAMEPAD expected){
            XINPUT_STATE state{};
            const auto& p=state.Gamepad;
            return bus.read(state,stamp+1,true) && p.wButtons==expected.wButtons &&
                   p.bLeftTrigger==expected.bLeftTrigger && p.bRightTrigger==expected.bRightTrigger;
        };
        submit();
        h.pressure=.12f;
        buttons[side].secondary=shoulder;
        buttons[side].trigger=h.trigger=shoulder?0.f:1.f;
        submit();
        auto held=typeA(s.levers,buttons);
        CONTACT_CHECK(s.levers.side[side].latched && read(held));
        for(float z:{-.060f,-.012f,.012f}){
            if(pause) s.key(1-side,I::Starter,z);
            else s.rocker(1-side,A::LeftArm,z);
            submit();
        }
        CONTACT_CHECK(pause?s.ignition.pausePulse:s.aux.pulse==A::LeftArm);
        if(late) submit();
        CONTACT_CHECK(read(switchPad({},pause?A::None:A::LeftArm,pause)));
        for(int j=0;j<8;++j){submit();CONTACT_CHECK(read({}));}
        buttons[side]={};h.trigger=0;submit();CONTACT_CHECK(read({}));
        buttons[side].secondary=shoulder;
        buttons[side].trigger=h.trigger=shoulder?0.f:1.f;
        submit();CONTACT_CHECK(read(held));
    }
    return true;
}

inline bool pausePriority(){
    for(int side:{0,1}) for(bool thumb:{false,true}){
        SeatInput s;
        s.ignition.running();
        s.key(1-side,I::Starter,-.060f);
        for(float d:{-.060f,-.012f,.012f}){s.rocker(side,A::RightShoulder,d,thumb);s.frame();}
        CONTACT_CHECK(s.aux.pulse==A::RightShoulder);
        for(int j=0;j<4;++j){s.frame(.125f);CONTACT_CHECK(s.aux.pulse==A::None);}
        s.key(1-side,I::Starter,-.012f);s.frame(.125f);
        CONTACT_CHECK(s.aux.progress>.8f);
        s.key(1-side,I::Starter,.012f);s.frame(.125f);
        CONTACT_CHECK(s.ignition.pausePulse && !s.aux.packed() && s.aux.pulse==A::None);
        // A prior, unread command must be replaced, never merged into Start.
        SwitchPulse bus;
        auto pending=switchPad({},A::LeftArm,false);
        auto pause=switchPad({},s.aux.pulse,s.ignition.pausePulse);
        XINPUT_GAMEPAD neutral{};
        bus.publish(&pending,0,true);
        bus.publish(&pause,10,true);
        bus.publish(&neutral,20,true);
        XINPUT_STATE state{};
        CONTACT_CHECK(bus.read(state,21,true) && state.Gamepad.wButtons==XINPUT_GAMEPAD_START);
        CONTACT_CHECK(!state.Gamepad.bLeftTrigger && !state.Gamepad.bRightTrigger);
        state={};
        CONTACT_CHECK(bus.read(state,22,true) && !state.Gamepad.wButtons);
        CONTACT_CHECK(!state.Gamepad.bLeftTrigger && !state.Gamepad.bRightTrigger);
        for(int j=0;j<9;++j){
            s.frame(.125f);
            CONTACT_CHECK(!s.ignition.pausePulse && s.aux.pulse==A::None && !s.aux.packed());
        }
    }
    return true;
}

// Nanosecond times rounded per frame, then converted as in Cockpit::track.
// Check the very first down sample, then a full second without any repeats.
inline bool cadence(bool report=false){
    bool passed=true;
    {
        SeatInput s;
        s.ignition.running();
        for(float d:{-.060f,-.012f,.002f}){s.rocker(0,A::LeftArm,d);s.frame();}
        for(int i=0;i<8;++i){s.frame(.125f);CONTACT_CHECK(s.aux.pulse==A::None && s.aux.progress==0);}
        s.rocker(0,A::LeftArm,.012f);
        s.frame(.000001f);
        CONTACT_CHECK(s.aux.pulse==A::LeftArm);
    }
    for(int hz:{30,60,72,80,90,100,120,144}){
        auto interval=[&](int j){
            auto ns=(j*1000000000LL)/hz-((j-1)*1000000000LL)/hz;
            return float(ns)*1.e-9f;
        };
        SeatInput boot;
        for(int k=0;k<I::Count;++k) boot.press(k>=I::BattLeft,k);
        CONTACT_CHECK(boot.ignition.powered);
        const int whole=(hz*13+1)/2;  // the first picture at or after 6500 ms
        for(int j=1;j<=whole;++j){
            boot.frame(interval(j));
            CONTACT_CHECK(!boot.ignition.pausePulse);
            if(j<whole) CONTACT_CHECK(boot.ignition.reveal<1);
        }
        if(boot.ignition.reveal!=1){
            std::fprintf(stderr,"reveal at %d Hz: %.9f after 6500 ms\n",hz,boot.ignition.reveal);
            passed=false;
        }
        int earliest=hz,latest=0;
        for(int side:{0,1}) for(bool thumb:{false,true}) for(int k=A::LeftArm;k<A::Count;++k){
            auto slot=A::Slot(k);
            SeatInput s;
            s.ignition.running();
            for(float d:{-.060f,-.012f,.002f}){
                s.rocker(side,slot,d,thumb);s.frame(interval(1));
                CONTACT_CHECK(s.aux.pulse==A::None);
            }
            s.rocker(side,slot,.012f,thumb);
            int fired=-1;
            for(int j=0;j<=hz;++j){
                s.frame(interval(j+1));
                CONTACT_CHECK(s.aux.travel[k]==1 && s.aux.progress==1);
                if(s.aux.pulse==A::None) continue;
                CONTACT_CHECK(fired<0 && s.aux.pulse==slot);
                fired=j;
            }
            CONTACT_CHECK(fired==0);
            earliest=std::min(earliest,fired);
            latest=std::max(latest,fired);
        }
        int expected=0;
        if(report) std::printf("Hz=%d expected=%d earliest=%d latest=%d revealed=%d\n",
                               hz,expected,earliest,latest,boot.ignition.reveal==1);
        if(earliest!=expected || latest!=expected){
            std::fprintf(stderr,"purge at %d Hz: frames %d..%d, expected %d\n",hz,earliest,latest,expected);
            passed=false;
        }
    }
    return passed;
}
#undef CONTACT_CHECK
} // namespace control_tests
