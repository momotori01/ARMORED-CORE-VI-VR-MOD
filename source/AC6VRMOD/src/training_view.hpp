#pragma once
#include <string_view>
#include "stereo.hpp"

// Short, opt-in, flat camera calibration on the stationary AC TEST start pad.
// Never enters BodyFeed or supplies a simulated owner, XR time or joint proof.
namespace ac6::trainingview {
inline bool closeTo(Vec a,Vec b,float limit){
    Vec d=minus(a,b);
    return finite(d) && dot(d,d)<=limit*limit;
}
inline bool native(const Camera& c,float fov){
    return c.usable() && closeTo(c.position,{0,12.8f,27.173f},.02f) &&
        closeTo(c.forward,{0,-.0174524f,-.999848f},.002f) &&
        closeTo(c.right,{-1,0,0},.002f) && std::abs(fov-.7853982f)<.001f;
}
inline bool atSeat(const Camera& c){
    return c.usable() && closeTo(c.position,{-.010f,7.260576f,.323f},.035f) &&
        closeTo(c.forward,{0,0,-1},.001f) && closeTo(c.up,{0,1,0},.001f);
}
// AC TEST ground strafe only. Share the short trial's 28 m lateral bound.
// 59236 F7887-F8155 stayed within 0.59 m of seat Z and 0.88 m of native camera X.
// Allow the actual yaw through reversals. Never infer it from stick or camera.
inline bool groundSeat(const Camera& c){
    return c.usable() && std::abs(c.position.x)<=28.f &&
        std::abs(c.position.y-7.260576f)<.035f && std::abs(c.position.z-.323f)<1.f &&
        closeTo(c.up,{0,1,0},.01f);
}
inline bool groundNative(const Camera& c,float fov,const Camera& seat){
    return c.usable() && std::abs(c.position.x)<=28.f && std::abs(c.position.x-seat.position.x)<2.f &&
        std::abs(c.position.y-12.8f)<.15f && std::abs(c.position.z-27.173f)<1.f &&
        closeTo(c.forward,{0,-.0174524f,-.999848f},.01f) &&
        closeTo(c.right,{-1,0,0},.01f) && std::abs(fov-.7853982f)<.001f;
}
inline bool matches(const Camera& c,const Camera& seat){
    return c.usable() && closeTo(c.position,seat.position,.0001f) &&
        closeTo(c.forward,seat.forward,.0001f) && closeTo(c.up,seat.up,.0001f);
}
// Fixed, measured starting pad comparison only. Never a tracked fallback.
// The stationary spawn pad and native camera share a small per-run Z
// translation. Never update this from an overridden or moving camera.
inline float padShift(float startZ){return startZ ? startZ-27.173f : 0.f;}
inline Camera mountTarget(float startZ=27.173f){
    return {{-1,0,0},{0,1,0},{0,0,-1},{-.007f,9.424f,.343f+padShift(startZ)}};
}
// Stationary AC TEST optical samples in world millimetres. Never change
// the physical reference used by the rig, pan and double-application checks.
inline constexpr unsigned referenceHeight=9424;
inline constexpr bool supportedHeight(unsigned h){
    return h==referenceHeight || h==9100 || h==9150 || h==9300 || h==9375;
}
inline constexpr unsigned comparisonHeight(std::wstring_view s){
    if(s.size()!=4) return 0;
    unsigned h=0;
    for(auto c:s){
        if(c<L'0' || c>L'9') return 0;
        h=h*10+unsigned(c-L'0');
    }
    return supportedHeight(h)?h:0;
}
inline Camera comparisonTarget(float z,unsigned h){
    auto result=mountTarget(z);
    result.position.y=float(h)/1000.f;
    return result;
}
// Only a stationary start may acquire a per-run native Z. Check the
// original horizontal/vertical tolerances, orientation and FOV independently.
inline bool mountNative(Camera c,float fov,float startZ){
    if(!(std::abs(startZ-27.173f)<=.030f && std::abs(c.position.z-27.173f)<=.030f &&
         std::abs(c.position.z-startZ)<=.001f))return false;
    c.position.z=27.173f;
    return native(c,fov);
}
// A low seat already includes the measured world translation. Shift only
// the comparison into the nominal pad frame, never the command itself.
inline bool lowAtPad(Camera c,float startZ){
    if(!(std::abs(startZ-27.173f)<=.030f))return false;
    c.position.z-=padShift(startZ);
    return atSeat(c);
}
// Opt-in native-view comparison. This receipt is issued at the existing
// write callback before the game stores its own position. It is NOT a seat write.
struct NativeReceipt {
    uint64_t source{};
    Camera original{},checkedSeat{};
    float fov{};
    bool confirmed(uint64_t frame,const Camera& read,float vertical,const Camera& seat)const {
        return source && frame && source==frame-1 && groundSeat(checkedSeat) && groundSeat(seat) &&
               groundNative(original,fov,checkedSeat) && groundNative(read,vertical,seat) &&
               matches(read,original) && closeTo(read.right,original.right,.0001f) &&
               std::abs(fov-vertical)<.00001f;
    }
};
struct Command {
    Camera seat{};
    uint64_t issued{},sourceFrame{};
    uint64_t movingUntil{}; // Zero preserves the original static trial.
    uint64_t mountUntil{};
    float mountNativeZ{};
    float lowNativeZ{}; // Acquisition or static writes only. Zero during motion.
    unsigned comparisonMm=referenceHeight;
    bool observeOnly{};
    bool allowed()const{
        if(observeOnly && (!movingUntil || mountUntil || !groundSeat(seat)))return false;
        if(mountUntil) return !lowNativeZ && !movingUntil && supportedHeight(comparisonMm) &&
            std::abs(mountNativeZ-27.173f)<=.030f && matches(seat,comparisonTarget(mountNativeZ,comparisonMm));
        if(comparisonMm!=referenceHeight || mountNativeZ!=0.f) return false;
        if(lowNativeZ) return lowAtPad(seat,lowNativeZ);
        return movingUntil?groundSeat(seat):atSeat(seat);
    }
    std::optional<Camera> take(uint64_t now,const Camera& original,float fov){
        const bool good=issued && sourceFrame && now>=issued && now-issued<=80 &&
            allowed() && (!mountUntil || now<mountUntil) &&
            (!movingUntil || now<movingUntil) &&
            (lowNativeZ ? mountNative(original,fov,lowNativeZ)
             : movingUntil ? groundNative(original,fov,seat)
                                      : mountUntil ? mountNative(original,fov,mountNativeZ) : native(original,fov));
        issued=0;
        if(good) return seat;
        return {};
    }
};
class Trial {
    struct Stop {
        uint64_t frame{},prior{},dt{};
        const char* reason{};
        float position{},forward{};
        bool nativeTurnOnly{};
    } stop{};
    uint64_t previous{},last{};
    float nativeZ{};
    Camera lastSeat{};
    unsigned count{};
    bool closed{},movingArmed{},issued{};
public:
    bool finished()const{return closed;}
    const auto& rejection()const noexcept{return stop;}
    bool atRest(const Camera& c)const{return lowAtPad(c,nativeZ);}
    bool spawn(const Camera& optical,float fov,const Camera& seat,bool applied)const{
        const float z=nativeZ?nativeZ:optical.position.z;
        return !closed && applied==issued && lowAtPad(seat,z) &&
            (applied ? nativeZ && matches(optical,lastSeat) && atRest(optical) &&
                       std::abs(fov-.7853982f)<.001f : mountNative(optical,fov,z));
    }
    bool nativeSpawn(const Camera& optical,float fov,const Camera& seat,uint64_t frame,
                     const NativeReceipt& receipt)const{
        if(!receipt.source)return spawn(optical,fov,seat,false);
        return !closed && issued && nativeZ && movingArmed && previous==receipt.source &&
            receipt.confirmed(frame,optical,fov,seat) && matches(receipt.checkedSeat,lastSeat) &&
            lowAtPad(seat,nativeZ) && atRest(lastSeat) && mountNative(optical,fov,nativeZ);
    }
    std::optional<Command> update(uint64_t frame,uint64_t now,uint64_t elapsed,
            unsigned model,const Camera& optical,float fov,const Camera& seat,
            bool complete,bool applied,bool moving=false,const NativeReceipt* nativeView=nullptr){
        if(closed || elapsed<2500) return {};
        if(elapsed>=9000){closed=true;return {};}
        const bool contiguous=previous && frame==previous+1 && now>=last && now-last<=100;
        // Only a successful static acquisition and a matching next read
        // unlock movement. A missed write or wrong read closes the trial.
        const bool motion=movingArmed && moving && elapsed>=4000;
        const bool observed=nativeView && nativeView->source;
        if(nativeView && (!moving || applied || (observed && (!motion || previous!=nativeView->source ||
           !nativeView->confirmed(frame,optical,fov,seat) || !matches(nativeView->checkedSeat,lastSeat))))){
            closed=true;return {};
        }
        const float anchor=nativeZ?nativeZ:optical.position.z;
        const bool expected=observed || (applied ?
            (previous && matches(optical,lastSeat) && std::abs(fov-.7853982f)<.001f) :
            (!motion && mountNative(optical,fov,anchor)));
        const bool validSeat=motion ?
            groundSeat(seat) && closeTo(lastSeat.forward,seat.forward,1.3f) : lowAtPad(seat,anchor);
        // A stall while learning the initial stationary pose cannot authorize
        // a stale command. Drop all prior samples and require another 32.
        if(moving && elapsed<4000 && !movingArmed && !applied && previous &&
           frame==previous+1 && now>last && now-last>100 && complete && validSeat && expected &&
           model==8070 && closeTo(lastSeat.position,seat.position,.004f)){
            previous=0;count=0;
        }
        if(!complete || !frame || !now || model!=8070 || !validSeat || !expected || (applied||observed)!=issued ||
           (movingArmed && !motion) || (moving && !motion && applied) ||
           (previous && (!contiguous || !closeTo(lastSeat.position,seat.position,motion?2.f:.004f)))){
            // Diagnostic only. Preserve all original thresholds and close on
            // the same sample, even if a plausible intermediate pose exists.
            if(motion && count){
                auto length=[](Vec v){return std::sqrt(dot(v,v));};
                stop={frame,previous,now>=last?now-last:0,
                      !complete?"incomplete":!frame || !now?"clock":model!=8070?"model":
                      !expected?"readback":(applied||observed)!=issued?"command":!contiguous?"gap":
                      !groundSeat(seat)?"ground":!validSeat?"forward-step":"position-step",
                      length(minus(lastSeat.position,seat.position)),
                      length(minus(lastSeat.forward,seat.forward))};
                // The NativeReceipt signature and the preceding command were checked above.
                // The heading must be the ONLY failed predicate, never a simultaneous gap.
                stop.nativeTurnOnly=nativeView && observed && issued && complete && frame && now &&
                    model==8070 && expected && contiguous && groundSeat(seat) && !validSeat &&
                    closeTo(lastSeat.position,seat.position,2.f) && std::isfinite(stop.forward) &&
                    stop.forward>1.300001f;
            }
            if(count) closed=true;
            previous=0;
            return {};
        }
        if(!nativeZ)nativeZ=anchor;
        previous=frame;
        lastSeat=seat;
        last=now;
        if(++count<32 || elapsed<4000) return {};
        movingArmed=moving;
        issued=true;
        Command next{seat,now,frame,moving ? now+(9000-elapsed) : 0,0,0,motion?0.f:nativeZ};
        next.observeOnly=nativeView!=nullptr;
        return next;
    }
    void cancel(){closed=true;}
};
}
