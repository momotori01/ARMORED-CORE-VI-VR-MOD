#pragma once
// What a hand takes hold of when it closes: the stick, the lever of the seat, or the lever PITCH LOCK at the lower left of the right
// panel (BACKLOG 114). The nearest. Stick and seat lever keep their own rules (controls.hpp, seat_home.hpp); here is the third, and
// what the other two have to leave to it.
#include "ally_button.hpp"
#include "arm_trace_controls.hpp"
#include "option_pad.hpp"
#include "panel_buttons.hpp"
#include "pitch_grip.hpp"
#include "seat_home.hpp"
#include "deck_slide.hpp"
#include "display_switch.hpp"

namespace ac6 {
struct GripPick {
    // The lever is slim, and the hand is laid on it from the front: what counts is the way from the palm to the place between thumb and
    // fingers, which is where one means to take hold. Its nearest point to the grip of the lever, metres.
    static constexpr float capture=.070f;
    static constexpr float apart=.30f;      // a closed hand that has gone so far from it has let go. A stick never does (Handle)
    // A finger that points at the panel comes to it nearly square, a hand that is laid on the lever lies across it: the more it does
    // so, the less a switch counts that its finger happens to be over. The buttons of the pad begin 4 cm from the lever.
    static constexpr float square=.78f,across=.20f;
    static constexpr float first=.015f;     // the switches of the start lie where no hand on the lever has its finger: they come first by so much
    static constexpr Vec dial{.41895f,.5507f,.36965f};      // the wheel beside ARM TRACE, where a finger turns it
    int pitch=-1;       // the hand that has PITCH LOCK, or -1
    Vec at{};           // its controller, metres from the origin of the last recentre: who moves the seat with the other hand moves
                        // the cabin, and the lever with it
    bool live{};        // it can be used (Cockpit::track, of the update before)
    float angle{};      // and how it stands
    DeckSlide decks{};  // where the sticks and what is beside them stand

