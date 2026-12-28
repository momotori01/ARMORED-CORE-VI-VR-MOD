#pragma once
// Which hand has the lever that unlocks the side decks (deck_slide.hpp), by the rules of PITCH LOCK (grip_pick.hpp): a hand that closes
// takes the nearest of what is there, one that only touches the lever or points past it takes nothing, and it keeps what it has until
// it opens. The lever is round, so the hand holds it as the pilot holds the controller.
#include "deck_slide.hpp"
#include "grip_pick.hpp"

namespace ac6 {
struct DeckPick {
    static constexpr float capture=.070f;
    static constexpr float apart=.30f;      // a closed hand that has gone so far from it has let go
    int hand=-1;        // the one that has it, or -1
    Vec at{};           // its controller, metres from the origin of the last recentre: moving the seat with the other hand is no pull
    bool live{};        // it can be used (Cockpit::track, of the update before)
    float angle{};      // and how it stands

    Vec tip() const {return DeckLever::turned(DeckLever::knob,angle);}
    float away(const HandInput& h,int side,const XrPosef& anchor) const {
        GlovePose g;
        g.update(h,anchor);
        if(!g.visible) return 1e3f;
        const Vec palm=h.inSeat(anchor),reach=minus(PitchGrip::between(g,side),palm),to=minus(tip(),palm);
        const float t=std::clamp(dot(to,reach)/std::max(1e-6f,dot(reach,reach)),0.f,1.f);
        return length(minus(to,scale(reach,t)));
    }
    bool wants(const HandInput& h,int side,const Stands& stands,const DeckSlide& decks) const {
        if(!live) return false;
        const XrPosef& anchor=stands.seen;
        const float d=away(h,side,anchor);
        if(!(d<capture)) return false;
        const Vec p=h.inSeat(anchor),stick=plus(grips[side],{decks.off[side],0,0});
        return d<length(minus(stands.hand(h,side,decks.off[side]),stick)) && d<length(minus(p,SeatHome::nearest(p))) && d<GripPick::atSwitch(h,side,anchor,GripPick::first,decks);
    }
    // It has it, or would take it: nothing else may have this hand.
    bool has(const HandInput& h,int side,const Stands& stands,const DeckSlide& decks) const {
        return hand==side || hand<0 && wants(h,side,stands,decks);
    }
    // Before the sticks, once per stereo pair. `busy`: the hand has something else.
    void update(const HandInput (&hands)[2],const XrPosef& panel,const Stands& stands,const bool (&busy)[2],const DeckSlide& decks){
        for(int i=0;i<2;++i){
            const auto& h=hands[i];
            auto& s=state[i];
            const bool readable=h.tracked && finite(h.position) && h.pressure>=0 && h.pressure<=1;
            if(!readable || (s.force && *s.force!=h.force)){
                drop(i);
                s={};
                s.blocked=true;             // closed when it comes back, it does not take what is there
                if(!readable) continue;
            }
            s.force=h.force;
            const float on=Squeeze::on(h.force),off=Squeeze::off(h.force);
            if(h.pressure<=off) s.blocked=false;
            const bool pressed=!s.blocked && (s.down?h.pressure>off:h.pressure>=on);
            if(pressed && !s.down && hand<0 && !busy[i] && wants(h,i,stands,decks)){hand=i;lies=minus(h.inSeat(stands.level),h.inSeat(stands.seen));}
            s.down=pressed;
            if(hand!=i) continue;
            if(!pressed || busy[i] || !live || !(length(minus(minus(h.inSeat(stands.level),lies),tip()))<apart)){drop(i);continue;}
            at=h.inSeat(panel);
        }
    }
    // Everything let go: a hand that is closed has to open first.
    void cancel(){
        hand=-1;
        for(auto& s:state){s.blocked=true;s.down=false;}
    }
    // The hand on the grip of the lever, wherever the controller is: turned as that is, closed round it.
    static void hold(GlovePose& g,int side,Vec tip){
        if(!g.visible) return;
        g.basis.position=minus(tip,minus(PitchGrip::between(g,side),g.basis.position));
        g.index=.80f;
        g.grip=.85f;
        g.actuator={};
    }
private:
    struct Side {bool down{},blocked{};std::optional<bool> force;} state[2];
    Vec lies{};         // as Handle::lies
    void drop(int i){if(hand==i) hand=-1;}
    static float length(Vec v){return std::sqrt(dot(v,v));}
};
}  // namespace ac6
