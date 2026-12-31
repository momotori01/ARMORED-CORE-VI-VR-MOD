#pragma once
#include "aux_switches.hpp"
#include "circle_turn.hpp"

namespace ac6 {
// CAB03's sloped radio panel, in seat metres. Input always comes from a
// free fingertip, independently of the gameplay XInput overlay.
struct VoicePanel {
    static constexpr Vec speaker{-.3921f,.6507f,.4884f};
    static constexpr Vec up{0,.74172f,.67070f},out{0,.67070f,-.74172f};
    static constexpr Vec socket{-.403183f,.57688f,.42016f};
    static constexpr Vec knob{-.390758f,.62029f,.45025f};
    // COM: the own voice and nothing else. Off, the microphone is closed and the friends are heard all the same.
    bool enabled{};
    // CAB03 handX.w, shared by the toggle and red (0) / green (1) LED.
    float lampSignal() const {return enabled?1.f:0.f;}
    float volume=.65f;
    static constexpr float sweep=5.05f;     // radians from nothing to all of it, as the panel is printed; the shader has the same
    // MUTE, the button at the speaker: the friends are not heard here. All else goes on: COM and VOL as they stand, the
    // own voice, every other sound.
    bool mute{};
    // These three are one state for the garage, AC TEST and every mission (the player, 2026-12-24): nothing but a hand
    // changes them. A shutdown cuts both voices off for a while (RadioDown) and moves none of them.
    void set(bool on){
        if(on==enabled) return;
        enabled=on;
        release();
    }
    Vec tip() const {
        return plus(socket,plus(scale(out,.03435f),scale(up,enabled?.0108f:-.0108f)));
    }
    void release(){owner=-1;for(auto& f:flicks) f.gone();for(auto& t:turns) t.gone();rolls.fill({});edge=0;carried.fill({});by=-1;}
    // Which digit turns the volume (0..1 index, 2..3 thumb, -1 none). One that only passes does not.
    int digit() const {return owner;}
    int by=-1;          // the hand that has just put the switch over, for one update
    bool taken[2]{};    // this hand has its finger in a start-up switch below, and may go on far past it: Cockpit::track
    Vec held[2]{};      // so far the hands come here from the real ones, for the index finger (HandStop::held). Before each update.
    bool adjusting() const {return owner>=0;}
    void update(const GlovePose (&poses)[2],float dt,bool live){
        by=-1;
        if(!live || !(dt>0 && dt<=.20f)){release();return;}
        // COM first: a finger that takes the lever along, whatever its speed; but not the one that is just turning the volume.
        for(int i=0;i<4;++i){
            const int side=i%2;
            const auto& g=poses[side];
            const bool thumb=i>=2;
            std::optional<Vec> tip_;
            // The thumb of a hand whose index finger points somewhere hangs beside it and means nothing. One that lies on its trigger points at nothing by that.
            if(!thumb) tip_=Ignition::point(g,side,owner==i);
            else if(owner!=side && (g.both || !Ignition::point(g,side)) && g.visible && g.basis.usable() && g.actuator[3]==0 && g.grip>=0 && g.grip<=1) tip_=minus(AuxSwitches::thumbtip(g,side),held[side]);
            if(tip_ && (!finite(*tip_) || taken[side])) tip_.reset();
            if(!tip_){
                flicks[size_t(i)].gone();
                turns[size_t(i)].gone();
                rolls[size_t(i)]={};
                carried[size_t(i)]={};
                if(owner==i) owner=-1;
                continue;
            }
            const float end=enabled?.0108f:-.0108f;
            if(owner==i) flicks[size_t(i)].gone();
            else if(flicks[size_t(i)].step(std::optional<Vec>(minus(*tip_,socket)),up,out,end,.03435f,!enabled,enabled,g.sway.at(*tip_))){
                    enabled=!enabled;
                    release();
                    by=side;
                    return;
            }
            // Small circles on the knob or right before it, no push (circle_turn.hpp). A real hand goes on past the panel, the one that is
            // seen stays on it (held): both count. Lifted, or away to the side, and it is over. What a finger does that has COM is not meant.
            const Vec dial=minus(*tip_,knob);
            const float x=dial.x,y=dot(dial,up),z=dot(dial,out),wide=std::sqrt(x*x+y*y);
            const bool mine=owner==i;
            auto& turn=turns[size_t(i)];
            auto& roll=rolls[size_t(i)];
            auto& by_cabin=carried[size_t(i)];      // the circles are the finger's own, and none of a panel that sways under it
            by_cabin=plus(by_cabin,g.sway.at(*tip_));
            if((owner>=0 && !mine) || flicks[size_t(i)].busy() || z>(mine?lifts:touches) || z<-deep || wide>(mine?leaves:round)){
                turn.gone();
                roll={};
                by_cabin={};
                if(mine) owner=-1;
                continue;
            }
            float by_=turn.turning()?0.f:roll.step(g,dt,wide,z);
            if(!roll.engaged) by_=turn.step(x-by_cabin.x,y-dot(by_cabin,up),dt);
            if(turn.turning() || roll.engaged) owner=i;
            if(owner!=i) continue;
            // Keep a detent at each hard end. A reverse of less than a
            // quarter of a percent is accumulated, never lost or buzzed.
            if(!mine) edge=0;
            const float next=std::clamp(volume+edge+by_/sweep,0.f,1.f);
            if((volume==1.f || volume==0.f) && std::abs(next-volume)<.0025f) edge=next-volume;
            else {volume=next;edge=0;}
        }
    }
private:
    // Metres: before its face, once it turns; behind it, for a hand that is seen where it is; from its middle, once it turns.
    static constexpr float touches=.014f,lifts=.023f,deep=.030f,round=.030f,leaves=.050f;
    // A fingertip resting on VOL can also roll the dial. Use the change
    // about the panel normal only, measured in the previous cabin pose.
    // A circle and a twist never add together during the same contact.
    struct Roll {
        Camera last{};
        float seconds{},pending{},play{};
        bool have{},engaged{};
        float step(const GlovePose& g,float dt,float radius,float depth){
            if(!engaged && (radius>.023f || depth<-.018f)){*this={};return 0;}
            const Camera& now=g.basis;
            const Camera before=last;
            last=now;
            if(!have || dt>.075f){have=true;pending=seconds=play=0;return 0;}
            const auto prior=[&](Vec v){
                if(!g.sway.moves) return v;
                Vec p=rotate(g.sway.back,{v.x,v.y,-v.z});
                return Vec{p.x,p.y,-p.z};
            };
            const Vec r=prior(now.right),u=prior(now.up),f=prior(now.forward);
            const float trace=dot(before.right,r)+dot(before.up,u)+dot(before.forward,f);
            if(!(trace>2.84f)){pending=seconds=play=0;return 0;}
            const auto spin=plus(cross(before.right,r),plus(cross(before.up,u),cross(before.forward,f)));
            const float angle=2.f*std::atan2(dot(spin,out),1.f+trace);
            constexpr float deg=.01745329252f;
            if(!engaged){
                seconds+=dt;
                pending+=angle;
                if(seconds<.04f || std::abs(pending)<3.f*deg)return 0;
                engaged=true;
                // First contact takes up the slack without jumping a notch.
                pending-=std::copysign(3.f*deg,pending);
            }else pending=angle;
            // Small angular backlash rejects tracking noise at rest. Do
            // not integrate into a hard stop: reversing is immediate.
            const float sum=play+pending;
            play=std::clamp(sum,-.32f*deg,.32f*deg);
            return (sum-play)*2.f;
        }
    };
    std::array<Roll,4> rolls{};
    std::array<LeverFlick,4> flicks{};
    std::array<CircleTurn,4> turns{};
    std::array<Vec,4> carried{};
    float edge{};
    int owner=-1;
};
}
