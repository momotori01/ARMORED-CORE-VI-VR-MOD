#pragma once
// PITCH LOCK (view_level.hpp, BACKLOG 177): the cabin leans about the resting eyes, and a hand that keeps still in front of a panel sees that come at it. How far
// a place in the cabin has been carried past a thing that stands still since the last picture: what is left of the way of a fingertip is the pilot's own.
// A cabin that has not moved carries nothing, to the last bit.
#include "stereo.hpp"
#include <algorithm>
#include <cmath>

namespace ac6 {
struct CabinSway {
    bool moves{};
    Rot back{0,0,0,1};      // from the cabin as it leans now to how it leaned
    Vec eyes{};             // about these
    Vec stopped{};          // and so far the drawn hand has gone from the real one or back to it by that alone: a panel that comes and goes stops it and lets it go (HandStop)
    Vec drawn{};            // the whole of that, by the pilot's own way as well
    Vec held{};             // so far the fingertip that counts is from the real one now (HandStop::held)
    CabinSway()=default;
    // `was`, `now`: Pair::tilt of the last picture and of this one. `resting`: the resting eyes in the cabin.
    CabinSway(Rot was,Rot now,Vec resting):moves(was.x!=now.x || was.y!=now.y || was.z!=now.z || was.w!=now.w),back(after(was,inverse(now))),eyes(resting){}
    // For something that is at `p` in the cabin now. A fingertip counts where it is seen, but it is the real one that the cabin goes past, and that may be far behind it.
    Vec at(Vec p) const {return moves?plus(past(minus(p,held)),stopped):stopped;}
    // For what of the hand goes by the real one: the thumb.
    CabinSway bare() const {CabinSway s=*this;s.stopped=s.held={};return s;}
    // What the fingertip that counts has gone at `p` without the real hand: what is left of its way is that of the hand.
    Vec without(Vec p) const {return moves?plus(past(minus(p,held)),drawn):drawn;}
    // `own`: the way of the real hand by itself in this picture, `by`: what the cabin has gone past it. `shift`: how far the drawn one has gone from it or back to it meanwhile,
    // by both of them. A finger that keeps still has no part in that, and one that goes in brings the drawn one after it by so much of its own way (`follows`) and no more.
    void stops(Vec own,Vec by,Vec shift,float follows){
        const auto norm=[](Vec v){return std::sqrt(dot(v,v));};
        const float a=norm(by),b=norm(own),all=norm(shift);
        drawn=shift;
        stopped=all>0?scale(shift,1-(b>0?std::min(b/(a+b),follows*b/all):0.f)):Vec{};
    }
private:
    Vec past(Vec p) const {
        const Vec d=minus(p,eyes),q=rotate(back,{d.x,d.y,-d.z});
        return minus(d,{q.x,q.y,-q.z});
    }
};
}
