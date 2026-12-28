#pragma once
#include "seat_hud_window.hpp"
#include "training_view.hpp"
#include <atomic>
#include <string_view>

// AC TEST OPERATION only. Observe the approved moving-seat command before
// its target Present. No new camera writes, input, actor ownership or XR path.
namespace ac6::actest::turn {
struct Actor {
    uint64_t generation{},ticket{},serial{};
    int64_t first{},submit{};
    bool current(int64_t prior,int64_t present)const noexcept{
        return generation && ticket && serial && prior>0 && prior<first && first<=submit && submit<=present;
    }
    bool follows(const Actor& old)const noexcept{
        return generation==old.generation && ticket==old.ticket && serial>old.serial;
    }
};
struct Evidence {
    uint64_t frame{};
    unsigned sample{};
    Actor player{},trainer{};
    bool pair(uint64_t core,int64_t prior,int64_t present)const noexcept{
        return frame==core && sample && player.current(prior,present) && trainer.current(prior,present);
    }
};
inline std::atomic<bool> enabled{};
// Optional CPU evidence on the exact frame selected by SeatHudCapture.
// This is independent of ordinary visibility surveys and never arms the HUD.
inline std::atomic<unsigned> depthFrame{};
inline thread_local Evidence latest;
// Call only after the timing rows for the accepted G-buffer draws have been saved.
template<class Row>
inline Evidence proof(const Row* rows,size_t count)noexcept{
    if(!rows || count!=2)return {};
    Evidence result{};
    for(unsigned i=0;i<2;++i){
        const auto& r=rows[i];
        if(!r.paired || !r.valid() || !r.frame || !r.sample ||
           (i && (r.frame!=result.frame || r.sample!=result.sample)))return {};
        const bool player=r.model==8070;
        if(!(player || r.model==1010) || !r.lod ||
           std::string_view(r.lod)!=(player?"full":"medium"))return {};
        auto& actor=player?result.player:result.trainer;
        if(actor.serial)return {};
        result.frame=r.frame;result.sample=r.sample;
        actor={r.generation,r.ticket,r.submit.serial,
               (std::min)(r.reads.b4Bind,r.reads.b5Bind),r.submit.qpc};
    }
    return result;
}
struct Motion {Camera next{};bool timed{};};
class Window {
    using Action=SeatHudWindow::Action;
    Action phase=Action::wait;
    uint64_t previous{},lastMs{};
    int64_t lastQpc{};
    Camera start{},expected{};
    Evidence witness{};
    bool seen{};
    Action fail(const char* why)noexcept{reason=why;return phase=Action::reject;}
    static bool turned(Vec a,Vec b)noexcept{
        const float norm=std::sqrt((a.x*a.x+a.z*a.z)*(b.x*b.x+b.z*b.z));
        return norm>.99f && (a.x*b.x+a.z*b.z)<.996194698f*norm; // > 5 degrees yaw
    }
public:
    bool selected{};
    const char* reason="waiting";
    bool armed()const noexcept{return phase==Action::arm;}
    static bool option(const wchar_t* flag,unsigned n,unsigned timer,bool moving,bool group)noexcept{
        return flag && n==1 && flag[0]==L'1' && !timer && moving && group;
    }
    Action step(unsigned core,int64_t qpc,uint64_t elapsed,bool qualified,bool seated,
                uint64_t source,const Camera& read,const Motion& motion,const Evidence& rows)noexcept{
        if(!selected || phase==Action::reject || phase==Action::drain)return phase;
        if(!qualified)return fail("qualification-or-stop");
        if(!core || qpc<=0 || elapsed<lastMs || (previous && (core!=previous+1 || qpc<=lastQpc)))
            return fail("frame-or-clock-gap");
        if(elapsed>=9000)return fail(armed()?"sample-expired":seen?"no-turn":"no-seat");
        const auto prior=lastQpc;
        const auto dt=elapsed-lastMs;
        previous=core;lastQpc=qpc;lastMs=elapsed;
        if(!seated){
            if(armed() || seen || source)return fail("seat-lost");
            return Action::wait;
        }
        if(elapsed<4000 || !motion.timed || !source || source+1!=core ||
           !trainingview::groundSeat(read) || !trainingview::groundSeat(motion.next))
            return fail("seat-proof");
        seen=true;
        if(armed()){
            if(dt>100 || !trainingview::matches(read,expected) || !turned(start.forward,read.forward))
                return fail("turn-not-confirmed");
            if(!rows.pair(core,prior,qpc))return fail("sample-pair");
            if(!rows.player.follows(witness.player) || !rows.trainer.follows(witness.trainer) ||
               uint64_t(rows.sample)!=uint64_t(witness.sample)+1)return fail("pair-changed");
            reason="confirmed";phase=Action::drain;
            return Action::sample;
        }
        if(!turned(read.forward,motion.next.forward))return Action::wait;
        // Never rearm on the opposite turn if the first candidate lacks a pair.
        if(elapsed>8899 || dt>100)return fail("late-turn");
        if(!rows.pair(core,prior,qpc))return fail("arm-pair");
        start=read;expected=motion.next;witness=rows;
        reason="first-turn";
        return phase=Action::arm;
    }
};
} // namespace ac6::actest::turn
