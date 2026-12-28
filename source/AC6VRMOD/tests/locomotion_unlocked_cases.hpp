// CPU only, synthetic actor/control revisions. No display or input service.
namespace unlocked_test {
namespace ai=ac6::actor_identity;
using namespace ac6::locomotion;
constexpr float pi=std::numbers::pi_v<float>;
struct Scene {
    ai::Revision rev{8,1,100};
    Step stamp{8,1,21};
    ai::Actor rows[2]{{rev,21,72,700},{rev,22,73,700,21,ai::Relation::hostile}};
    ai::Snapshot roster{{rev,72,21},rows,{rev,21,0,ai::State::released}};
    ResolvedControls input{rev,72,{stamp,1,0},{stamp,0,1},SteeringRule::faceTravel,AssistSetting::off,true};
    Command native{stamp,{1,0},{1,0}};
    void advance(unsigned index,float x,float z,float aim){
        rev.update=stamp.update=index;
        rev.ticket=100+index;
        rows[0].revision=rows[1].revision=roster.local.revision=roster.fcs.revision=input.revision=rev;
        const Plane f{std::sin(aim),std::cos(aim)};
        input.movement={stamp,x,z};input.sight={stamp,f.x,f.z};
        const float gain=1/std::max(1.f,std::hypot(x,z));
        Plane travel{(x*f.z+z*f.x)*gain,(z*f.z-x*f.x)*gain};
        native={stamp,travel,travel,Facing::native};
    }
    bool apply(Mode mode=Mode::walking,bool enabled=true,bool authority=true,ResolveV1 resolver=resolve){
        return faceUnlocked(resolver,rev,roster,input,mode,enabled,authority,native)==FacingResult::independent;
    }
};
struct Motor {
    float yaw{};
    Plane pos{};
    void step(Command c,float dt){
        pos.x+=c.travel.x*dt;pos.z+=c.travel.z*dt;
        if(std::hypot(c.front.x,c.front.z)<.001f)return;
        const float goal=std::atan2(c.front.x,c.front.z);
        // A bounded mock turn, not an assumed AC6 rate.
        const float diff=std::remainder(goal-yaw,2*pi);
        yaw=std::remainder(yaw+std::clamp(diff,-3*dt,3*dt),2*pi);
    }
};
inline Result invalidFront(const Local*,const Movement*,const Aim*,Command* out)noexcept{
    out->facing=Facing::independent;
    out->front={1,0};
    return Result::applied;
}
inline bool refusal(unsigned i){
    Scene s;
    auto mode=Mode::walking;
    ResolveV1 solver=resolve;
    switch(i){
    case 0: s.input.mappingConfirmed=false;break;
    case 1: ++s.input.controller;break;
    case 2: ++s.input.revision.ticket;break;
    case 3: s.input.steering=SteeringRule::scripted;break;
    case 4: s.input.steering=SteeringRule::faceSight;break;
    case 5: s.input.steering=SteeringRule::unknown;break;
    case 6: s.input.assist=AssistSetting::unknown;break;
    case 7: s.input.assist=AssistSetting::on;break;
    case 8: s.roster.fcs={s.rev,21,22,ai::State::locked};break;
    case 9: s.roster.fcs.state=ai::State::unknown;break;
    case 10: s.roster.fcs.target=22;break;
    case 11: ++s.roster.fcs.source;break;
    case 12: ++s.roster.fcs.revision.update;break;
    case 13: s.rows[1].controller=72;break;
    case 14: s.input.sight.x=NAN;break;
    case 15: ++s.input.sight.stamp.update;break;
    case 16: ++s.input.movement.stamp.generation;break;
    case 17: ++s.native.stamp.actor;break;
    case 18: s.native.travel.x=-1;break;
    case 19: s.native.travel.x=.9f;break;
    case 20: s.native.facing=Facing::independent;break;
    case 21: mode=Mode::paused;break;
    case 22: mode=Mode::staggered;break;
    case 23: mode=Mode::menu;break;
    case 24: solver=nullptr;break;
    case 25: solver=invalidFront;break;
    case 26: s.input.movement.right=1.01f;break;
    case 27: s.input.sight.z=0;break;
    case 28: case 29: break;
    case 30: s.native.front={0,1};break;
    case 31: s.native.front={0,0};break;
    case 32: s.native.front.x=std::numeric_limits<float>::infinity();break;
    default:return false;
    }
    const auto old=s.native;
    return !s.apply(mode,i!=28,i!=29,solver) && old==s.native;
}
}
inline bool unlockedCases(){
    using namespace unlocked_test;
    for(unsigned i=0;i<33;++i)if(!refusal(i))return false;
    unsigned n=0;
    for(auto hz:{30u,60u,90u,120u,144u})
    for(auto mode:{Mode::walking,Mode::boosting,Mode::airborne})
    for(float side:{-1.f,1.f}){
        Scene s;
        Motor baseline{2.9f},unlocked{2.9f};
        for(unsigned i=1;i<=4*hz;++i){
            const float dt=1.f/hz;
            const float aim=2.9f+.35f*i*dt;
            s.advance(i,i<=2*hz?side:-side,0,aim);
            const auto old=s.native;
            baseline.step(old,dt);
            if(!s.apply(mode) || s.native.travel!=old.travel || s.apply(mode))return false;
            unlocked.step(s.native,dt);
            if(unlocked.pos!=baseline.pos || std::abs(std::remainder(unlocked.yaw-aim,2*pi))>.001f)return false;
            ++n;
        }
        if(std::abs(std::abs(std::remainder(baseline.yaw-unlocked.yaw,2*pi))-pi/2)>.001f)return false;
        // Return to a native lock, then an incomplete release, then a
        // confirmed release. No previous target survives a new command.
        for(int transition=0;transition<3;++transition){
            s.advance(4*hz+1+transition,.35f,.4f,.5f);
            s.roster.fcs.state=transition==0?ai::State::locked:transition==1?ai::State::unknown:ai::State::released;
            s.roster.fcs.target=transition==0?22:0;
            s.native.travel.x+=.000001f;
            const auto old=s.native;
            if(s.apply(mode)!=(transition==2) || old.travel!=s.native.travel ||
               (transition!=2 && old!=s.native))return false;
        }
    }
    std::printf("PASS %u rate-limited unlocked motor updates, 33 denials, 90 lock transitions, native travel unchanged\n",n);
    return true;
}
