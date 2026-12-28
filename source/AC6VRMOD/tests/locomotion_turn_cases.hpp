#pragma once
#include "locomotion_turn.hpp"
#include "locomotion_steam.hpp"
#include "pad.hpp"
#include <cstdio>
#include <cstring>
#include <numbers>

namespace turn_test {
using namespace ac6::locomotion;
namespace ai=ac6::actor_identity;
namespace steam=ac6::menu::steam;
inline Plane forward(float yaw){return {std::sin(yaw),std::cos(yaw)};}
inline unsigned calls{};
inline Result counted(const Local* l,const Movement* m,const Aim* a,Command* c) noexcept {
    ++calls;
    return resolve(l,m,a,c);
}
struct Sample {
    ai::Revision now{11,8,350};
    Step key{11,8,41};
    ai::Actor rows[2]{{now,41,99,700},{now,51,88,700,41,ai::Relation::hostile}};
    ai::Snapshot roster{{now,99,41},rows,{now,41,0,ai::State::released}};
    MotorState drive{now,{key,{0,1},TranslationBasis::world},Mode::walking,DrivePhase::stopped,SteeringRule::faceTravel};
    SolvedSight ray{now,41,{1,0,0},AssistSetting::off,{}};
    AcceptedMove input{roster.local,Movement{key,0,0},true};
    Command motor{key,{},{0,1}};
    auto apply(){
        return steerUnlocked(counted,now,roster,input,ray,drive,true,true,motor);
    }
};
inline bool boundaryChecks(){
    for(unsigned fault=0;fault<24;++fault){
        Sample s;
        switch(fault){
        case 0: s.drive.phase=DrivePhase::unknown;break;
        case 1: s.drive.phase=DrivePhase::coasting;break;
        case 2: s.drive.phase=DrivePhase::committed;break;
        case 3: s.drive.phase=DrivePhase::directed;break;
        case 4: s.drive.mode=Mode::airborne;break;
        case 5: s.drive.mode=Mode::boosting;break;
        case 6: s.input.value.reset();break;
        case 7: s.input.value->right=.000001f;break;
        case 8: s.motor.travel.z=.000001f;break;
        case 9: s.motor.front={};break;
        case 10: ++s.input.owner.revision.ticket;break;
        case 11: ++s.ray.revision.ticket;break;
        case 12: ++s.drive.revision.ticket;break;
        case 13: s.input.owner.actor=51;break;
        case 14: s.ray.source=51;break;
        case 15: s.drive.root.stamp.actor=51;break;
        case 16: s.drive.root.translation=TranslationBasis::machine;break;
        case 17: s.drive.root.front={};break;
        case 18: s.ray.worldRay={0,1,0};break;
        case 19: s.ray.worldRay={.00001f,-1,0};s.ray.poleYaw=Plane{.1f,0};break;
        case 20: s.ray.worldRay={0,0,0};s.ray.poleYaw=Plane{1,0};break;
        case 21: s.ray.worldRay={1,NAN,0};break;
        case 22: s.ray.worldRay={0,0,1000};break;
        case 23: s.drive.root.translation=TranslationBasis::unknown;break;
        }
        auto prior=s.motor;
        calls=0;
        if(s.apply() || calls || s.motor!=prior) return false;
    }
    // At vertical aim, use the explicit yaw but leave the 180-degree turn
    // direction to the motor. A previous yaw must not survive a missing one.
    for(float y:{-1.f,1.f}){
        Sample s;
        s.ray.worldRay={0,y,0};
        s.ray.poleYaw=Plane{0,-1};
        auto plan=s.apply();
        if(!plan || plan->yawError || s.motor.front!=Plane{0,-1} || s.motor.travel!=Plane{}) return false;
    }
    return true;
}

// A single local machine, no enemy. Thumb press, held and released must
// not determine the FCS setting or interrupt the current sight request.
inline bool targetless(){
    for(auto setting:{AssistSetting::off,AssistSetting::on}){
        for(bool steamPath:{false,true}){
            unsigned tick=0;
            for(bool thumb:{false,true,true,false}){
                Sample s;
                s.now.update=s.key.update=++tick;
                s.now.ticket=500+tick;
                s.rows[0].revision=s.roster.local.revision=s.roster.fcs.revision=s.now;
                s.roster.actors=s.roster.actors.first(1);
                s.drive.revision=s.ray.revision=s.now;
                s.drive.root.stamp=s.motor.stamp=s.key;
                s.ray.assist=setting;
                // Change the requested heading even with the stick centred.
                const Plane aim=tick%2?Plane{1,0}:Plane{0,1};
                s.ray.worldRay={aim.x,0,aim.z};
                const int side=tick==2?-1:tick==4?1:0;
                if(side){
                    s.drive.phase=DrivePhase::directed;
                    s.motor.travel=s.motor.front={float(side),0};
                }
                XINPUT_GAMEPAD pad{};
                pad.sThumbLX=static_cast<short>(32767*side);
                if(thumb)pad.wButtons=XINPUT_GAMEPAD_RIGHT_THUMB;
                steam::Sample buttons{};
                buttons.sticks[0]={6,float(side),0,1};
                buttons.buttons[0]={static_cast<uint8_t>(thumb),1};
                const auto control=steamPath?steamMovement(s.key,steam::Ok,buttons,0):
                                            ac6::padMovement(s.key,pad,0);
                s.input={s.roster.local,control,true};
                const auto prior=s.motor;
                calls=0;
                const auto plan=s.apply();
                if(!plan || calls!=1 || plan->worldFront!=aim || s.motor.front!=aim ||
                   s.motor.travel!=prior.travel || s.motor.facing!=Facing::independent ||
                   s.roster.fcs.target || s.roster.fcs.state!=ai::State::released ||
                   s.ray.assist!=setting || bool(pad.wButtons&XINPUT_GAMEPAD_RIGHT_THUMB)!=thumb ||
                   bool(buttons.buttons[0].state)!=thumb){
                    std::printf("targetless request failed: assist=%d thumb=%d side=%d steam=%d\n",
                                int(setting),int(thumb),side,int(steamPath));
                    return false;
                }
            }
        }
    }
    for(unsigned i=0;i<7;++i){
        Sample s;
        s.ray.assist=AssistSetting::on;
        switch(i){
        case 0:s.roster.fcs.state=ai::State::unknown;break;
        case 1:s.roster.fcs={s.now,41,51,ai::State::locked};break;
        case 2:s.roster.fcs.target=51;break;
        case 3:s.drive.rule=SteeringRule::faceSight;break;
        case 4:s.drive.phase=DrivePhase::committed;break;
        case 5:s.ray.assist=static_cast<AssistSetting>(99);break;
        case 6:++s.roster.fcs.revision.ticket;break;
        }
        const auto prior=s.motor;
        calls=0;
        if(s.apply() || calls || s.motor!=prior)return false;
    }
    return true;
}
struct Stage {
    Mode mode;
    DrivePhase phase;
    short axis;
    bool accepted;
    ai::State lock=ai::State::released;
    AssistSetting assist=AssistSetting::off;
};
inline bool cases(){
    if(!boundaryChecks() || !targetless()) return false;
    using P=DrivePhase;
    constexpr Stage script[]={
        {Mode::walking,P::stopped,900,true}, // inside the native radial dead zone
        {Mode::walking,P::directed,-19000,true},
        {Mode::boosting,P::directed,26000,true},
        {Mode::boosting,P::committed,26000,false},
        {Mode::airborne,P::committed,-24000,false},
        {Mode::airborne,P::coasting,0,false},
        {Mode::airborne,P::directed,-22500,true},
        {Mode::airborne,P::directed,-22500,false,ai::State::locked},
        {Mode::airborne,P::directed,-22500,false,ai::State::unknown},
        {Mode::airborne,P::directed,-22500,false,ai::State::released,AssistSetting::unknown},
        {Mode::airborne,P::directed,-22500,true,ai::State::released,AssistSetting::on},
        {Mode::airborne,P::directed,-22500,true},
        {Mode::walking,P::coasting,0,false},
        {Mode::walking,P::stopped,0,true}
    };
    constexpr float dt=1.f/60,pi=std::numbers::pi_v<float>;
    unsigned turns=0,bypass=0,stopped=0;
    for(bool fromSteam:{false,true}){
        unsigned tick=0;
        float yaw=2.4f;
        ac6::Vec actual{},reference{};
        for(const auto& stage:script)for(int i=0;i<24;++i){
            Sample s;
            s.now.update=s.key.update=++tick;
            s.now.ticket=100+tick;
            s.roster.local.revision=s.rows[0].revision=s.rows[1].revision=s.now;
            s.roster.fcs={s.now,41,stage.lock==ai::State::locked?51u:0u,stage.lock};
            const float goal=2.95f+.008f*tick;
            const auto look=forward(goal),body=forward(yaw);
            const float pitch=(i%2?.95f:-.95f);
            s.ray={s.now,41,{look.x*std::cos(pitch),std::sin(pitch),look.z*std::cos(pitch)},stage.assist,{}};
            s.drive={s.now,{s.key,body,TranslationBasis::world},stage.mode,stage.phase,SteeringRule::faceTravel};
            const float x=float(stage.axis)/32767.f;
            XINPUT_GAMEPAD pad{XINPUT_GAMEPAD_X,0,0,stage.axis,0,22144,-1001};
            steam::Sample axes{};axes.sticks[0]={6,x,0,1};axes.sticks[1]={6,-.6f,.4f,1};
            axes.buttons[6]={1,1};
            const auto saved=axes;
            const auto savedPad=pad;
            auto m=fromSteam?steamMovement(s.key,steam::Ok,axes,.2f):ac6::padMovement(s.key,pad,.2f);
            if(!m)return false;
            s.input={s.roster.local,m,true};
            const float lateral=std::copysign(std::max(0.f,(std::abs(x)-.2f)/.8f),x);
            const Plane travel{look.z*lateral,-look.x*lateral};
            const Plane nativeTarget=lateral==0?body:Plane{travel.x/std::abs(lateral),travel.z/std::abs(lateral)};
            s.motor={s.key,travel,nativeTarget};
            const auto prior=s.motor;
            calls=0;
            const auto plan=s.apply();
            if(bool(plan)!=stage.accepted || calls!=unsigned(stage.accepted) ||
               std::memcmp(&axes,&saved,sizeof(axes)) || std::memcmp(&pad,&savedPad,sizeof(pad)) ||
               s.motor.travel!=prior.travel)return false;
            if(plan){
                ++turns;
                if(!plan->yawError || plan->worldFront!=s.motor.front || plan->move!=prior.travel ||
                   std::abs(std::remainder(goal-yaw,2*pi)-*plan->yawError)>2.e-5f ||
                   std::hypot(s.motor.front.x-look.x,s.motor.front.z-look.z)>1.e-5f)return false;
                if(stage.phase==P::stopped)++stopped;
            }else{
                ++bypass;
                if(s.motor!=prior)return false;
            }
            // Feed the world target, never the error as a synthetic input.
            // The mock supplies separate limits, vertical travel and drift.
            const float rate=stage.mode==Mode::airborne?3.f:stage.mode==Mode::boosting?4.f:5.f;
            const float turn=std::remainder(std::atan2(s.motor.front.x,s.motor.front.z)-yaw,2*pi);
            yaw=std::remainder(yaw+std::clamp(turn,-rate*dt,rate*dt),2*pi);
            if(i==23 && plan && stage.mode==Mode::walking && stage.phase==P::stopped &&
               std::abs(std::remainder(goal-yaw,2*pi))>.0001f)return false;
            const auto old=actual;
            auto integrate=[&](ac6::Vec& v,Plane move){
                const float gain=stage.mode==Mode::boosting?9.f:4.f;
                v.x+=dt*(gain*move.x+(stage.phase==P::coasting?.55f:0.f));
                v.y+=dt*(stage.mode==Mode::airborne?(i<12?1.f:-1.f):0.f);
                v.z+=dt*gain*move.z;
            };
            integrate(actual,s.motor.travel);integrate(reference,prior.travel);
            if(actual.x!=reference.x || actual.y!=reference.y || actual.z!=reference.z ||
               ((actual.x==old.x && actual.z==old.z)!=(stage.phase==P::stopped)))return false;
        }
    }
    std::printf("PASS 2 input paths x 14 phases: %u turns (%u stopped), %u native, 24 boundary denials, 2 vertical yaw cases, 23 targetless checks\n",
                turns,stopped,bypass);
    return turns==336 && stopped==96 && bypass==336;
}
} // namespace turn_test
