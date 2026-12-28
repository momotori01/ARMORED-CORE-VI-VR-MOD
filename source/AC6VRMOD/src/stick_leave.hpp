#pragma once
// A stick is let go of by the hand that opens, and by nothing else (Handle, BACKLOG 137). Two hands are open that do not feel so. Who
// points at a switch has the other fingers closed, and on an Index they still touch the controller: that hand means the switch, and as
// long as it had the stick it could press nothing. And an Index can come to feel fingers on it that are not there.
#include "grip_pick.hpp"

namespace ac6 {
struct StickLeave {
    // In flight the finger is as near to a switch as `reach`, nearer than the hand is to its stick, the hand is `away` from that and does
    // not squeeze. A hand that squeezes keeps its stick wherever it goes. Not at once: a stroke may pass over the panels.
    static constexpr float reach=.09f,away=.15f,wait=.12f;
    // Before the start a stick does nothing yet, and the switches are what the pilot looks for: nearer, at once, squeezed or not.
    static constexpr float first=.10f;
    // Fingers that have come off by `Squeeze::fell`, of a hand that has left the stick for good.
    static constexpr float gone=.25f,rest=.30f;
    float since[2]{},open[2]{};
    // Before Levers::update. idle: the sticks do nothing (before the start, or down). switches: they can be used at all.
    // How far the hand has gone from its stick is its own way: a cabin that leans carries the switches past a hand that keeps still, and that one means none of them.
    bool update(int side,const Handle& s,const HandInput& h,const Stands& at,bool toggle,bool idle,bool switches,float dt,
                const DeckSlide& decks={}){
        bool to=false,off=false;
        if(s.latched && h.tracked && finite(h.position)){
            const Vec d=minus(minus(h.inSeat(at.level),s.lies),plus(grips[side],{decks.off[side],0,0}));
            const float far_=std::sqrt(dot(d,d));
            const bool rests=!toggle && h.pressure<=Squeeze::off(h.force);
            if(switches && far_>(idle?first:away) && (idle || rests)) to=GripPick::atSwitch(h,side,at.seen,0,decks)<std::min(reach,far_);
            off=rests && far_>gone && s.feel.fell(h);
        }
        const float step=dt>0 && dt<=.2f?dt:0.f;
        since[side]=to?since[side]+step:0;
        open[side]=off?open[side]+step:0;
        if(!(to && (idle || since[side]>=wait)) && !(off && open[side]>=rest)) return false;
        since[side]=open[side]=0;
        return true;
    }
};
}
