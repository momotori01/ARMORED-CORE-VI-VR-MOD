#pragma once
#include "arm_trace_controls.hpp"
#include "master_lever.hpp"

namespace ac6 {
// The glove in the picture goes to the control that its finger is on or makes for: 9 mm at most, sideways to a button, and all round to
// COM and VOL. What works the switches is the real fingertip; nothing here comes back to it. How deep the glove goes is not
// decided here (FingerTouch). Eased, because a lever's end jumps when it goes over.
class SwitchMagnet {
    Vec offset[2]{};
    static float ramp(float v){return std::clamp(v,0.f,1.f);}
public:
    // d = the fingertip from the face of a control of the sloped panel. Full pull within `full` metres to the
    // side of it, none from `none` on.
    static Vec pull(Vec d,float full,float none){
        const float z=dot(d,VoicePanel::out);
        const Vec side=minus(d,scale(VoicePanel::out,z));
        const float hold=ramp((none-std::sqrt(dot(side,side)))/(none-full))*ramp((.045f-z)/.030f)*ramp((z+.045f)/.015f);
        return scale(d,-hold*std::min(.55f,.009f/std::max(.001f,std::sqrt(dot(d,d)))));
    }
    static Vec radio(const VoicePanel& v,Vec p,bool turning){
        const Vec dial=pull(minus(p,VoicePanel::knob),.012f,.021f);     // it draws circles on the knob: these stay as large as they are
        return plus(turning?Vec{}:pull(minus(p,v.tip()),.015f,.028f),scale(VoicePanel::out,dot(dial,VoicePanel::out)));
    }
    Vec shift(int i) const {return offset[i];}      // so far the glove is from the real hand by it
    // Once per stereo pair after the panels. aside: what the buttons want of each hand. voice null = it takes no hand now.
    void update(GlovePose (&poses)[2],float dt,const Vec (&aside)[2],const VoicePanel* voice,const MasterLever* master=nullptr){
        // The lever beside COM, 37 mm from it: the finger goes to the nearer one.
        const auto also=[&](Vec want,Vec p){
            if(!master) return want;
            const Vec v=pull(minus(p,master->tip()),.015f,.028f);
            return dot(v,v)>dot(want,want)?v:want;
        };
        for(int i=0;i<2;++i){
            auto& g=poses[i];
            Vec want=aside[i];
            if(g.visible && g.basis.usable() && g.actuator[3]==0){
                const int digit=voice?voice->digit():-1;    // 0..1 index, 2..3 thumb of the left and right hand
                const bool mine=digit>=0 && digit%2==i;
                if(voice && g.index>=0 && g.index<=.45f && !(mine && digit>=2)){
                    Vec v=radio(*voice,Ignition::fingertip(g,i),mine && voice->adjusting());
                    if(!(mine && voice->adjusting())) v=also(v,Ignition::fingertip(g,i));
                    if(dot(v,v)>dot(want,want)) want=v;
                }
                if(voice && !Ignition::point(g,i) && g.grip>=0 && g.grip<=1 && !(mine && digit<2)){
                    Vec v=radio(*voice,AuxSwitches::thumbtip(g,i),mine && voice->adjusting());
                    if(!(mine && voice->adjusting())) v=also(v,AuxSwitches::thumbtip(g,i));
                    if(dot(v,v)>dot(want,want)) want=v;
                }
            }
            if(!finite(want)) want={};
            if(!(dt>=0 && dt<=.2f)) offset[i]={};
            else{
                // To a button at once: it is pushed 5 mm further on, a picture or two after the finger has come to it.
                const Vec lever=minus(want,aside[i]);
                offset[i]=plus(offset[i],scale(minus(want,offset[i]),1-std::exp(-dt/(dot(lever,lever)>0 || !(dot(want,want)>0)?.025f:.010f))));
            }
            if(!g.visible || g.actuator[3]!=0) offset[i]={};    // never away from a lever
            else g.basis.position=plus(g.basis.position,offset[i]);
        }
    }
};
} // namespace ac6
