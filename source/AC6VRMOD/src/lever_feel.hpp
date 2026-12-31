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

// The pilot's choice of four for each hand, 0..3 as the switches on its deck stand, from the one that answers least (BACKLOG 234 and 246, sense_switches.hpp). It is what
// the sensitivity of a gamepad is: high, a small lean is fast already, low, it takes a large one. The last of the left and the third of the right are what those were before.
struct Stage {
    float reach;            // how much further than Handle's ends the stick has to lean for all of its way. With 1.5625 that is 31, 27 and 38 degrees: the hands of
                            // the pilot do 34, 28 and 38 at the least (Handle)
    float round;            // and to be twisted, of the right one: a wrist turns less far than it nods
    float sooner;           // of the right one: its answer begins so many radians to the side before the others' (to the front and back as much less as its ends are nearer)
    // Of the left one alone (Walk). Of the way that it leans with `reach` 1, so that they stay at the same angles of the hand whatever that is.
    float edge;             // round the middle the AC does not start, and a stick that stays in there stops it
    bool rises;             // its answer begins at that edge and rises slowly at first, by the power `bow`; else it is a straight line from the middle
    float bow;
};
// The left one. What it says decides three things in the game, counted in ten sessions with the headset (2026-12-24 to 27): below .5 the AC stands, from .5 to .8 it walks
// at 4 to 8 m/s, from .8 on at 13 to 16; boosting it goes at the same 85 m/s whatever it is told. So the difference between two stages lies where .8 is: at 14, 19, 23 and 28 degrees
// to the side, and in the rest in the middle: 3.5, 4.4, 5.4 and 6.3 degrees ahead.
// The right one answers from the same angle in the first three. The last is the third as it is, not steeper, two degrees nearer to the middle: it begins and ends so much
// sooner (the pilot, 2026-12-31).
inline constexpr float degree=.0174532925f;
inline constexpr Stage stages[2][4]={
    {{1.5625f,1,0,.28f,true,1.6f},{1.35f,1,0,.23f,true,1.4f},{1.16f,1,0,.18f,true,1.2f},{1,1,0,.13f,false,1}},
    {{1.5625f,1.25f,0,.13f,false,1},{1.25f,1.12f,0,.13f,false,1},{1,1,0,.13f,false,1},{22/24.f,23/25.f,2*degree,.13f,false,1}}};
inline constexpr int first(int hand){return hand?2:3;}
inline constexpr const Stage& stage(int hand,int k){return stages[hand?1:0][k<0 || k>3?first(hand):k];}

// What of a way that long is left after the rest; below 0 it is inside.
inline float after(float way,const Step& s){return (way-s.rest)/(1-s.rest);}
inline float answer(float way,const Step& s){
    const float m=after(way,s);
    if(!(m>0)) return 0;
    if(m>=1 || !(s.soft>0)) return std::min(m,1.f);
    return (m<s.soft?m*m/(2*s.soft):m-s.soft/2)/(1-s.soft/2);
}
// A stick that is twisted has rests of its own, for the wrist and for the push (Handle): there it is the soft beginning alone.
// `nearer`: Handle::nearer. `sooner`: Handle::sooner, of the way that `rest` is measured in.
inline XrVector2f says(XrVector2f axis,bool twist,const Step& step=now(),float nearer=1,float sooner=0){
    Step s=step;
    s.rest=twist?0:std::max(0.f,s.rest-sooner)*nearer;
    const float way=std::hypot(axis.x,axis.y);
    if(!(way>0) || way>=1) return axis;
    const float gain=answer(way,s)/way;
    return {axis.x*gain,axis.y*gain};
}

// The left stick walks the AC, and there it is the other way round: a view that turns by itself is a nuisance, but an AC that stops by itself falls
// from its boost into a walk, in the middle of a fight. So it starts early and stops late (BACKLOG 221, the pilot with the headset on, 2026-12-27).
// It stops when the hand has stayed for `hold` inside the rest round the middle (246, the pilot, 2026-12-31): no hand that holds a stick is ever quite still, so it may
// move about in there. Once outside, that time begins anew. The angle at which the AC starts is the same edge: a hand in there never starts what it then stops again.
class Walk {
public:
    // The rest is Stage::edge. The smallest is 3.1 to 4 degrees of the hand. A finger that pulls the trigger turns a hand that stands still by 2 to 3 degrees: that is no
    // step. Who means to go is past it in 20 ms.
    static constexpr float hold=.30f;                       // seconds
    static constexpr float turns=.01f;                      // nearer to the middle than that a stick has no way of its own: the AC goes on as it went
    static constexpr float over=.12f;                       // a stick that has gone back by itself, because nobody sees the hand, stops the AC after that
    static constexpr float slow=.05f;                       // a picture that took longer does not count for `hold`
    // The game takes the first half of its own stick for nothing: in four sessions the AC stood at every tilt up to .29 and went at every one
    // from .52 on. Until then a hand had to lean 13 to 16 degrees before the AC went at all.
    static constexpr float moves=.55f;
    // `nearer`: Handle::nearer.
    XrVector2f says(XrVector2f axis,const Stage& s=stages[0][3],float nearer=1) const {
        const float way=std::hypot(axis.x,axis.y);
        return way>=(going?turns:s.edge)*nearer?goes(axis,s,nearer):going?goes(last,s,nearer):XrVector2f{};
    }
    // Once per picture. measured: the hand was seen in this one, so where it is is where it is now.
    void step(XrVector2f axis,bool measured,float dt,const Stage& s=stages[0][3],float nearer=1){
        if(!(dt>0) || !std::isfinite(dt+axis.x+axis.y)) return;
        const float way=std::hypot(axis.x,axis.y);
        if(way>=turns*nearer) last=axis;
        if(way>=s.edge*nearer){going=true;stayed=gone=0;return;}
        if(!going) return;
        if(measured){
            gone=0;
            if(dt<=slow) stayed+=dt;
        }else if(!(way>0)) gone+=dt;
        if(stayed+1e-6f>=hold || gone>=over) going=false;
    }
private:
    static XrVector2f goes(XrVector2f axis,const Stage& s,float nearer){
        const float way=std::hypot(axis.x,axis.y);
        if(!(way>0) || way>=1) return axis;
        const float edge=s.edge*nearer,part=s.rises?std::pow(std::max(0.f,(way-edge)/(1-edge)),s.bow):way;
        const float gain=(moves+(1-moves)*part)/way;
        return {axis.x*gain,axis.y*gain};
    }
    bool going{};
    float stayed{},gone{};      // seconds: inside the rest, and back there by itself
    XrVector2f last{};
};

}
