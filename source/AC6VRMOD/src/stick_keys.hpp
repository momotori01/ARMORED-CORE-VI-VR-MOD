#pragma once
// ACCESS, AUTO SCAN and REPAIR KIT stand right before the right stick (BACKLOG 144), where every hand passes that takes it or lets go of
// it, and there are three kits to a sortie. So for these, and for nothing else, a fingertip counts only when it has come for them: not in
// the moment after its hand has left a stick, and not while it goes across. Which finger points at all is finger_point.hpp's and
// Ignition::point's, and a hand on its stick has none.
#include "aux_switches.hpp"

namespace ac6 {
class StickKeys {
    GlovePose seen[2]{};
    Vec last[2]{};
    bool there[2]{};
    float off[2]{1,1};          // seconds since that hand has let go of its stick
public:
    static constexpr float after=.25f;              // so long nothing that it touches there is meant: a hand that goes for a key takes longer. Neither does its finger go straight for them (FingerPoint)
    static constexpr float quick=.25f,steep=.5f;    // m/s along the deck from which it is looked at, and how much of that it has to go down
    static constexpr float above=.030f,beside=.030f,under=.060f;
    // One of them: on a deck, a push straight down, within a hand of the stick.
    static bool one(const PushSpot& s){
        const Vec d=minus(s.face,grips[1]);
        return s.push.y<-.9f && dot(d,d)<.25f*.25f;
    }
    static bool at(Vec tip,std::span<const PushSpot> spots=AuxSwitches::spots){
        for(const auto& s:spots) if(one(s)){
            const Vec q=s.in(tip);
            if(q.z>-above && q.z<under && s.beside(q)<beside) return true;
        }
        return false;
    }
    // A hand that has come for one of them, whatever its fingers say: `tip` as it is with the finger straight, in the metres of
    // the deck (deck_slide.hpp), `hand` where it holds the stick, in those of the seat, `slide` how far that deck stands off. The hand is off the stick, and the finger is nearer to a key than the hand is to that.
    static constexpr float in=.070f,out=.100f,clear=.090f;
    static float to(Vec tip){
        float d=1e3f;
        for(const int k:{AuxSwitches::DeskAccess,AuxSwitches::Auto,AuxSwitches::Repair}){
            const Vec v=minus(tip,AuxSwitches::keyFace[k]);
            d=std::min(d,std::sqrt(dot(v,v)));
        }
        return d;
    }
    static bool meant(Vec tip,Vec hand,float slide,bool was){
        const Vec s=minus(hand,plus(grips[1],{slide,0,0}));
        const float d=to(tip),stick=std::sqrt(dot(s,s));
        return d<(was?out:in) && stick>(was?clear-.015f:clear) && d<stick;
    }
    // True: this fingertip is none for them now. Once for each pair of pictures and hand, `tip` as it is seen, the side deck where it stood.
    bool passes(int i,bool holds,const std::optional<Vec>& tip,float dt,std::span<const PushSpot> spots=AuxSwitches::spots,const CabinSway& sway={}){
        off[i]=holds?0.f:std::min(1.f,off[i]+(dt>0 && dt<.2f?dt:0.f));
        if(!tip || !finite(*tip)){there[i]=false;return false;}
        const Vec d=minus(minus(*tip,last[i]),sway.without(*tip));  // the hand by itself: a deck that sways under it is not one that it goes across
        const bool came=there[i] && dt>.002f && dt<.2f;
        last[i]=*tip;there[i]=true;
        if(holds || !at(*tip,spots)) return false;
        const float along=std::sqrt(d.x*d.x+d.z*d.z);
        return off[i]<after || (came && along>quick*dt && -d.y<steep*along);
    }
    // The hands for AuxSwitches::update: as they are, but for a finger that only passes.
    const GlovePose (&only(const GlovePose (&poses)[2],const Levers& levers,float dt))[2] {
        for(int i=0;i<2;++i){
            seen[i]=poses[i];
            if(passes(i,levers.side[i].latched,Ignition::point(poses[i],i,true),dt,AuxSwitches::spots,poses[i].sway)) seen[i].visible=false;
        }
        return seen;
    }
};
} // namespace ac6
