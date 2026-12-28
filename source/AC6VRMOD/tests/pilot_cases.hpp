#pragma once
#include "pilot.hpp"
#include <cstdio>

#define PILOT_CHECK(expr) do { if(!(expr)){ \
    std::fprintf(stderr,"%s:%d %s\n",__FILE__,__LINE__,#expr); return false; \
} } while(false)

inline bool pilotSwitchCases(){
    using namespace ac6;
    using A=AuxSwitches;
    const float size=bodysize::scale();
    auto distance=[](Vec a,Vec b){return Pilot::norm(minus(a,b));};
    // Approach all four orange rockers from outside the released left lever.
    // tools/check_reach.py reads these same directions and seat offsets.
    constexpr Vec reachDirection[]={
        {-.25f,-.55f,.797f},{-.25f,-.55f,.797f},{-.05f,-.65f,.758f},{-.35f,-.55f,.758f},{-.25f,-.55f,.797f},
        {.4545f,-.7071f,.5417f},{.5265f,-.7660f,.3687f},{.6040f,-.7660f,.2198f},{.05f,-.55f,.834f},
        {.15f,-.45f,.880f},{-.25f,-.74f,.625f},{-.05f,-.74f,.671f},
        {.33f,-.74f,.586f},{.34f,-.74f,.58f}
    };
    constexpr Vec reachLean[]={
        {.04f,0,.16f},{.02f,0,.06f},{0,0,.02f},{0,0,.08f},{0,0,.08f},
        {-.06f,0,.10f},{-.06f,0,.10f},{-.06f,0,.10f},{0,0,.20f},
        {0,0,.08f},{-.06f,0,0},{-.07f,0,0},{-.10f,0,0},{-.145f,0,.06f}
    };
    for(int slot=0;slot<Ignition::Count+A::Count;++slot) for(bool look:{false,true}){
        bool start=slot<Ignition::Count;
        int k=start?slot:slot-Ignition::Count;
        Vec cap=start?Ignition::buttons[k]:A::buttons[k];
        Vec push=start?Ignition::push[k]:A::push[k];
        int i=cap.x>0?1:0;
        Vec forward=Pilot::unit(reachDirection[slot],{0,0,1});
        Vec lean=reachLean[slot];
        // The rocker furthest back: with the long arms of 190 cm one leans out for it less far, or the wrist folds.
        if(slot==Ignition::Count+A::LeftArm && size>.95f) lean.x+=.04f;
        constexpr float radius=.011f;
        float s=i?1.f:-1.f;
        bool rocker=!start && k!=A::Scan;
        if(rocker){
            float z=k==A::RightShoulder?.22580f:k==A::LeftShoulder?.15505f:
                    k==A::RightArm?.08271f:.00958f;
            PILOT_CHECK(i==0 && distance(cap,{-.46718f,.5212f,z})<.0001f);
            PILOT_CHECK(distance(push,{0,-1,0})<.00001f);
        }
        Vec lateral{s,0,0};
        PILOT_CHECK(std::abs(dot(push,lateral))<.0001f && dot(push,forward)>.4f);
        int j=2+i*5;
        Pair pair{};
        pair.panel={{0,0,0,1},{0,0,-2}};
        pair.home=SeatTravel::rest;
        lean=plus(lean,pair.home);
        Vec gaze=look?Pilot::unit({cap.x-lean.x,0,cap.z-eyePoint.z-lean.z},{0,0,1}):Vec{0,0,1};
        for(auto& eye:pair.eye){
            eye.cabin.position=lean;
            eye.cabin.forward=gaze;
            eye.cabin.right=cross(eye.cabin.up,gaze);
        }
        // Controller pitch and yaw are independent of the mechanical axis.
        HandInput hand{};
        hand.tracked=hand.oriented=true;
        // Curl the other fingers below the squeeze latch threshold.
        if(rocker) hand.pressure=.70f;
        float yaw=-.5f*std::atan2(forward.x,forward.z);
        float pitch=.5f*std::asin(forward.y);
        hand.rotation={std::cos(yaw)*std::sin(pitch),std::sin(yaw)*std::cos(pitch),
                       -std::sin(yaw)*std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
        GlovePose sample{};
        sample.update(hand,pair.panel);
        PILOT_CHECK(sample.visible && distance(sample.basis.forward,forward)<.00015f);
        Vec tip=minus(Ignition::fingertip(sample,i),sample.basis.position);
        Ignition ignition{};
        if(slot==Ignition::Starter) for(int n=0;n<Ignition::switches;++n) ignition.travel[n]=1;
        if(!start) ignition.running();
        A aux{};
        Pilot pilot{};
        Vec lastElbow{},lastRim{},lastPlane{},lastSleeve{};
        bool pulled=false,pressed=false,fired=false;
        int bottomFrame=-1;
        // Advance in 2 mm steps, hold for 0.8 s, then withdraw. Reconstruct
        // the raw hand every frame so magnetism cannot feed back into tracking.
        for(int n=0;n<=152;++n){
            int step=std::min({n,36,152-n});
            float depth=-.060f+.002f*step;
            Vec target=plus(cap,plus(scale(push,depth),scale(lateral,.4f*radius)));
            hand.position=Camera{}.fromXR(minus(minus(target,tip),eyePoint));
            GlovePose draw[2]{};
            draw[i].update(hand,pair.panel);
            PILOT_CHECK(draw[i].visible && distance(Ignition::fingertip(draw[i],i),target)<.00001f);
            // The other hand can stay on its control when the deck is live.
            if(look && !start){
                draw[1-i].visible=true;
                draw[1-i].onHandle(1-i,{});
            }
            ignition.update(draw,.01f);
            aux.update(draw,.01f,!start);
            PILOT_CHECK(distance(Ignition::fingertip(draw[i],i),target)<.00001f);
            // As Cockpit::track draws it.
            const Vec pull=start?ignition.aside(i):aux.aside(i);
            draw[i].basis.position=plus(draw[i].basis.position,pull);
            float motion=Pilot::norm(pull);
            PILOT_CHECK(motion<.0091f);
            if(rocker && step==24)
                PILOT_CHECK(n>76?!aux.hover[k]:aux.hover[k] && dot(pull,lateral)<0 && std::abs(dot(pull,push))<1e-6f); // on the way out it has to be 18 mm away first
            if(rocker){
                if(aux.travel[k]>=1 && bottomFrame<0) bottomFrame=n;
                if(aux.pulse!=A::None){
                    PILOT_CHECK(aux.pulse==k && !fired && bottomFrame>=0);
                    PILOT_CHECK(n==bottomFrame);
                }
            }
            pulled|=motion>.001f && depth<0;
            pressed|=(start?ignition.travel[k]:aux.travel[k])==1;
            if(!start && !rocker) PILOT_CHECK(aux.pulse==A::None && aux.tagHand<0 && aux.autoHand<0 && aux.repairHand<0 && (aux.detachHand<0 || aux.detachHand==i));
            fired|=start?(slot==Ignition::Starter?ignition.powered:ignition.travel[k]==1):rocker?aux.pulse==k:aux.detachHand==i;    // the upper key of the panel: LEVER DETACH
            pilot.update(pair,draw);
            if(look && !start){
                Vec other=pilot.bone[3+5*(1-i)].at({-s*.586532f,.065954f,-.074236f});
                PILOT_CHECK(distance(other,Pilot::cuff(draw[1-i],1-i))<.00002f);
            }
            const auto& upper=pilot.bone[j];
            const auto& lower=pilot.bone[j+1];
            Vec shoulder=upper.at({s*.202785f,.476719f,-.049944f});
            Vec elbow=upper.at({s*.378035f,.283092f,-.084452f});
            Vec wrist=lower.at({s*.586532f,.065954f,-.074236f});
            // Centroid of 21 distal sleeve vertices, all 100% forearm.
            // The open glove surrounds this point at its wrist section.
            Vec rim=lower.at({s*.550959f,.090154f,-.067180f});
            Vec cuff=Pilot::cuff(draw[i],i);
            PILOT_CHECK(distance(rim,cuff)<.014f);
            PILOT_CHECK(distance(elbow,lower.at({s*.378035f,.283092f,-.084452f}))<.00002f);
            PILOT_CHECK(pilot.arms>=size && pilot.arms<=Pilot::armGive+.0001f);
            PILOT_CHECK(std::abs(distance(shoulder,elbow)-.277f*pilot.arm(i))<.00002f);
            PILOT_CHECK(std::abs(distance(elbow,wrist)-.306f*pilot.arm(i))<.00002f);
            PILOT_CHECK(dot(Pilot::unit(minus(wrist,elbow),{}),forward)>0);
            Vec plane=Pilot::unit(cross(minus(elbow,shoulder),minus(wrist,elbow)),{});
            PILOT_CHECK(dot(plane,plane)>.99f);
            Vec sleeve=Pilot::unit(lower.z,{});
            PILOT_CHECK(dot(cross(lower.x,lower.y),lower.z)>.99f*size*size*size);
            if(n){
                PILOT_CHECK(distance(lastElbow,elbow)<.016f && distance(lastRim,rim)<.012f);
                PILOT_CHECK(dot(lastPlane,plane)>.98f && dot(lastSleeve,sleeve)>.98f);
            }
            lastElbow=elbow;
            lastRim=rim;
            lastPlane=plane;
            lastSleeve=sleeve;
        }
        PILOT_CHECK(pulled && pressed && fired && !(start?ignition.hover[k]:aux.hover[k]));
    }
    return true;
}

inline bool pilotCases(){
    using namespace ac6;
    PILOT_CHECK(pilotSwitchCases());
    const float size=bodysize::scale();
    Seat seat;
    Pilot pilot;
    Levers levers;
    HandInput hands[2]{};
    GlovePose gloves[2]{};
    Pair pair{};
    auto locate=[&](Vec centre,Rot yaw=Rot{0,0,0,1}){
        XrView views[2]{};
        for(int i=0;i<2;++i){
            views[i].type=XR_TYPE_VIEW;
            views[i].pose={yaw,plus(centre,rotate(yaw,{i?.032f:-.032f,0,0}))};
            views[i].fov={-.85f,.85f,.85f,-.85f};
        }
        auto next=seat.locate(pair.time+1,{},views,1);
        if(!next) return false;
        pair=*next;
        return true;
    };
    auto grip=[&](Vec origin,Rot yaw=Rot{0,0,0,1}){
        for(int i=0;i<2;++i){
            auto& h=hands[i];
            h.tracked=h.oriented=true;
            h.rotation=yaw;
            h.position=plus(origin,rotate(yaw,Camera{}.fromXR(minus(grips[i],eyePoint))));
            h.pressure=1;
            h.click=i==1;
        }
    };
    // Read the shader's three float4 rows per bone, independently of Joint::at.
    std::array<float,144> rows{};
    auto point=[&](int joint,Vec p){
        auto row=[&](int k){
            auto r=rows.data()+joint*12+k*4;
            return r[0]*p.x+r[1]*p.y+r[2]*p.z+r[3];
        };
        return Vec{row(0),row(1),row(2)};
    };
    auto close=[](Vec a,Vec b){return Pilot::norm(minus(a,b))<.00002f;};
    bool stands=false;
    auto frame=[&](int visible,int held){
        levers.update(hands,pair);
        for(int i=0;i<2;++i){
            gloves[i].update(hands[i],pair.panel);
            if(levers.side[i].latched) gloves[i].onHandle(i,levers.side[i].axis,hands[i].click);
            PILOT_CHECK(gloves[i].visible==bool(visible&(1<<i)));
            PILOT_CHECK(levers.side[i].latched==bool(held&(1<<i)));
        }
        pilot.update(pair,gloves);
        pilot.palette(rows.data());
        for(float f:rows) PILOT_CHECK(std::isfinite(f));
        for(int i=0;i<2;++i){
            int j=2+5*i;
            float s=i?1.f:-1.f;
            Vec foot{s*.169634f,-.888631f,-.082694f},ankle=Pilot::ankle(i,Pilot::seated(pair.home,size).pedals,size);
            if(stands){ // the legs are straight, the soles hang over the pedals
                PILOT_CHECK(close(point(j+3,foot),point(j+4,foot)) && point(j+4,foot).y>=ankle.y-.0001f && Pilot::norm(minus(point(j+4,foot),ankle))<.30f);
                continue;
            }
            PILOT_CHECK(close(point(j+3,foot),ankle) && close(point(j+4,foot),ankle));
            // Heel, toe and outer edge must stay fixed, including foot rotation.
            for(Vec offset:{Vec{0,-.11f,-.07f},Vec{0,-.11f,.17f},Vec{.04f*s,-.11f,0}}){
                Vec pedal{offset.x,.634f*offset.y+.77333f*offset.z,-.77333f*offset.y+.634f*offset.z};
                PILOT_CHECK(close(point(j+4,plus(foot,offset)),plus(ankle,scale(pedal,size))));
            }
            Vec shoulder{s*.202785f,.476719f,-.049944f},elbow{s*.378035f,.283092f,-.084452f};
            Vec a=point(j,shoulder),b=point(j,elbow),c=point(j+1,{s*.586532f,.065954f,-.074236f});
            PILOT_CHECK(close(a,plus(point(1,shoulder),pilot.shouldered(i))) && close(b,point(j+1,elbow)));
            PILOT_CHECK(Pilot::norm(pilot.shrug)<=Pilot::shoulderGive*size+1e-5f && Pilot::norm(pilot.ahead[i])<=Pilot::shoulderOwn*size);
            const float arm=pilot.arm(i);
            PILOT_CHECK(pilot.arms>=size && pilot.arms<=Pilot::armGive+.0001f && pilot.stretch[i]>=1);
            if(held&(1<<i)) PILOT_CHECK(pilot.stretch[i]<1.01f && Pilot::norm(pilot.ahead[i])<1e-6f); // the levers have the body to themselves
            PILOT_CHECK(std::abs(Pilot::norm(minus(b,a))-.277f*arm)<.00002f);
            PILOT_CHECK(std::abs(Pilot::norm(minus(c,b))-.306f*arm)<.00002f);
            Vec goal=gloves[i].visible?Pilot::cuff(gloves[i],i):plus(Pilot::seated(pair.home,size).hips,scale({s*.271f,.046f,.138f},size)); // in the lap
            if(held&(1<<i)){
                PILOT_CHECK(gloves[i].grip==1 && gloves[i].actuator[3]==(hands[i].click?2.f:1.f));
                const auto& h=gloves[i].basis;
                PILOT_CHECK(close(goal,plus(h.position,scale(plus(scale(h.right,s*.010f),scale(h.forward,-.048f)),size))));
                PILOT_CHECK(close(c,goal));
            }else{
                Vec delta=minus(goal,a);
                // On release near a panel the solver blends toward the
                // sleeve ring even before a switch has captured the finger.
                float inset=Pilot::tuckIn(size,arm)*Pilot::pointing(gloves[i],i);
                Vec end=minus(c,scale(Pilot::unit(minus(c,b),{}),inset));
                PILOT_CHECK(Pilot::norm(delta)<=.583f*arm-.001f-inset || arm*.583f>1.09f); // never short of the hand (BACKLOG 138)
                float d=std::clamp(Pilot::norm(delta),std::abs(.029f*arm-inset)+.001f,.583f*arm-.001f-inset);
                PILOT_CHECK(close(end,plus(a,scale(Pilot::unit(delta,{0,0,1}),d))));
            }
        }
        return true;
    };

    PILOT_CHECK(locate({}));
    grip({});
    PILOT_CHECK(frame(3,3));
    auto neutral=rows;
    Vec hip=point(0,{}),neck=point(1,{0,.52f,0});
    for(float rise:{.06f,.12f,.24f}){
        PILOT_CHECK(locate({0,rise,0}) && frame(3,3));
        float lift=point(0,{}).y-hip.y;
        // The back first, then the hips: 54, 66 and 74 percent of the head.
        PILOT_CHECK(std::abs(lift-.85f*rise*rise/(rise+.035f))<.00002f);
        PILOT_CHECK(point(1,{0,.52f,0}).y-neck.y>lift);
    }
    // Out of the seat, now that the cabin lets the head go there: the body comes along, the neck is no more than 10 cm longer.
    stands=true;
    PILOT_CHECK(locate({0,.50f,0}) && frame(3,3));
    stands=false;
    const float rose=pair.eye[0].cabin.position.y-pair.home.y;
    PILOT_CHECK(rose>.40f && point(0,{}).y-hip.y>rose-.10f && point(1,{0,.52f,0}).y-neck.y>rose-.10f);
    PILOT_CHECK(locate({0,-.24f,0}) && frame(3,3));
    PILOT_CHECK(close(point(0,{}),hip) && point(1,{0,.52f,0}).y<neck.y);

    // Both levers at the forward outer stops. Leaning back can exhaust both
    // arms at once. Turning and leaning sideways exhausts just the far arm.
    for(int i=0;i<2;++i){
        hands[i].position.x+=i?.08f:-.08f;
        hands[i].position.z-=.08f;
    }
    PILOT_CHECK(locate({0,0,.15f}) && frame(3,3));
    PILOT_CHECK(std::abs(point(1,{0,.52f,0}).x)<.00002f);
    for(float side:{-1.f,1.f}){
        PILOT_CHECK(locate({side*.28f,0,0},{0,side*.6f,0,.8f}) && frame(3,3));
        // The eyes are 8.5 cm ahead of the neck, and a turn of the head swings them.
        const float x=side*.96f*.085f,z=(.28f-1)*.085f;
        PILOT_CHECK(close(point(0,{}),plus(hip,{.18f*(side*.28f+x),0,-.12f*z})));
    }
    // Keep one lever pinned while the other hand disappears. Loss must
    // discard the old cuff goal, including the previous click state.
    hands[1].tracked=false;
    PILOT_CHECK(frame(1,1));
    PILOT_CHECK(gloves[1].actuator[3]==0);
    hands[0].tracked=false;
    PILOT_CHECK(locate({}) && frame(0,0));
    grip({});
    PILOT_CHECK(frame(3,0)); // Returning with pressure held cannot re-latch.
    for(auto& h:hands) h.pressure=0;
    PILOT_CHECK(frame(3,0));
    // Free hands far ahead: the hips stay on the seat, and the chest comes 3 cm along at the shoulders, straight ahead and no more (its
    // open collar has to stay behind the chin). `arms` and `shrug` are for the levers: here each arm has a length of its own.
    for(int i=0;i<2;++i) hands[i].position={i?.74f:-.74f,0,-.85f};
    PILOT_CHECK(frame(3,0));
    for(int k=0;k<12;++k) PILOT_CHECK(std::abs(rows[k]-neutral[k])<.00002f);
    for(float y:{0.f,.476719f}){
        const Vec now=point(1,{0,y,0}),was{neutral[13]*y+neutral[15],neutral[17]*y+neutral[19],neutral[21]*y+neutral[23]};
        PILOT_CHECK(std::abs(now.x-was.x)<.00002f && std::abs(now.y-was.y)<.00002f && now.z>was.z-.00002f && now.z<was.z+(y>0?Pilot::chestGive:0.f)+.00002f);
    }
    PILOT_CHECK(pilot.arms==size && Pilot::norm(pilot.shrug)<1e-6f);

    // Translate and rotate the tracking origin. A fresh grip after release
    // must reproduce every neutral palette row in cabin space.
    Vec origin{.76f,1.52f,-.33f};
    Rot yaw{0,.6f,0,.8f};
    stands=true;
    PILOT_CHECK(locate(origin,yaw) && frame(3,0));
    stands=false;
    seat.recenter();
    levers.clear();
    PILOT_CHECK(locate(origin,yaw));
    grip(origin,yaw);
    for(auto& h:hands) h.pressure=0;
    PILOT_CHECK(frame(3,0));
    for(auto& h:hands) h.pressure=1;
    PILOT_CHECK(frame(3,3));
    for(size_t k=0;k<rows.size();++k) PILOT_CHECK(std::abs(rows[k]-neutral[k])<.00002f);
    return true;
}

#undef PILOT_CHECK
