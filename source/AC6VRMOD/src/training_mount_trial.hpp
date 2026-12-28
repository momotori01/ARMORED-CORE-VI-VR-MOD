#pragma once
#include "core_training_mount.hpp"
#include "training_view.hpp"

namespace ac6::trainingview {
// Measured stationary test fixture. Unknown selector rows supply no pose.
// A constant angle and height make obstruction comparisons reproducible.
enum class Evidence { invalid, unresolved, same };
struct MountFrame {
    training_mount::Key key{};
    uint64_t otherGeneration{},otherTicket{};
    Evidence evidence{};
    std::optional<training_mount::Review> measured;
};
class MountTrial {
    uint64_t previous{},last{},checked{},generation{},ticket{},otherGeneration{},otherTicket{};
    Camera lastRoot{};
    unsigned settled{},checks{},writes{};
    bool closed{};
    float nativeZ{};
    unsigned comparisonMm=referenceHeight;
public:
    bool configureHeight(unsigned mm){
        if(previous || closed || !supportedHeight(mm)) return false;
        comparisonMm=mm;
        return true;
    }
    unsigned heightMm()const{return comparisonMm;}
    Camera opticalTarget()const{return comparisonTarget(nativeZ,comparisonMm);}
    const char* state="waiting";
    bool restored(const Camera& c,float fov)const{return mountNative(c,fov,nativeZ);}
    float anchorZ()const{return nativeZ;}
    bool finished()const{return closed;}
    unsigned samples()const{return checks;}
    uint64_t lastCheck()const{return checked;}
    bool writing()const{return writes && !closed;}
    void cancel(const char* why){closed=true;state=why;}
    std::optional<Command> update(uint64_t frame,uint64_t now,uint64_t elapsed,
        const Camera& optical,float fov,const Camera& root,const MountFrame& sample,
        bool complete,uint64_t source){
        if(closed || elapsed<2500) return {};
        auto stop=[&](const char* why)->std::optional<Command>{cancel(why);return {};};
        if(elapsed>=9000) return stop("expired");
        // In a slow run the 61st HUD readback can finish after 2500 ms.
        // Do not count or arm until first complete confirmation. A later
        // interruption, including any loss of focus, is terminal.
        if(!previous && !complete && !source){state="await-start";return {};}
        if(!previous) state="settling";
        const auto& k=sample.key;
        const float anchor=(!previous && !source && mountNative(optical,fov,optical.position.z)) ?
                           optical.position.z : nativeZ;
        auto relative=root;
        relative.position.z-=padShift(anchor);
        if(!complete || !frame || !now || k.frame!=frame || k.model!=8070 ||
           !k.generation || !k.ticket || !sample.otherGeneration || !sample.otherTicket ||
           sample.otherGeneration==k.generation || sample.otherTicket==k.ticket ||
           !atSeat(relative) || sample.evidence==Evidence::invalid ||
           ((sample.evidence==Evidence::same)!=bool(sample.measured)))
            return stop("invalid-draw-or-pad");
        if(previous && (frame!=previous+1 || now<last || now-last>100 ||
           generation!=k.generation || ticket!=k.ticket ||
           otherGeneration!=sample.otherGeneration || otherTicket!=sample.otherTicket ||
           !closeTo(lastRoot.position,root.position,.004f))) return stop("discontinuity");
        nativeZ=anchor;
        const auto target=mountTarget(nativeZ);
        const bool readTarget=matches(optical,opticalTarget());
        // Some capture paths read once before the first override is written.
        if(!writes ? (source || !restored(optical,fov)) :
           (source!=previous || !(std::abs(fov-.7853982f)<.001f) ||
            (!readTarget && !(writes==1 && restored(optical,fov))))) return stop("camera-mismatch");
        if(checked && now-checked>=500) return stop("verification-timeout");
        if(sample.measured){
            const auto& r=*sample.measured;
            if(!r.eye.usable() || !closeTo(r.eye.position,target.position,.035f) ||
               !closeTo(r.eye.up,target.up,.002f) || !closeTo(r.eye.forward,target.forward,.002f) ||
               !closeTo(r.b4Eye,root.position,.0001f) || !closeTo(r.lowerEye,r.eye.position,.005f) ||
               !closeTo(r.pan,{-.007f,8.655f,.223f+padShift(nativeZ)},.035f) ||
               !(r.independentGap>=0 && r.independentGap<.005f)) return stop("mount-disagreement");
            ++checks;
            checked=now;
        }
        previous=frame;last=now;lastRoot=root;generation=k.generation;ticket=k.ticket;
        otherGeneration=sample.otherGeneration;otherTicket=sample.otherTicket;
        ++settled;
        if(settled<32 || checks<8 || elapsed<4000 || (!writes && !sample.measured)) return {};
        state=sample.measured?"fixed-verified":"fixed-unresolved";
        ++writes;
        // Never reuse a prior measured pose. Commands last one write, are
        // bounded by both deadlines and must see the original native camera.
        Command command{opticalTarget(),now,frame};
        command.mountUntil=std::min(now+(9000-elapsed),checked+500);
        command.mountNativeZ=nativeZ;
        command.comparisonMm=comparisonMm;
        return command;
    }
};
} // namespace ac6::trainingview