    // How far a hand is from the lever; without a usable pose a long way.
    float away(const HandInput& h,int side,const XrPosef& anchor) const {
        GlovePose g;
        g.update(h,anchor);
        if(!g.visible) return 1e3f;
        const Vec palm=h.inSeat(anchor),reach=minus(PitchGrip::between(g,side),palm),to=minus(PitchGrip::middle(angle),palm);
        const float t=std::clamp(dot(to,reach)/std::max(1e-6f,dot(reach,reach)),0.f,1.f);
        return length(minus(to,scale(reach,t)));
    }
    // It is the lever that this hand would take: nearer than the stick and the seat lever, and nearer than any switch is to the
    // finger. On a controller that only knows open and shut, a hand that points has the grip pressed.
    bool wants(const HandInput& h,int side,const Stands& at_) const {
        if(!live) return false;
        const XrPosef& anchor=at_.seen;
        const float d=away(h,side,anchor);
        if(!(d<capture)) return false;
        const Vec p=h.inSeat(anchor);
        return d<length(minus(at_.hand(h,side,decks.off[side]),plus(grips[side],{decks.off[side],0,0}))) && d<length(minus(p,SeatHome::nearest(p))) && d<atSwitch(h,side,anchor,first,decks) && d<atDesk(h,side,anchor,decks);
    }
    // The fingertip to the nearest of the three keys before the right stick (desk_keys.hpp). They come first, as those of the start do.
    static float atDesk(const HandInput& h,int side,const XrPosef& anchor,const DeckSlide& decks={}){
        GlovePose g;
        g.update(h,anchor);
        if(!g.visible) return 1e3f;
        g.index=GlovePose::pointing(h,g.index);
        const Vec tip=minus(Ignition::fingertip(g,side),{decks.off[1],0,0});
        float d=1e3f;
        for(int k=AuxSwitches::DeskAccess;k<=AuxSwitches::Repair;++k) d=std::min(d,length(minus(tip,AuxSwitches::keyFace[k])));
        return d-first;
    }
    // It has it, or would take it: nothing else may have this hand.
    bool has(const HandInput& h,int side,const Stands& at_) const {return pitch==side || pitch<0 && wants(h,side,at_);}
    // The fingertip to the nearest switch, as far as it counts.
    static float atSwitch(const HandInput& h,int side,const XrPosef& anchor,float before=0,const DeckSlide& decks={},float* plain=nullptr){
        GlovePose g;
        g.update(h,anchor);
        if(!g.visible) return 1e3f;
        g.index=GlovePose::pointing(h,g.index);     // also with a finger that rests on the trigger
        Vec tip=Ignition::fingertip(g,side);
        tip.x-=decks.at(tip);
        float d=1e3f;
        const auto near_=[&](Vec v){d=std::min(d,length(minus(tip,v)));};
        for(const Vec v:AuxSwitches::buttons) near_(v);
        near_(ScanPanel::lower);
        for(int k=0;k<OptionPad::Count;++k) near_(OptionPad::face(k));
        for(int k=0;k<PanelButtons::Count;++k) near_(PanelButtons::face(k));
        for(unsigned k=0;k<2;++k) near_(armtrace::Panel::pivot(k));
        near_(AllyButton::face);
        near_(VoicePanel::socket);
        near_(VoicePanel::knob);
        if(!(before>0)) for(const PushSpot& s:DisplaySwitch::spots) near_(s.face);     // a hand that closes beside it means the lever of the side decks
        near_(dial);
        if(plain){*plain=d;for(const Vec v:Ignition::buttons) *plain=std::min(*plain,length(minus(tip,v)));}
        d+=std::clamp(across*(square+dot(g.basis.forward,PitchLever::out)),-.02f,.05f);
        for(const Vec v:Ignition::buttons) d=std::min(d,length(minus(tip,v))-before);       // these lie on other panels: as they are
        return d;
    }
    // Before the sticks, once per stereo pair. `panel`: the origin of the last recentre, `anchor`: the same with the shift of the seat.
    // `busy`: the hand has something else. A hand on the lever keeps it until it opens, or cannot be seen. How far it goes with it is its own way: `panel` never leans.
    void update(const HandInput (&hands)[2],const XrPosef& panel,const Stands& stands,const bool (&busy)[2]){
        for(int i=0;i<2;++i){
            const auto& h=hands[i];
            auto& s=state[i];
            if(!h.tracked || !finite(h.position) || !(h.pressure>=0 && h.pressure<=1) || (s.force && *s.force!=h.force)){
                drop(i);
                s={};
                s.blocked=true;             // closed when it comes back, it does not take what is there
                if(!h.tracked || !finite(h.position) || !(h.pressure>=0 && h.pressure<=1)) continue;
            }
            s.force=h.force;
            const float on=h.force?.10f:.75f,off=h.force?.05f:.35f;     // as for the stick
            if(h.pressure<=off) s.blocked=false;
            const bool pressed=!s.blocked && (s.down?h.pressure>off:h.pressure>=on);
            if(pressed && !s.down && pitch<0 && !busy[i] && wants(h,i,stands)){pitch=i;lies=minus(h.inSeat(stands.level),h.inSeat(stands.seen));}
            s.down=pressed;
            if(pitch!=i) continue;
            if(!pressed || busy[i] || !live || !(length(minus(minus(h.inSeat(stands.level),lies),PitchGrip::middle(angle)))<apart)){drop(i);continue;}
            at=h.inSeat(panel);
        }
    }
    // Everything let go: a hand that is closed has to open first.
    void cancel(){
        pitch=-1;
        for(auto& s:state){s.blocked=true;s.down=false;}
    }
private:
    struct Side {bool down{},blocked{};std::optional<bool> force;} state[2];
    Vec lies{};         // as Handle::lies
    void drop(int i){if(pitch==i) pitch=-1;}
    static float length(Vec v){return std::sqrt(dot(v,v));}
};
}
