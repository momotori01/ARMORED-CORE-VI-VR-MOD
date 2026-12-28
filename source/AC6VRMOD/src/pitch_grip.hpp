#pragma once
// How a hand holds the lever PITCH LOCK: thumb on the left of its grip, three fingers on the right (the left hand the other way round),
// the little finger drawn in before the console. Behind the grip there are 14 mm, too few for a finger in a glove. The joints of the
// fingers are in pitch_hand.hpp.
#include "controls.hpp"
#include "pitch_hand.hpp"
#include "pitch_lever.hpp"

namespace ac6 {
struct PitchGrip {
    static constexpr float mark=-1;         // GlovePose::actuator[3] of a hand that has it. On a stick that is above 0
    static bool on(const GlovePose& g){return g.actuator[3]<0;}
    // Where thumb and fingers meet, on the lever as it stands.
    static Vec middle(float angle){return PitchLever::turned(pitchhand::along,pitchhand::high,angle);}
    // The same place in a hand, wherever that is.
    static Vec between(const GlovePose& g,int side){return plus(g.basis.position,held(g.basis,side));}
    // The hand on the lever, whatever the controller does. It turns with it.
    static void hold(GlovePose& g,int side,float angle){
        if(!g.visible) return;
        const float s=side?1.f:-1.f,c=std::cos(angle),n=std::sin(angle);
        const auto seat=[&](Vec v){             // to the right, along the panel, out of it: with the lever, then in the cabin
            return plus(Vec{s*v.x,0,0},plus(scale(PitchLever::up,v.y*c+v.z*n),scale(PitchLever::out,v.z*c-v.y*n)));
        };
        g.basis={scale(seat(pitchhand::hand[0]),s),seat(pitchhand::hand[1]),seat(pitchhand::hand[2]),{}};
        g.basis.position=minus(middle(angle),held(g.basis,side));
        g.index=pitchhand::index;
        g.grip=pitchhand::rest;
        g.actuator={0,0,0,mark};
    }
private:
    static Vec held(const Camera& h,int side){
        const Vec v=scale(pitchhand::between,bodysize::scale());
        return plus(scale(h.right,side?v.x:-v.x),plus(scale(h.up,v.y),scale(h.forward,v.z)));
    }
};
}
