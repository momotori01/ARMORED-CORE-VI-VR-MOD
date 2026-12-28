#pragma once
#include "stereo.hpp"
#include <algorithm>
#include <cmath>
// How a stick that is held answers near its middle, all the numbers in one place (BACKLOG 150). A hand does not come back to where it took
// hold, not to the centimetre: in a session with the headset (2026-12-25) the right stick said a little for 186 seconds in which
// the hand on it stood still, and the AC turned by itself. So there is a rest to either side of the middle, the answer begins without an edge,
// and the middle stays where the hand took hold. All the way over it is what it always was.
namespace ac6::leverfeel {
struct Step {
    const char* name;
    float rest;             // of the way that the stick is seen to lean (Handle::axis): up to here it says nothing
    float soft;             // over this much of the rest of the way its answer gets steeper, from nothing. From there on a straight line
};
// The second is what the pilot chose, with the headset on, out of three (12-25, BACKLOG 169); between them stood .15, .20, .3, 1.5, 25.
inline constexpr Step steps[2]={{"as before",0,0},{"strong",.20f,.30f}};
inline int chosen=1;        // only the tests change it, to measure against the first
inline const Step& now(){return steps[chosen];}

// What of a way that long is left after the rest; below 0 it is inside.
inline float after(float way,const Step& s){return (way-s.rest)/(1-s.rest);}
inline float answer(float way,const Step& s){
    const float m=after(way,s);
    if(!(m>0)) return 0;
    if(m>=1 || !(s.soft>0)) return std::min(m,1.f);
    return (m<s.soft?m*m/(2*s.soft):m-s.soft/2)/(1-s.soft/2);
}
// A stick that is twisted has rests of its own, for the wrist and for the push (Handle): there it is the soft beginning alone.
inline XrVector2f says(XrVector2f axis,bool twist,const Step& step=now()){
    Step s=step;
    if(twist) s.rest=0;
    const float way=std::hypot(axis.x,axis.y);
    if(!(way>0) || way>=1) return axis;
    const float gain=answer(way,s)/way;
    return {axis.x*gain,axis.y*gain};
}

// The left stick walks the AC, and there it is the other way round: a view that turns by itself is a nuisance, but an AC that stops by itself falls
// from its boost into a walk, in the middle of a fight. So it starts early and stops late (BACKLOG 221, the pilot with the headset on, 2026-12-27).
class Walk {
public:
    // Of the way that the stick is seen to lean (Handle::axis). It starts at 3.1 to 4 degrees of the hand and goes on until that is back at 1.2.
    // A finger that pulls the trigger turns a hand that stands still by 2 to 3 degrees: that is no step. Who means to go is past it in 20 ms.
    static constexpr float start=.13f,stop=.01f;
    static constexpr float over=.12f;                       // through the middle to another way, no longer than this, it goes on as it went, seconds
    // The game takes the first half of its own stick for nothing: in four sessions the AC stood at every tilt up to .29 and went at every one
    // from .52 on. Until then a hand had to lean 13 to 16 degrees before the AC went at all.
    static constexpr float moves=.55f;
    // Never move the grip origin. A separate stop requires a stationary
    // hand strictly inside the direction-dependent start threshold.
    static constexpr float hold=.30f;
    XrVector2f says(XrVector2f axis) const {
        const float way=std::hypot(axis.x,axis.y);
        return way>=(going?stop:start)?goes(axis):going?goes(last):XrVector2f{};
    }
    // Use unsuppressed two-axis lean in radians. A change of direction at
    // constant magnitude is movement, as is a very slow, steady return.
    void step(XrVector2f axis,XrVector2f lean,bool measured,float dt){
        if(!(dt>0) || !std::isfinite(dt+axis.x+axis.y)){watching=false;return;}
        const float way=std::hypot(axis.x,axis.y);
        if(way>=(going?stop:start)){going=true;quiet=0;last=axis;}
        else if(going && (quiet+=dt)>=over) going=false;
        // A sample outside the band, tracking loss or a long frame
        // invalidates the entire interval. Preserve the existing 120 ms
        // crossing below stop, including the unseen-hand fallback.
        if(!going || way<stop || way>=start || !measured || dt>.05f ||
           !std::isfinite(lean.x+lean.y)){
            watching=false;
            return;
        }
        auto begin=[&](){watching=true;origin=previous=lean;still=path=0;};
        if(!watching){begin();return;}
        const float delta=std::hypot(lean.x-previous.x,lean.y-previous.y);
        const float span=std::hypot(lean.x-origin.x,lean.y-origin.y);
        previous=lean;
        path+=delta;
        // Bound jitter relative to a fixed point for the whole dwell.
        // Reject coherent motion long before it exceeds the noise envelope.
        constexpr float deg=.01745329252f;
        if(span>.09f*deg || delta>.075f*deg || (still+dt>=.08f && span>.012f*deg && span>.72f*path)){
            begin();
            return;
        }
        if((still+=dt)+1.e-6f>=hold){going=false;watching=false;}
    }
private:
    static XrVector2f goes(XrVector2f axis){
        const float way=std::hypot(axis.x,axis.y);
        if(!(way>0) || way>=1) return axis;
        const float gain=(moves+(1-moves)*way)/way;
        return {axis.x*gain,axis.y*gain};
    }
    bool going{};
    float quiet{},still{},path{};
    bool watching{};
    XrVector2f last{},origin{},previous{};
};

}
