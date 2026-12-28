#pragma once
// The square button in the stripes of the left panel, IFF OVERRIDE (docs/ally_lock.md). It does not stay down: every full
// push changes the switch of ally_lock.hpp, and the lamp under its cap shows what that says.
#include "ignition.hpp"

namespace ac6 {
struct AllyButton {
    // Supplied interior, in metres: the middle of the cap's face. The cap goes 4.5 mm into its bezel (cockpit.cpp).
    static constexpr Vec face{-.4535f,.57465f,.40898f},push{0,-.6707f,.74171f};
    static constexpr float cap=.0045f;
    static constexpr std::array<PushSpot,1> spots{{{0,face,push,.0140f,.0140f,.0133f,.0133f}}};
    // s: the red field of the centre display opens. A second push takes it back at once, lamp and all.
    static constexpr float opens=.25f,closes=.10f;
    float travel{};                         // 0..1 of `cap`
    float field{};                          // 0..1, the red field and the lamp
    bool hover{};
    int by=-1;                              // the hand that pushed it, in the update that says so
    // The hand that is on it, or -1: no other control may take that finger.
    int hand() const {return fingers[0].on?0:fingers[1].on?1:-1;}
    Vec aside(int i) const {return fingers[i].aside;}
    FingerTouch touch(int i) const {return fingers[i].on?FingerTouch{true,plus(face,scale(push,cap*travel)),push,fingers[i].depth}:FingerTouch{};}
    void release(){for(auto& f:fingers) f.gone();travel=0;hover=false;by=-1;stay={};}
    void show(float dt,bool on){
        if(dt>0) field=std::clamp(field+(on?dt/opens:-dt/closes),0.f,1.f);
    }
    // For the shader: whole part 0..255 the field, the rest the press.
    float packed() const {return std::floor(field*255.f+.5f)+.9f*std::clamp(travel,0.f,1.f);}
    // Once per stereo pair, with the hands as they are. True once for every push.
    bool update(const GlovePose (&poses)[2],float dt,bool live){
        by=-1;travel=0;hover=false;
        if(!live || !(dt>0 && dt<=.2f)){release();return false;}
        const int before=hand();
        bool clicked=false;
        for(int i=0;i<2;++i){
            auto& f=fingers[i];
            f.step(Ignition::point(poses[i],i,f.on),spots,poses[i].sway);
            hover|=f.over>=0;
            travel=std::max(travel,f.part());
            clicked|=f.fired;
            // One that is down already is not pushed again by the other hand.
            if(f.fired && by<0 && !(before>=0 && before!=i && fingers[before].held)) by=i;
        }
        travel=stay.see(travel,clicked,dt);
        return by>=0;
    }
private:
    PushFinger fingers[2];
    CapStay stay;
};
// AC6VR_TEST_IFF=1, for a run without hands: 4 s after the controls are live the button is pushed, at 9 s the alert of the
// other side comes, at 16 s the button is pushed again. Once per sortie.
struct AllyTrial {
    enum Act { None,Push,Warn };
    bool wanted{};
    float seconds{};
    Act step(float dt,bool live){
        if(!wanted) return None;
        if(!live){seconds=0;return None;}
        const float before=seconds;
        seconds+=dt>0 && dt<=.2f?dt:0;
        const auto passed=[&](float at){return before<at && seconds>=at;};
        return passed(4) || passed(16)?Push:passed(9)?Warn:None;
    }
};
} // namespace ac6
