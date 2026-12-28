#pragma once
#include "seat_hud_turn.hpp"
#include <cstdio>

namespace ac6::actest {
// The boot DLL returns -1 for several unrelated denials. Require its flushed
// same-thread motion-gate record and short, already-neutral first pulse too.
inline bool stoppedBoot(std::string_view text,unsigned long tid,int64_t qpc,int64_t hz){
    char prefix[80]{};
    std::snprintf(prefix,sizeof(prefix),"[%5lu] | INFO  | ",tid);
    constexpr std::string_view denied="Garage strafe denied reason=motion-gate check=trial";
    auto ix=text.find("Garage strafe qpc ");
    auto end=text.find("Garage strafe denied ");
    const auto n=std::string_view(prefix).size();
    if(hz<=0 || qpc<=0 || ix==text.npos || ix<n || end==text.npos || end<=ix ||
       text.substr(ix-n,n)!=prefix || text.substr(end-n,n)!=prefix ||
       text.find("Garage strafe qpc ",ix+1)!=text.npos ||
       text.find("Garage strafe denied ",end+1)!=text.npos ||
       text.substr(end,denied.size())!=denied || text.substr(end+denied.size())!="\r\n")return false;
    const auto line=text.substr(ix,text.find('\r',ix)-ix);
    if(line.size()>=240)return false;
    char copy[240]{},extra{};
    line.copy(copy,line.size());
    long long a{},b{},neutral{},frequency{};
    return std::sscanf(copy,"Garage strafe qpc phase=1 direction=-1 begin=%lld end=%lld neutral=%lld hz=%lld%c",
                       &a,&b,&neutral,&frequency,&extra)==4 && frequency==hz &&
           0<a && a<=b && b<neutral && neutral<=qpc && qpc-a<=hz/2;
}
// A single CPU pass list after the FIRST short probe has already stopped.
// Cannot supply a seat, pulse, HUD override, layer, or evidence of ownership.
class NativeStop {
public:
    enum class Action { idle, wait, begin, finish, abort };
    bool observing() const {return action==Action::wait || action==Action::begin;}
    void cancel(){action=Action::abort;}
    bool stopped() const {return action!=Action::idle;}
    bool begin(unsigned frame,uint64_t elapsed,int64_t qpc,int priorMask,int result,
               const trainingview::Trial& trial,const turn::Evidence& previous,
               int64_t previousQpc,const turn::Evidence& pair){
        const auto& why=trial.rejection();
        if(stopped() || !trial.finished() || !why.nativeTurnOnly || !frame ||
           why.frame!=frame || why.prior+1!=frame || !why.dt || why.dt>100 ||
           priorMask!=1 || result!=-1 || elapsed<5000 || elapsed>=5600 ||
           !pair.pair(frame,previousQpc,qpc) || previous.frame!=why.prior ||
           !previous.sample || !follows(pair,previous))return false;
        last=previous; time=previousQpc; ms=elapsed-why.dt;
        action=Action::wait;
        return true;
    }
    Action step(unsigned frame,uint64_t elapsed,int64_t qpc,const turn::Evidence& pair,
                bool eligible,const Camera& camera,float fov,const Camera& seat){
        if(!observing())return Action::idle;
        if(!eligible || !frame || frame!=last.frame+1 || elapsed<=ms || elapsed-ms>100 ||
           elapsed>6000 || !pair.pair(frame,time,qpc) || !follows(pair,last) ||
           !trainingview::groundSeat(seat) || !trainingview::groundNative(camera,fov,seat) ||
           camera.position.x<-.1f || seat.position.x<-.1f ||
           (elapsed>=5600 && (camera.position.x<.4f || seat.position.x<.4f)) ||
           (haveSeat && (!trainingview::closeTo(prior.position,seat.position,2.f) ||
                         !trainingview::closeTo(prior.forward,seat.forward,1.3f))))
            return action=Action::abort;
        last=pair;time=qpc;ms=elapsed;prior=seat;haveSeat=true;
        if(action==Action::begin)return action=Action::finish;
        if(elapsed>=5900)return action=Action::begin;
        return Action::wait;
    }
private:
    static bool follows(const turn::Evidence& p,const turn::Evidence& old){
        return p.sample==old.sample+1 && p.player.follows(old.player) && p.trainer.follows(old.trainer);
    }
    Action action=Action::idle;
    turn::Evidence last{};
    int64_t time{};
    uint64_t ms{};
    Camera prior{};
    bool haveSeat{};
};
}
