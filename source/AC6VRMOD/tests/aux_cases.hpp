#pragma once
#include "../src/aux_switches.hpp"
#include "../src/pad.hpp"
#include "controls_contacts.hpp"
#include <cstdio>
#include <limits>

#define AUX_CHECK(expr) do { if(!(expr)){ \
    std::fprintf(stderr,"%s:%d %s\n",__FILE__,__LINE__,#expr); return false; \
} } while(false)

inline bool auxSwitchCases(){
    using namespace ac6;
    using A=AuxSwitches;
    A aux;
    GlovePose raw[2]{},draw[2]{};
    // Measure from the top of the left console, independent of enum order.
    struct Rocker {float z; A::Slot slot; WORD shoulder; BYTE lt,rt;};
    constexpr Rocker row[]={
        {.22580f,A::RightShoulder,XINPUT_GAMEPAD_RIGHT_SHOULDER,0,0},
        {.15505f,A::LeftShoulder,XINPUT_GAMEPAD_LEFT_SHOULDER,0,0},
        {.08271f,A::RightArm,0,0,255},
        {.00958f,A::LeftArm,0,255,0}
    };
    Vec keys[A::Count]={{.357082f,.6587745f,.4900075f}};
    for(auto r:row) keys[r.slot]={-.46718f,.5212f,r.z};
    constexpr Vec down{0,-1,0};
    constexpr Vec axes[]={{0,-.6707f,.74173f},down,down,down,down};
    auto aim=[&](int side,int k,Vec target){
        auto& pose=raw[side];
        pose={};
        pose.visible=true;
        pose.index=.15f;
        if(k!=A::Scan){
            pose.basis.forward=down;
            pose.basis.up={0,0,1};
        }
        pose.basis.position=minus(target,Ignition::fingertip(pose,side));
    };
    auto point=[&](int side,int k,float depth,float offset=0.f){
        aim(side,k,plus(keys[k],plus(scale(axes[k],depth),{offset,0,0})));
    };
    auto thumb=[&](int side,int k,float depth,float grip=.55f,float index=.15f){
        auto& pose=raw[side];
        pose={};
        pose.visible=true;
        pose.index=index;
        pose.grip=grip;
        pose.basis.right={-1,0,0};
        pose.basis.up=down;
        Vec target=plus(keys[k],scale(axes[k],depth));
        pose.basis.position=minus(target,A::thumbtip(pose,side));
    };
    auto frame=[&](float dt=.01f,bool enabled=true){
        for(int i=0;i<2;++i) draw[i]=raw[i];
        aux.update(draw,dt,enabled);
        return aux.detachHand>=0?A::Scan:aux.pulse;     // the upper key of the panel is LEVER DETACH
    };
    // How the number of the shader says it: a rocker by itself, the keys one byte for each hand, 7 for none (desk_keys.hpp).
    auto drawnAs=[&](int side,int k,int travel,int hold){
        if(k!=A::Scan) return k+1 | travel<<3 | hold<<11;
        return 1 | (side?7:travel>>3<<3)<<3 | (side?travel>>3<<3:7)<<11;
    };
    auto idle=[&](){
        for(int k=0;k<A::Count;++k) if(aux.travel[k] || aux.hover[k]) return false;
        return !aux.packed() && !aux.progress && aux.pulse==A::None;
    };
    // Measured vertical intersections at the stock rocker's contact Z,
    // sampled for a 0.46 radian rigid rotation about its bezel pivot.
    constexpr float surface[]={.000097f,.002116f,.003938f,.005633f,.007254f};
    for(int i=0;i<5;++i){
        AUX_CHECK(std::abs(A::faceDepth(A::LeftArm,i*.25f)-surface[i])<.00011f);
    }
    // Cap faces remain proud of their fixed panels. The pin starts at
    // (544.226,278.281) mm and rotates about (509.96,278.47) mm in YZ.
    for(int i:{Ignition::Arm,Ignition::Rdy,Ignition::Starter}){
        Vec f=Ignition::faceMotion(i,1);
        float depth=dot(f,Ignition::push[i]);
        AUX_CHECK(depth>0 && depth<(i==Ignition::Starter?.007105f:.003032f));
    }
    for(int i:{Ignition::BattLeft,Ignition::BattCentre,Ignition::BattRight}){
        Vec shift=Ignition::faceMotion(i,1);
        AUX_CHECK(std::abs(shift.y+.00085926f)<.00001f && std::abs(shift.z-.00781685f)<.00001f);
    }
    // A tab, its upper side as the stock mesh has it, from the end to the barrel round the rod: off it stands more than 8 mm higher at its
    // end; on it lies as it does there. The round end of the finger that pushes it down lies on it all the way: never more than a millimetre
    // in it, nor 1.3 off it. And a push into the slope turns it down from where it stands, not further up.
    constexpr float side_[][2]={{.52142f,.35831f},{.52285f,.35715f},{.52399f,.35732f},{.52452f,.35790f},{.52658f,.36336f},{.52694f,.36376f},
                                {.52921f,.36489f},{.53087f,.36743f},{.53125f,.37038f},{.52978f,.37666f}};
    for(int i:{Ignition::TabLeft,Ignition::TabPilot,Ignition::TabRight}) for(float t=0;t<=1.0001f;t+=.05f){
        constexpr float round_=.0078f;
        const Vec push_=Ignition::push[i],middle=minus(plus(Ignition::buttons[i],Ignition::faceMotion(i,t)),scale(push_,round_));
        const auto& flat=Ignition::spots[size_t(Ignition::Count+i)];
        AUX_CHECK(flat.key==i && flat.push.y==-1);
        const Vec above=minus(flat.face,scale(flat.push,round_));
        const float a=Ignition::tabAngle*(1-t),c=std::cos(a),s=std::sin(a);
        const auto at=[&](int n){const float y=side_[n][0]-Ignition::tabRod[0],z=side_[n][1]-Ignition::tabRod[1];
                                 return Vec{Ignition::buttons[i].x,Ignition::tabRod[0]+c*y-s*z,Ignition::tabRod[1]+s*y+c*z};};
        const auto off=[&](Vec ball){
            float away=1;
            for(int n=0;n+1<int(std::size(side_));++n){
                const Vec p=at(n),e=minus(at(n+1),p),d=minus(ball,p);
                const Vec on=minus(d,scale(e,std::clamp(dot(d,e)/dot(e,e),0.f,1.f)));
                away=std::min(away,std::sqrt(dot(on,on))-round_);
            }
            return away;
        };
        AUX_CHECK(off(middle)>-.0010f && off(middle)<.0013f);
        AUX_CHECK(std::abs(off(above))<.0010f);      // from above, onto its level upper side
        if(t==0){
            const Vec end=at(2);
            AUX_CHECK(end.y>side_[2][0]+.008f && (end.y-Ignition::tabRod[0])*push_.z<(end.z-Ignition::tabRod[1])*push_.y);
        }
    }
    for(int k=0;k<A::Count;++k){
        int side=k==A::Scan?1:0;
        aux.reset();
        raw[1-side]={};
        point(side,k,-.012f);frame();
        point(side,k,.012f);frame();
        AUX_CHECK(idle()); // Initial pose already intersecting the switch.
        point(side,k,-.060f);frame();
        point(side,k,-.012f,.0170f);frame();
        AUX_CHECK(idle());
        point(side,k,-.060f);frame();
        point(side,k,-.040f);frame();
        point(side,k,-.012f,.0085f);frame();
        Vec pull=minus(draw[side].basis.position,raw[side].basis.position);
        AUX_CHECK(dot(pull,pull)==0);           // the hand that was read stays as it was
        pull=aux.aside(side);
        AUX_CHECK(aux.hover[k] && !aux.travel[k] && int(aux.packed())==drawnAs(side,k,0,0));
        AUX_CHECK(pull.x<-.004f && std::abs(dot(pull,axes[k]))<1e-6f && dot(pull,pull)<.0091f*.0091f);
        point(side,k,-.012f,k==A::Scan?.014f:.012f);frame();
        AUX_CHECK(aux.hover[k] && !aux.travel[k]);
        point(side,k,-.012f,.017f);frame();
        AUX_CHECK(idle()); // Beside it before pressing.
        point(side,k,-.060f);frame();
        point(side,k,-.012f);frame();
        point(side,k,.0025f);frame();
        AUX_CHECK(std::abs(aux.travel[k]-.5f)<.0001f);
        for(int j=0;j<10;++j) AUX_CHECK(frame(.125f)==A::None && !aux.progress);
        point(side,k,.012f);
        if(k==A::Scan){
            AUX_CHECK(frame()==A::Scan);
        }else{
            AUX_CHECK(frame()==k && aux.progress==1);
            const auto t=aux.touch(side);
            AUX_CHECK(t.on && std::abs(dot(minus(t.face,keys[k]),down)-surface[4])<.00002f && std::abs(t.depth-.012f)<.00001f && !aux.touch(1-side).on);
            for(int j=0;j<3;++j) AUX_CHECK(frame(.125f)==A::None && aux.progress==1);
        }
        AUX_CHECK(int(aux.packed())==drawnAs(side,k,255,255));
        for(int j=0;j<12;++j) AUX_CHECK(frame(.125f)==A::None);
        point(side,k,.0022f);frame();
        if(k==A::Scan) AUX_CHECK(idle());       // LEVER DETACH comes up as soon as the finger is drawn back, and clicks again only after that is out
        else{
            AUX_CHECK(std::abs(aux.travel[k]-.44f)<.0001f);
            AUX_CHECK(((int(aux.packed())>>3)&255)==112);
        }
        point(side,k,.012f);
        for(int j=0;j<12;++j) AUX_CHECK(frame(.125f)==A::None);
        point(side,k,-.060f);frame();
        AUX_CHECK(idle());
    }

    // Interrupt a shallow push. Reacquiring while depressed must
    // require withdrawal and a new push, including after losing focus.
    constexpr float bad=std::numeric_limits<float>::quiet_NaN();
    for(int fault=0;fault<11;++fault){
        aux.reset();
        raw[1]={};
        point(0,A::LeftArm,-.060f);frame();
        point(0,A::LeftArm,-.012f);frame();
        point(0,A::LeftArm,.0025f);AUX_CHECK(frame()==A::None);
        for(int j=0;j<5;++j) AUX_CHECK(frame(.125f)==A::None);
        AUX_CHECK(aux.progress==0);
        float dt=.125f;
        switch(fault){
        case 0: raw[0].visible=false; break;
        case 1: raw[0].actuator[3]=1; break;
        case 2: raw[0].index=.9f; break;
        case 3: raw[0].basis.position.x=bad; break;
        case 4: dt=bad; break;
        case 5: dt=.25f; break;
        case 6: dt=0; break;
        case 7: point(0,A::LeftArm,.012f,.040f); break;
        case 8: point(1,A::RightArm,-.012f); break;
        case 9: point(1,A::LeftArm,.012f); break;
        case 10: break; // Disabled below.
        }
        frame(dt,fault!=10);
        AUX_CHECK(idle());
        raw[1]={};
        point(0,A::LeftArm,.012f);
        for(int j=0;j<12;++j){frame(.125f);AUX_CHECK(idle());}
    }
    // A simultaneous attempt must not privilege either hand.
    point(0,A::LeftArm,-.060f);point(1,A::Scan,-.060f);frame();
    point(0,A::LeftArm,-.012f);point(1,A::Scan,-.012f);frame();
    AUX_CHECK(idle());
    raw[0]=raw[1]={};frame();
    // No press through the back: the way out of the desk does nothing, and a finger that turns up close is not on its way in.
    for(float depth:{.055f,.020f,.004f,-.012f}){point(1,A::Scan,depth);AUX_CHECK(frame()==A::None && !aux.travel[A::Scan]);}
    raw[1]={};frame();
    point(1,A::Scan,-.012f);frame();
    point(1,A::Scan,.012f);frame();
    AUX_CHECK(idle());
    point(1,A::Scan,-.060f);frame();
    point(1,A::Scan,-.012f);frame();
    point(1,A::Scan,.012f);
    AUX_CHECK(frame()==A::Scan);
    // And again, drawn back no further than 10 mm in front of it: every push is one.
    for(int n=0;n<3;++n){
        for(int j=0;j<15;++j) AUX_CHECK(frame()==A::None);
        point(1,A::Scan,-.010f);AUX_CHECK(frame()==A::None);
        point(1,A::Scan,.012f);AUX_CHECK(frame()==A::Scan);
    }
    aux.reset();
    AUX_CHECK(idle());

    // Exercise the actual top-to-bottom sequence, including the isolated
    // XInput chord, while the other hand still has weapon controls pressed.
    XINPUT_GAMEPAD busy{};
    busy.wButtons=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
    busy.bLeftTrigger=busy.bRightTrigger=255;
    for(int side=0;side<2;++side) for(auto r:row){
        raw[1-side]={};
        point(side,r.slot,-.060f);frame();
        point(side,r.slot,-.012f);frame();
        AUX_CHECK(aux.hover[r.slot]);
        point(side,r.slot,.012f);
        AUX_CHECK(frame()==r.slot && aux.progress==1);
        auto pad=switchPad(busy,aux.pulse,false);
        AUX_CHECK(pad.wButtons==(XINPUT_GAMEPAD_DPAD_LEFT|r.shoulder));
        AUX_CHECK(pad.bLeftTrigger==r.lt && pad.bRightTrigger==r.rt);
        point(side,r.slot,-.060f);frame();
        AUX_CHECK(idle());
    }
    // Independent mesh sample at the authored grip. Only the lateral axis
    // changes sign across hands, before transforming through the hand basis.
    GlovePose rest{};
    rest.grip=.55f;
    for(int side=0;side<2;++side){
        Vec expected=scale({(side?-1.f:1.f)*(91.72018f-57),97-7.13754f,392.5425f-343},.00064f*bodysize::scale());
        Vec error=minus(A::thumbtip(rest,side),expected);
        AUX_CHECK(dot(error,error)<1e-10f);
    }
    // A free thumb can press with the trigger released or fully squeezed.
    // Vary the grip to exercise the moving tip and both mirrored hands.
    for(int side=0;side<2;++side) for(auto r:row)
    for(float grip:{0.f,.55f,1.f}) for(float index:{.15f,1.f}){
        aux.reset();
        raw[1-side]={};
        thumb(side,r.slot,-.060f,grip,index);frame();
        thumb(side,r.slot,-.012f,grip,index);frame();
        AUX_CHECK(aux.hover[r.slot] && !aux.travel[r.slot]);
        thumb(side,r.slot,.012f,grip,index);
        AUX_CHECK(frame()==r.slot && aux.travel[r.slot]==1 && aux.progress==1);
        auto pad=switchPad(busy,aux.pulse,false);
        AUX_CHECK(pad.wButtons==(XINPUT_GAMEPAD_DPAD_LEFT|r.shoulder));
        AUX_CHECK(pad.bLeftTrigger==r.lt && pad.bRightTrigger==r.rt);
        for(int j=0;j<8;++j) AUX_CHECK(frame(.125f)==A::None);
        thumb(side,r.slot,-.060f,grip,index);frame();
        AUX_CHECK(idle());
    }
    // The scan key still requires an index finger.
    for(float depth:{-.060f,-.012f,.012f}){
        thumb(1,A::Scan,depth,.55f,1.f);frame();
        AUX_CHECK(idle());
    }
    // Interrupt at 625 ms. A same-hand change of finger in either direction,
    // loss of tracking, grabbing a lever or a second contact must abort the hold.
    for(int fault=0;fault<5;++fault){
        aux.reset();
        raw[1]={};
        for(float depth:{-.060f,-.012f,.012f}){
            if(fault==0) point(0,A::LeftArm,depth);
            else thumb(0,A::LeftArm,depth);
            AUX_CHECK(frame()==(depth>0?A::LeftArm:A::None));
        }
        for(int j=0;j<5;++j) AUX_CHECK(frame(.125f)==A::None);
        AUX_CHECK(aux.progress>.8f);
        switch(fault){
        case 0: thumb(0,A::LeftArm,.012f); break;
        case 1: point(0,A::LeftArm,.012f); break;
        case 2: raw[0].visible=false; break;
        case 3: raw[0].actuator[3]=1; break;
        case 4: point(1,A::RightArm,-.012f); break;
        }
        frame(.125f);
        if(fault==0){
            // The thumb crossed the face in a new push of its own.
            AUX_CHECK(aux.pulse==A::LeftArm && aux.progress==1);
            for(int j=0;j<6;++j) AUX_CHECK(frame(.125f)==A::None);
            continue;
        }
        AUX_CHECK(idle());
        raw[1]={};
        raw[0].visible=true;
        raw[0].actuator[3]=0;
        for(int j=0;j<8;++j){frame(.125f);AUX_CHECK(idle());}
    }
    // Roll the left hand so the thumb and index span the two arm rockers.
    // Neither finger may win, even when both start from an armed state. (Rolled like this, it is the hand of 190 cm that spans them.)
    aux.reset();
    const int usual=bodysize::step.exchange(int(bodysize::kCm.size())-1);
    raw[1]={};
    auto& both=raw[0];
    both={};
    both.visible=true;
    both.grip=.55f;
    both.index=.25f;
    both.basis.right={-.833736f,.206471f,-.512107f};
    both.basis.up={0,-.927456f,-.373931f};
    both.basis.forward={-.552163f,-.311760f,.773254f};
    AUX_CHECK(both.basis.usable());
    Vec offset=A::thumbtip(both,0);
    for(float depth:{-.060f,-.012f,.012f}){
        both.basis.position=minus(plus(keys[A::LeftArm],scale(down,depth)),offset);
        Vec error=minus(Ignition::fingertip(both,0),plus(keys[A::RightArm],scale(down,depth)));
        AUX_CHECK(dot(error,error)<.004f*.004f);
        frame();
        // In front of both the hand is on its way, and one of them is the one that it goes for.
        if(depth==-.012f) AUX_CHECK(aux.pulse==A::None && !aux.progress && !aux.travel[A::LeftArm] && !aux.travel[A::RightArm]);
        else AUX_CHECK(idle());
    }
    for(int j=0;j<8;++j){frame(.125f);AUX_CHECK(idle());}
    // The same hand tipped about its index finger, the thumb 18 mm higher: in front of its rocker while the index finger pushes. That one
    // cannot fire until the two digits are clear of the competing caps.
    const auto flat=both.basis;
    auto tipped=[&](float angle,float depth){
        const auto turn=[&](Vec v){return Vec{v.x,v.y*std::cos(angle)-v.z*std::sin(angle),v.y*std::sin(angle)+v.z*std::cos(angle)};};
        both.basis.right=turn(flat.right);both.basis.up=turn(flat.up);both.basis.forward=turn(flat.forward);
        both.basis.position={};
        both.basis.position=minus(plus(keys[A::RightArm],scale(down,depth)),Ignition::fingertip(both,0));
    };
    for(bool follows:{false,true}){
        aux.reset();
        tipped(0,-.060f);frame();
        AUX_CHECK(idle());
        for(float depth:{-.012f,.012f}){tipped(.25f,depth);AUX_CHECK(frame()==A::None);}
        const Vec thumbs=minus(A::thumbtip(both,0),keys[A::LeftArm]);
        AUX_CHECK(thumbs.y>.003f && thumbs.y<.010f && std::abs(thumbs.x)<.006f && std::abs(thumbs.z)<.006f);
        AUX_CHECK(idle());
        for(int j=0;j<(follows?3:5);++j) AUX_CHECK(frame(.125f)==A::None);
        if(!follows){AUX_CHECK(frame(.125f)==A::None);continue;}
        AUX_CHECK(idle());
        tipped(0,.012f);frame();
        AUX_CHECK(idle());
        for(int j=0;j<8;++j){frame(.125f);AUX_CHECK(idle());}
    }
    bodysize::step=usual;
    // Two simultaneous fingertips must cancel even if they touch the same rocker.
    for(auto other:{A::RightShoulder,A::LeftShoulder}){
        aux.reset();
        point(0,A::RightShoulder,-.060f);point(1,other,-.060f);frame();
        point(0,A::RightShoulder,-.012f);point(1,other,-.012f);frame();
        AUX_CHECK(idle());
        point(0,A::RightShoulder,.012f);point(1,other,.012f);
        for(int j=0;j<8;++j){frame(.125f);AUX_CHECK(idle());}
    }
    // A handoff after a full withdrawal needs a new threshold crossing.
    for(int owner=0;owner<2;++owner){
        aux.reset();
        point(0,A::RightArm,-.060f);point(1,A::RightArm,-.060f);frame();
        point(owner,A::RightArm,-.012f);frame();
        point(owner,A::RightArm,.012f);AUX_CHECK(frame()==A::RightArm);
        for(int j=0;j<5;++j) AUX_CHECK(frame(.125f)==A::None);
        AUX_CHECK(aux.progress>.8f);
        point(owner,A::RightArm,-.060f);
        point(1-owner,A::RightArm,.012f);
        AUX_CHECK(frame(.125f)==A::RightArm && aux.pulseHand()==1-owner);
        for(int j=0;j<6;++j) AUX_CHECK(frame(.125f)==A::None && aux.progress==1);
    }

    // Neither previous set of wall controls may still react to either hand.
    for(int side=0;side<2;++side) for(float sign:{-1.f,1.f})
    for(Vec old:{Vec{sign*.516f,.930f,-.1263f},Vec{sign*.516f,1.185f,-.1263f},
                 Vec{sign*.576f,.750f,-.190f},Vec{sign*.576f,.805f,-.310f}}){
        aux.reset();
        raw[1-side]={};
        for(float depth:{-.060f,-.012f,.001f,.012f}){
            aim(side,A::LeftArm,plus(old,{sign*depth,0,0}));
            frame();
            AUX_CHECK(idle());
            Vec pull=minus(draw[side].basis.position,raw[side].basis.position);
            AUX_CHECK(dot(pull,pull)==0);
        }
        for(int j=0;j<8;++j){frame(.125f);AUX_CHECK(idle());}
    }

    // A continuous slide across a raised separator must not re-arm the
    // previous fingertip, even if it settles on its neighbour for >750 ms.
    for(int side:{0,1}) for(bool useThumb:{false,true})
    for(int i=0;i<3;i++) for(int reverse:{0,1}){
        auto from=row[i+reverse].slot,to=row[i+1-reverse].slot;
        aux.reset();
        raw[1-side]={};
        auto sample=[&](float t,float depth){
            if(useThumb) thumb(side,from,depth,.55f,1.f);
            else point(side,from,depth);
            raw[side].basis.position.z+=t*(keys[to].z-keys[from].z);
            return frame();
        };
        for(float z:{-.060f,-.012f,.012f}) AUX_CHECK(sample(0,z)==(z>0?from:A::None));
        for(int j=0;j<75;j++) AUX_CHECK(sample(0,.012f)==A::None);
        for(int j=1;j<=24;j++){
            float z=.012f-.019f*std::min(1.f,j/8.f);
            AUX_CHECK(sample(j/24.f,z)==A::None);
        }
        for(int j=0;j<100;j++) AUX_CHECK(sample(1,.012f)==A::None);
        AUX_CHECK(idle());
        for(float z:{-.060f,-.012f,.012f}) AUX_CHECK(sample(1,z)==(z>0?to:A::None));
        for(int j=0;j<75;j++) AUX_CHECK(sample(1,.012f)==A::None);
    }

    // Sliding down the row must not transfer a hold to the next rocker.
    for(int i=0;i<3;++i){
        auto from=row[i].slot,to=row[i+1].slot;
        aux.reset();
        raw[1]={};
        point(0,from,-.060f);frame();
        point(0,from,-.012f);frame();
        point(0,from,.012f);frame();
        for(int j=0;j<5;++j) AUX_CHECK(frame(.125f)==A::None);
        AUX_CHECK(aux.progress>.8f);
        point(0,to,.012f);frame(.125f);
        AUX_CHECK(idle());
        for(int j=0;j<8;++j){frame(.125f);AUX_CHECK(idle());}
        point(0,to,-.060f);frame();
        point(0,to,-.012f);frame();
        AUX_CHECK(aux.hover[to]);
        raw[0].basis.position.z+=.024f;
        frame();
        AUX_CHECK(idle());
    }
    return true;
}

#undef AUX_CHECK

inline bool auxCases(){
    return auxSwitchCases() && control_tests::crossing() && control_tests::restart() &&
           control_tests::duplicateSample() && control_tests::consecutive() &&
           control_tests::gripExit() && control_tests::pendingHandLoss() && control_tests::interruptedWeapon() &&
           control_tests::pausePriority() && control_tests::cadence();
}
