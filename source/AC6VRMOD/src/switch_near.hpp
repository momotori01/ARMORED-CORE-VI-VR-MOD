#pragma once
// How near a fingertip is to anything in the cabin that a finger works: 1 up to 7 cm, 0 from 12 cm on. For the hand that is drawn
// (HandStop::toSwitch, BACKLOG 128).
#include "ally_button.hpp"
#include "arm_trace_controls.hpp"
#include "master_lever.hpp"
#include "display_switch.hpp"
#include "option_pad.hpp"
#include "panel_buttons.hpp"
#include "sense_switches.hpp"

namespace ac6 {
struct SwitchNear {
    static float of(Vec tip,bool buttonsOnly=false){
        if(!finite(tip)) return 0;
        float best=1;
        const auto at=[&](Vec p){const Vec d=minus(tip,p);best=std::min(best,dot(d,d));};
        for(const Vec p:Ignition::buttons) at(p);
        for(const Vec p:AuxSwitches::buttons) at(p);
        for(const Vec p:AuxSwitches::keyFace) at(p);
        for(int k=0;k<OptionPad::Count;++k) at(OptionPad::face(k));
        for(int k=0;k<PanelButtons::Count;++k) at(PanelButtons::face(k));
        at(AllyButton::face);
        for(unsigned k=0;k<2;++k) at(armtrace::Panel::pivot(k));
        for(int side=0;side<2;++side) for(int k=0;k<SenseSwitches::Count;++k) at(SenseSwitches::end(side,k,0));
        if(buttonsOnly) return std::clamp((.12f-std::sqrt(best))/.05f,0.f,1.f);
        at(armtrace::TraceDial::top());
        at(VoicePanel::knob);
        at(plus(VoicePanel::socket,scale(VoicePanel::out,.030f)));
        at(plus(MasterLever::socket,scale(VoicePanel::out,MasterLever::length)));
        for(const PushSpot& s:DisplaySwitch::spots) at(s.face);
        return std::clamp((.12f-std::sqrt(best))/.05f,0.f,1.f);
    }
};
// Fade from ordinary cabin collision to the tracked wrist before reaching a
// button. The guidance is visual only, never a sample for the next push.
struct PanelGuide {
    float weight{};
    Vec offset{};
    bool thumb{};
    static float nearButton(const GlovePose& g,int side){
        if(!g.visible || !g.basis.usable() || g.actuator[3]!=0) return 0;
        float n=0;
        // Also consider a finger starting to curl: its own pose must not
        // switch wrist collision on and off while it is on the panel.
        GlovePose extended=g;
        extended.index=.15f;
        n=SwitchNear::of(Ignition::fingertip(extended,side),true);
        if(g.index!=extended.index) n=std::max(n,SwitchNear::of(Ignition::fingertip(g,side),true));
        if(g.grip<=1){
            const Vec p=AuxSwitches::thumbtip(g,side);
            const auto at=[&](Vec to){const Vec d=minus(p,to);n=std::max(n,std::clamp((.12f-std::sqrt(dot(d,d)))/.05f,0.f,1.f));};
            for(int k=AuxSwitches::LeftArm;k<AuxSwitches::Count;++k) at(AuxSwitches::buttons[k]);
            // A thumb that lifts one of SENS has its fist right over the deck.
            for(int to=0;to<2;++to) for(int k=0;k<SenseSwitches::Count;++k) at(SenseSwitches::end(to,k,0));
        }
        return n*n*(3-2*n);
    }
    void step(float near_,bool usingThumb,Vec aim,float dt){
        weight=near_;
        if(!(dt>0 && dt<=.2f) || !finite(aim) || !(weight>0)){offset={};return;}
        if(thumb!=usingThumb){offset={};thumb=usingThumb;}
        // At most 3 mm laterally; a change of target cannot snap the finger
        // to the next switch. Never pull it deeper into the panel.
        const Vec want=scale(aim,std::min(.32f,.003f/std::sqrt(std::max(1e-8f,dot(aim,aim)))));
        offset=plus(offset,scale(minus(want,offset),1-std::exp(-dt/.045f)));
        if(dot(offset,offset)<1e-12f) offset={};
    }
    void follow(GlovePose& g,const GlovePose& tracked) const {
        if(weight>=1) g.basis=tracked.basis;
        else if(weight>0) g.between(tracked,weight);
    }
};
} // namespace ac6
