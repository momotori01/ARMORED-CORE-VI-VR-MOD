#pragma once
#include "../src/ignition.hpp"
#include <limits>

inline bool ignitionTests(){
    using namespace ac6;
    Ignition state;
    GlovePose raw[2]{},draw[2]{};
    auto frame=[&](float seconds=.01f){
        for(int i=0;i<2;++i) draw[i]=raw[i];
        state.update(draw,seconds);
    };
    // Seat-space surfaces of the three left tabs, the two left keys, the
    // three right toggles and the orange starter.
    using I=Ignition;
    static_assert(I::switches==8 && I::Count==9);
    // The toggles stand 32.5 mm apart (start_deck.hpp), clear of each other by half a millimetre.
    constexpr Vec keys[]={{-.469135f,.533239f,.361524f},{-.442055f,.533239f,.361524f},{-.415405f,.533239f,.361524f},
                          {-.381991f,.529991f,.372488f},{-.355345f,.529991f,.372488f},
                          {.3325f,.544226f,.278281f},{.3650f,.544226f,.278281f},{.3975f,.544226f,.278281f},
                          {.262215f,.479688f,.484774f}};
    constexpr Vec axes[]={{0,-.6707f,.74171f},{0,-.6707f,.74171f},{0,-.6707f,.74171f},{0,-.6707f,.74171f},{0,-.6707f,.74171f},
                          {0,-.999979f,.0065f},{0,-.999979f,.0065f},{0,-.999979f,.0065f},{0,0,1}};
    auto point=[&](int side,int slot,float z,float x=0.f){
        auto& pose=raw[side];
        pose={};
        pose.visible=true;
        pose.index=.15f;
        Vec target=plus(keys[slot],plus({x,0,0},scale(axes[slot],z)));
        pose.basis.position=minus(target,Ignition::fingertip(pose,side));
    };
    auto nearlyEqual=[](float a,float b){return std::abs(a-b)<.00001f;};
    GlovePose rest;
    rest.index=.15f;
    Vec l=Ignition::fingertip(rest,0),r=Ignition::fingertip(rest,1);
    // The numbers are those of the hand of 190 cm; it is as big as the pilot (body_size.hpp).
    const float big=bodysize::scale();
    if(!nearlyEqual(l.x,-r.x) || r.x<.030f*big || r.x>.034f*big || !nearlyEqual(l.y,.02912f*big) ||
       r.z<.091f*big || r.z>.093f*big) return false;

    // Both edges of the place that belongs to each, including the running pause key.
    for(int k=0;k<I::Count;++k) for(int edge:{-1,1}){
        const auto& s=I::spots[k];
        if(s.key!=k || s.flick || std::abs(dot(minus(s.face,keys[k]),{1,1,1}))>1e-5f || dot(s.push,axes[k])<.9999f) return false;
        // A neighbour begins where this one ends; past the last one there is nothing.
        const float to=float(edge)*(edge<0?s.left:s.right);
        state.reset();
        if(k==I::Starter) state.running();
        int side=k>=I::BattLeft?1:0;
        raw[1-side]={};
        point(side,k,-.060f);frame();
        point(side,k,-.012f,to+float(edge)*.0005f);frame();
        if(state.hover[k] || state.travel[k] || state.pausePulse) return false;
        point(side,k,-.012f,to-float(edge)*.0005f);frame();
        if(!state.hover[k] || state.travel[k]) return false;
        point(side,k,.0025f);frame();
        if(std::abs(state.travel[k]-.5f)>.0005f) return false;
        // The hand that was read stays as it was; the drawn one is told where the face is.
        Vec correction=minus(draw[side].basis.position,raw[side].basis.position);
        const float half=dot(I::faceMotion(k,.5f),axes[k]);
        if(!nearlyEqual(half,I::capDepth[k]*.5f)) return false;
        const auto t=state.touch(side);
        if(dot(correction,correction)!=0 || !t.on || !nearlyEqual(dot(minus(t.face,keys[k]),axes[k]),half) || !nearlyEqual(t.depth,.0025f)) return false;
        state.release();
        point(side,k,.012f);frame();
        if(state.hover[k] || state.travel[k] || state.pausePulse || state.touch(side).on) return false;
    }
    // The tabs are 27.08 and 26.65 mm apart, the two keys 26.646 mm, the toggles 32.5 mm. Half way between two a push is one of them, not
    // none and never both. Between two toggles, which are thin, there is nothing, and nothing is pushed (BACKLOG 128). And along behind the
    // faces a finger works nothing.
    for(int k:{I::TabLeft,I::TabPilot,I::Arm,I::BattLeft,I::BattCentre}) for(float off:{-.0004f,.0004f}){
        const float middle=.5f*(keys[k+1].x-keys[k].x)+off;
        state.reset();
        raw[1]={};
        point(0,k,-.060f);frame();
        point(0,k,-.012f,middle);frame();
        const int one=k<I::BattLeft;
        if(state.hover[k]+state.hover[k+1]!=one) return false;
        point(0,k,.012f,middle);frame();
        if((state.travel[k]==1)+(state.travel[k+1]==1)!=one) return false;
        state.reset();
        point(0,k,.030f);frame();
        point(0,k,.012f);frame();
        point(0,k+1,.012f);frame();
        if(state.hover[k] || state.hover[k+1] || state.travel[k] || state.travel[k+1]) return false;
    }
    // Straight through one, from 6 cm before to 6 cm behind it and out again: no other gives way.
    for(int k=0;k<I::Count;++k){
        state.reset();
        if(k==I::Starter) state.running();
        raw[1]={};
        bool paused=false;
        for(int i=0;i<=60;++i){
            point(0,k,-.060f+.004f*std::min(i,60-i));frame();
            paused|=state.pausePulse;
            for(int n=0;n<I::switches && k!=I::Starter;++n) if(n!=k && (state.travel[n] || state.hover[n])) return false;
        }
        if(k==I::Starter?!paused:state.travel[k]!=1) return false;
    }
    // The tabs are pushed down and by nothing else: a finger that comes up from under one, in front of the panel, along it or under its end,
    // and goes on over it, moves nothing. When it comes down on it again after that, it does.
    for(int k:{I::TabLeft,I::TabPilot,I::TabRight}) for(float z:{.335f,.345f,.352f,.357f,.362f,.367f}) for(float step:{.0015f,.004f,.012f}){
        state.reset();
        raw[1]={};
        const auto at=[&](float y){
            point(0,k,0);
            raw[0].basis.position=plus(raw[0].basis.position,{0,y-keys[k].y,z-keys[k].z});
            frame();
        };
        for(float y=.470f;y<.600f;y+=step){
            at(y);
            for(int n=0;n<I::switches;++n) if(state.travel[n]) return false;
        }
        for(float y=.600f;y>.500f;y-=step) at(y);
        if((state.travel[k]==1)!=(z>.354f)) return false;       // further out than that it comes down in front of the tab
    }
    state.reset();
    // Initial contact and reacquisition inside a cap must not count.
    point(0,I::Arm,-.012f); frame();
    point(0,I::Arm,.012f); frame();
    if(state.hover[I::Arm] || state.travel[I::Arm]) return false;
    point(0,I::Arm,-.060f); frame();
    point(0,I::Arm,-.012f,.008f); frame();
    // The drawn finger goes sideways to the middle, never in by itself.
    Vec pull=state.aside(0);
    if(!state.hover[I::Arm] || state.travel[I::Arm] || pull.x>-.004f || std::abs(dot(pull,axes[I::Arm]))>1e-6f ||
       dot(pull,pull)>.0091f*.0091f) return false;
    for(int i=0;i<60;++i) frame();
    if(state.travel[I::Arm]) return false;
    point(0,I::Arm,.0025f); frame();
    if(std::abs(state.travel[I::Arm]-.5f)>.0005f) return false;
    raw[0].visible=false; frame();
    point(0,I::Arm,.012f); frame();
    if(state.hover[I::Arm] || state.travel[I::Arm]) return false;

    // A held lever, invalid tracking and long frame gaps cancel incomplete presses.
    for(int fault=0;fault<4;++fault){
        point(0,I::Arm,-.060f); frame();
        point(0,I::Arm,-.012f); frame();
        point(0,I::Arm,.012f);
        if(fault==0) raw[0].actuator[3]=1;
        if(fault==1) raw[0].basis.position.z=std::numeric_limits<float>::quiet_NaN();
        if(fault==2) raw[0].index=.9f;
        frame(fault==3?.25f:.01f);
        point(0,I::Arm,.012f); frame();
        if(state.travel[I::Arm] || state.hover[I::Arm]) return false;
    }

    // Two independent hands, arbitrary preparation order and a premature start.
    point(0,I::Arm,-.060f); point(1,I::BattRight,-.060f); frame();
    point(0,I::Arm,-.012f); point(1,I::BattRight,-.012f); frame();
    point(0,I::Arm,.012f); point(1,I::BattRight,.012f); frame();
    if(!state.travel[I::Arm] || !state.travel[I::BattRight] || state.ready()) return false;
    for(int k:{I::BattCentre,I::TabRight,I::BattLeft,I::TabLeft,I::TabPilot}){
        const int side=k>=I::BattLeft?1:0;
        raw[1-side].visible=false;
        point(side,k,-.060f);frame();
        point(side,k,-.012f);frame();
        point(side,k,.012f);frame();
        if(state.travel[k]!=1 || state.ready()) return false;
        point(side,k,-.060f);frame();
    }
    point(0,I::Rdy,-.060f); point(1,I::Starter,-.060f); frame();
    point(0,I::Rdy,-.012f); point(1,I::Starter,-.012f); frame();
    // The finger is on the starter before all of the switches are up: that is no start, however long it stays.
    point(1,I::Starter,.012f); frame();
    point(0,I::Rdy,.012f); frame();
    for(int i=0;i<30;++i) frame();
    if(!state.ready() || state.powered || state.travel[I::Starter]) return false;
    auto press=[&](){
        point(1,I::Starter,-.060f); frame();
        point(1,I::Starter,-.012f); frame();
        point(1,I::Starter,.012f); frame();
    };
    press();
    if(!state.powered || !state.started || state.pausePulse || state.seconds!=-I::lead || state.light || state.sounds || state.starterLamp(0)!=1) return false;
    frame();
    if(state.started) return false; // once
    // The clock runs with the time. First the current comes up: six relays, evenly, and only then the sound begins, once. Light and
    // picture only ever grow, and the picture is whole 6.5 s after the button, not before.
    float light=0,reveal=0;
    int relays=0,sounds=0;
    for(int i=2;i<=885;++i){
        frame();
        if(!nearlyEqual(state.seconds,i*.01f-I::lead) || state.light<light || state.reveal<reveal || state.pausePulse) return false;
        if(state.relay>=0 && (state.relay!=relays++ || i!=24+33*state.relay || sounds)) return false;
        if(state.sounds && (sounds++ || i!=275)) return false;
        if(i<=275 && (state.light || state.reveal)) return false;
        if(state.starterLamp(i*.01)!=(i<245?1.f:i<275?std::min(-state.seconds/.30f,1.f):0.f)) return false;
        light=state.light;reveal=state.reveal;
        if((state.reveal==1)!=(i>=650) || (state.seconds>=I::pictureAt)!=(i>=650) || state.done()!=(i>=885) || state.slowly()!=(i<885)) return false;
        if((i<=465 && state.reveal) || (i>=505 && state.light!=1)) return false;
    }
    if(relays!=I::relays || sounds!=1) return false;
    // Only a new press can pause. No repeats while held, even through tracking loss.
    press();
    if(!state.pausePulse || state.started) return false;
    for(int i=0;i<30;++i){
        raw[1].visible=i!=10;
        frame();
        if(state.pausePulse) return false;
    }
    state.reset();
    if(state.powered || state.ready() || state.light || state.reveal || state.seconds || state.pausePulse) return false;
    // After a recovery: the same picture in two seconds, every part of it in its order, and the sound with the first of it, once.
    state.reboot();
    float clock=0;
    for(int i=1;i<=410;++i){
        state.animate(.01f);
        if(state.sounds!=(i==1) || state.relay>=0 || state.slowly() || state.starterLamp(i*.01)) return false;      // nothing of the long one
        if(!state.powered || state.seconds<=clock || (state.reveal==1)!=(i>=200) || (state.seconds>=I::pictureAt)!=(i>=200) ||
           state.done()!=(i>=410)) return false;
        clock=state.seconds;
    }
    // The starter after REBOOT, by a hand and with pictures that hang or carry no time: the sound once each time, and none without a start.
    for(int kind=0;kind<3;++kind) for(int again=0;again<2;++again){
        state.running();state.cut();
        int heard=0;
        for(int i=0;i<60;++i){state.animate(.01f);heard+=state.sounds;}
        if(heard || state.powered || !state.ready()) return false;
        press();
        if(!state.powered || !state.started) return false;
        heard+=state.sounds;
        if(kind==1) frame(0);
        heard+=state.sounds;
        if(kind==2) frame(.4f);
        heard+=state.sounds && kind==2;
        for(int i=0;i<500;++i){frame();heard+=state.sounds;}
        if(heard!=1 || !state.done()) return false;
    }
    // The long one at every rate, with a picture that hangs, and a pause in the middle.
    for(int hz:{30,45,60,72,75,80,90,120,144}) for(int kind=0;kind<3;++kind){
        Ignition s;
        s.raise();s.powered=true;
        double t=0,soundAt=0,wholeAt=0;
        int sounds=0,relays=0;
        for(int j=1;j<=hz*10;++j){
            const float dt=kind==1 && j==int(2.7*hz)?.4f:1.f/float(hz);
            if(kind==2 && j>hz && j<4*hz){s.release();s.animate(dt);}
            else{GlovePose none[2]{};s.update(none,dt);}
            t+=dt;
            if(s.sounds){++sounds;soundAt=t;}
            relays+=s.relay>=0;
            if(!wholeAt && s.reveal==1) wholeAt=t;
        }
        const double step=kind==1?.41:1./hz+.001;
        if(sounds!=1 || wholeAt-soundAt>I::pictureAt+1./hz+.001 || wholeAt-soundAt<I::pictureAt-step) return false;       // the picture stands with the sound, whatever came before
        if(wholeAt<6.499 || wholeAt>6.5+step || relays!=I::relays) return false;
    }
    state.running();
    return state.reveal==1 && state.light==1 && state.done() && !state.slowly();
}
