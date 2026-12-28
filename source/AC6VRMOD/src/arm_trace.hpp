#pragma once
#include "pilot.hpp"
#include <atomic>

namespace ac6::armtrace {
using Time=std::int64_t; // monotonic nanoseconds, once per stereo pair
// Radians, relative to the chest: the upper arm's swing away from hanging straight
// down as one rotation vector (outward part, forward part), then the inward turn
// of the forearm about the upper arm, then the elbow flexion. A hanging arm is the
// usual rest pose, of a pilot and of an AC, so it must not be a pole.
using Angles=std::array<float,4>;
constexpr float pi=3.141592654f;
// The AC's arm is 0.3 s behind the hand in all: this wait, the smoothing and a frame or two.
// (A wait of 0.3 s gave 0.40 to 0.41 s in the game.)
constexpr Time delay=200'000'000, gap=100'000'000;
// 360 degrees/s total joint travel per arm. Reaching out is 100 to 400 for a pilot's arm, a sudden swing up to 700: only there
// the AC's arm falls behind for a moment. (120 until 42l: a raised arm came to its end 0.9 to 1.3 s after the hand.)
constexpr float speed=2.0f*pi;
constexpr float smoothing=.075f; // seconds behind an even movement
constexpr float deadband=.35f*pi/180;
constexpr unsigned left=1,right=2,both=3;

// A live pose and the original travel limits of THIS equipped arm, in the
// convention above. No guessed range if the binding is unknown or has changed.
struct Rig {
    std::uint64_t binding{};
    Angles low{},high{},current{};
    Angles (*shape)(const Angles&) noexcept=nullptr; // what the four allow each other, for a target inside low..high
    bool valid() const {
        if(!binding) return false;
        for(unsigned i=0;i<4;++i)
            if(!(low[i]>=-pi && low[i]<=current[i] && current[i]<=high[i] && high[i]<=pi))
                return false;
        return true;
    }
};
using Rigs=std::array<Rig,2>;
struct Frame {
    unsigned enabled{},driven{}; // switches stay enabled through tracking loss
    std::array<Angles,2> arm{};
    bool noncombat() const {return (enabled&both)!=0;}
};

// The arm as two unit directions in {outward, up, forward} of the chest. The same
// numbers for a left and a right arm, a pilot and an AC.
struct Directions {Vec upper,fore;};
namespace detail {
// Turn v by the swing that takes "down" to the upper arm (or back again).
inline Vec swing(Vec v,float outward,float forward,bool undo=false){
    const float angle=std::hypot(outward,forward);
    if(!(angle>1.e-6f)) return v;
    const Vec axis{-forward/angle,0,outward/angle}; // down x (outward,0,forward)
    const float c=std::cos(angle),s=undo?-std::sin(angle):std::sin(angle);
    return plus(plus(scale(v,c),scale(cross(axis,v),s)),scale(axis,dot(axis,v)*(1-c)));
}
}
inline Directions directions(const Angles& a){
    const Vec bend{-std::sin(a[2]),0,std::cos(a[2])}; // where a hanging forearm goes
    const Vec fore=plus(scale({0,-1,0},std::cos(a[3])),scale(bend,std::sin(a[3])));
    return {detail::swing({0,-1,0},a[0],a[1]),detail::swing(fore,a[0],a[1])};
}
// Straight up is the only pole of the swing, a straight elbow defines no twist.
// Keep the previous value across both.
inline std::optional<Angles> anglesOf(const Directions& arm,const Angles& previous){
    const Vec a=arm.upper,b=arm.fore;
    if(!(dot(a,a)>.99f && dot(a,a)<1.01f && dot(b,b)>.99f && dot(b,b)<1.01f)) return {};
    const float flat=std::hypot(a.x,a.z),angle=std::atan2(flat,-a.y);
    Angles out{previous[0],previous[1],previous[2],std::acos(std::clamp(dot(a,b),-1.f,1.f))};
    if(a.y<0 || flat>.025f){
        out[0]=flat>1.e-6f?a.x/flat*angle:0;
        out[1]=flat>1.e-6f?a.z/flat*angle:0;
    }
    if(std::sin(out[3])>.04f){
        const Vec hanging=detail::swing(b,out[0],out[1],true);
        out[2]=std::atan2(-hanging.x,hanging.z);
    }
    return out;
}

// Read the resolved human IK chain in the axes of the seat: the AC's arms point where the pilot's do. (Until 42c in those of
// the pilot's chest. That one leans back by 19 degrees with the seat and turns with the head: a hand held straight ahead
// sent the AC's arm 19 degrees below it, and a look to the side moved the arms.) The AC keeps
// its own bind lengths, hands and fingers. `tilt`: how far the seat is pitched up
// against the AC's torso, radians (body::pitched). The pilot sits in the seat, the
// AC's arms hang on the torso: without it they point lower than the hands by as much.
inline std::optional<Angles> pilotAngles(const Pilot& pilot,unsigned side,Angles previous,float tilt=0){
    if(side>1) return {};
    const auto& chest=pilot.bone[1];
    const float sign=side?1.f:-1.f;
    if(!std::isfinite(tilt)) tilt=0;
    const float c=std::cos(tilt),s=std::sin(tilt);
    const unsigned j=2+side*5;
    Vec root=chest.at({sign*.202785f,.476719f,-.049944f});
    Vec elbow=pilot.bone[j].at({sign*.378035f,.283092f,-.084452f});
    Vec wrist=pilot.bone[j+1].at({sign*.586532f,.065954f,-.074236f});
    auto local=[&](Vec v){
        v=Pilot::unit(v,{});
        return Vec{sign*v.x,v.y*c+v.z*s,v.z*c-v.y*s};
    };
    return anglesOf({local(minus(elbow,root)),local(minus(wrist,elbow))},previous);
}

namespace detail {
inline bool valid(const Angles& a){
    for(float v:a) if(!(std::abs(v)<=pi)) return false;
    return true;
}
// The pose of this rig that is nearest to a wanted one.
inline Angles allowed(Angles target,const Rig& rig){
    for(unsigned i=0;i<4;++i) target[i]=std::clamp(target[i],rig.low[i],rig.high[i]);
    if(rig.shape) target=rig.shape(target);
    for(unsigned i=0;i<4;++i) target[i]=std::clamp(target[i],rig.low[i],rig.high[i]);
    return target;
}
inline float travel(const Angles& a,const Angles& b){
    float sum=0;
    for(unsigned i=0;i<4;++i) sum+=std::abs(a[i]-b[i]);
    return sum;
}
// Straight to a pose that another PC has smoothed already.
// Constrain the whole chain, so simultaneous motion on four axes cannot
// multiply the speed budget. Keep every intermediate pose inside the rig.
inline void approach(Angles& pose,Angles target,const Rig& rig,Time dt){
    target=allowed(target,rig);
    for(unsigned i=0;i<4;++i) pose[i]=std::clamp(pose[i],rig.low[i],rig.high[i]);
    const float total=travel(target,pose);
    if(!(total>0 && dt>0)) return;
    const float factor=std::min(1.f,speed*float(dt)*1.e-9f/total);
    for(unsigned i=0;i<4;++i)
        pose[i]=std::clamp(pose[i]+(target[i]-pose[i])*factor,rig.low[i],rig.high[i]);
}
// The own arm, after the hand. It has weight: a critically damped spring, so it speeds up and slows down and does not swing past a hand
// that has stopped. The same budget for the whole chain: a target farther away than that pulls no harder.
// Straight from one pose to another the elbow could stretch while the arm is still drawn back, through the armour of the shoulder:
// every pose on the way is one the rig allows, and the arm slides along that edge.
inline void follow(Angles& pose,Angles& rate,Angles target,const Rig& rig,Time dt){
    target=allowed(target,rig);
    Angles delta{};
    float total=0;
    for(unsigned i=0;i<4;++i){
        pose[i]=std::clamp(pose[i],rig.low[i],rig.high[i]);
        const float d=target[i]-pose[i];
        delta[i]=std::abs(d)<=deadband?0:d;
        total+=std::abs(delta[i]);
    }
    if(!(dt>0)) return;
    const float seconds=float(dt)*1.e-9f,stiff=2/smoothing,decay=std::exp(-stiff*seconds);
    const float part=total>speed*smoothing?speed*smoothing/total:1.f;
    const Angles before=pose;
    for(unsigned i=0;i<4;++i){
        const float x=-delta[i]*part,pull=rate[i]+stiff*x;
        pose[i]+=(x+pull*seconds)*decay-x;
        rate[i]=(rate[i]-stiff*pull*seconds)*decay;
    }
    const Angles inside=allowed(pose,rig);
    const float moved=travel(inside,before),within=moved>speed*seconds?speed*seconds/moved:1.f;
    for(unsigned i=0;i<4;++i){
        const float next=before[i]+(inside[i]-before[i])*within;
        if(std::abs(next-pose[i])>1.e-6f) rate[i]=(next-before[i])/seconds;
        pose[i]=std::clamp(next,rig.low[i],rig.high[i]);
    }
}
}

// For the log: the fastest the pilot's hands and the AC's arms were since it was read, radians/s of all joints of an arm.
struct Pace {
    std::atomic<float> hand{},arm{};
    static void most(std::atomic<float>& kept,float v){if(v>kept.load(std::memory_order_relaxed)) kept.store(v,std::memory_order_relaxed);}
};
inline Pace& pace(){static Pace p;return p;}

class Trace {
    struct Arm {
        struct Sample {Time time;Angles pose;};
        std::array<Sample,128> history{}; // more than the wait at 360 Hz
        unsigned head{},size{};
        Time last{};
        std::uint64_t binding{};
        Angles out{},rate{},prior{};
        bool driving{};
        void reset(){head=size=0;last=0;binding=0;driving=false;rate={};}
        bool push(Time now,Angles raw,const Rig& rig){
            if(!detail::valid(raw)){reset();return false;}
            if(last && now==last) return driving;
            if(size==history.size()) reset();
            prior=raw;
            binding=rig.binding;
            history[(head+size++)%history.size()]={now,raw};
            Time dt=last?now-last:0;
            last=now;
            const Time cutoff=now-delay;
            if(history[head].time>cutoff) return false;
            while(size>1 && history[(head+1)%history.size()].time<=cutoff){
                head=(head+1)%unsigned(history.size());
                --size;
            }
            // Sample-and-hold: never use a pose younger than the wait.
            if(!driving){out=rig.current;driving=true;}
            detail::follow(out,rate,history[head].pose,rig,dt);
            Pace::most(pace().hand,detail::travel(detail::allowed(raw,rig),detail::allowed(history[head].pose,rig))/(float(now-history[head].time)*1.e-9f));
            Pace::most(pace().arm,detail::travel(rate,{}));
            return true;
        }
    };
    std::array<Arm,2> arms{};
public:
    void reset(){for(auto& arm:arms) arm.reset();}
    using Targets=std::array<std::optional<Angles>,2>;
    Frame update(Time now,unsigned enabled,const Rigs& rigs,const Targets& target){
        Frame result{enabled&both};
        for(unsigned i=0;i<2;++i){
            auto& a=arms[i];
            if(!(enabled&(1u<<i)) || now<=0 || !target[i] || !rigs[i].valid()){
                a.reset();
                continue;
            }
            if(a.binding!=rigs[i].binding || now<a.last || now-a.last>gap) a.reset();
            if(a.push(now,*target[i],rigs[i])){
                result.driven|=1u<<i;
                result.arm[i]=a.out;
            }
        }
        return result;
    }
    Frame track(Time now,unsigned enabled,const Rigs& rigs,const Pilot& pilot,
                const GlovePose (&gloves)[2],float tilt=0){
        Targets target{};
        for(unsigned i=0;i<2;++i){
            const auto& a=arms[i];
            if((enabled&(1u<<i)) && gloves[i].visible && gloves[i].basis.usable()){
                bool continuous=now>=a.last && now-a.last<=gap && a.binding==rigs[i].binding;
                target[i]=pilotAngles(pilot,i,continuous?a.prior:rigs[i].current,tilt);
            }
        }
        return update(now,enabled,rigs,target);
    }
    // With the cabin drawn leaning under a pilot who looks level (PITCH LOCK, view_level.hpp) the drawn hands lean against his body as well. The AC's arms go by a
    // body that sits upright and by the hands as they are measured there: whatever the cabin does, a hand that keeps still gives the same arm.
    Frame track(Time now,unsigned enabled,const Rigs& rigs,const Pilot& pilot,const GlovePose (&gloves)[2],float tilt,const HandInput (&hands)[2],const Pair& pair){
        if(!pair.tilted() || !(enabled&both)) return track(now,enabled,rigs,pilot,gloves,tilt);
        Pilot level=pilot;
        GlovePose own[2]{gloves[0],gloves[1]};
        for(int i=0;i<2;++i) if((enabled&(1u<<i)) && own[i].visible) own[i].update(hands[i],pair.anchor());
        level.update(pair,own,0,true);
        return track(now,enabled,rigs,level,own,tilt);
    }
};
} // namespace ac6::armtrace
