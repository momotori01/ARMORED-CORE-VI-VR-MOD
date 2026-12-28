#pragma once
#include "seat_heading_review.hpp"
#include "training_view.hpp"

// Test-only replay. Never return a Command, route an input, or supply an owner.
// A view at F used the seat from F-1. Validate both the prior write and the
// new raw body before offering any optional display-only comparison at F.
namespace ac6::seat_control {
enum class Mode { Body, NativeYawProxy };
struct Sample {
    uint64_t frame{},ms{},qpc{},source{};
    Camera raw{},optical{};
    float fov{};
    uint64_t sourceQpc{},writeQpc{},readQpc{},frequency{};
    Camera original{};
    float originalFov{};
    bool valid=true;
    unsigned model=8070;
};
struct Result {
    bool next{},closed{};
    std::optional<Camera> comparison{};
};
class Replay {
    trainingview::Trial trial;
    std::optional<trainingview::Command> pending;
    uint64_t priorQpc{};
    Mode mode;
    Result stop(){
        trial.cancel();pending.reset();return {false,true,{}};
    }
public:
    explicit Replay(Mode m=Mode::Body):mode(m){}
    Result step(const Sample& s){
        if(trial.finished())return stop();
        if(!s.valid || !s.qpc || s.qpc<=priorQpc || bool(pending)!=bool(s.source))
            return stop();
        std::optional<seat_heading_review::Review> audit;
        if(pending){
            if(!s.frequency || s.source!=pending->sourceFrame || s.sourceQpc!=priorQpc ||
               s.writeQpc<=s.sourceQpc || double(s.writeQpc-s.sourceQpc)/s.frequency>.080 ||
               !(std::abs(s.originalFov-s.fov)<.00001f))return stop();
            // Independent replay check at the observation timestamp. The log
            // does not supply the exact millisecond clock used by the hook.
            auto prior=pending->take(s.ms,s.original,s.originalFov);
            if(!prior)return stop();
            audit=seat_heading_review::compare({s.frame,s.source,s.qpc,s.sourceQpc,
                    s.writeQpc,s.readQpc,*prior,s.original,s.optical,s.fov},16.f/9);
            if(!audit)return stop();
        }
        priorQpc=s.qpc;
        pending=trial.update(s.frame,s.ms,s.ms,s.model,s.optical,s.fov,s.raw,s.valid,s.source!=0,true);
        Result r{bool(pending),trial.finished(),{}};
        // Rejection at F suppresses comparison as well, even when an earlier
        // raw command was correctly consumed at F. Never feed it back.
        if(r.next && !r.closed && audit){
            if(mode==Mode::Body)r.comparison=audit->recorded;
            else if(mode==Mode::NativeYawProxy)r.comparison=audit->headingOnly;
            else return stop();
        }
        return r;
    }
};
}
