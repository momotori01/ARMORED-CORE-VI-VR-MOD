#pragma once
#include "arm_trace.hpp"
#include "pad.hpp"
#include "trace_dial.hpp"

namespace ac6::armtrace {
// CAB03, two orange rockers at the right edge of the sloped front console.
// Seat metres. The lower end is raised when off. Press the other end to undo.
class Panel {
    unsigned selected{};
    PushFinger fingers[2];
    void release(){for(auto& f:fingers) f.gone();dial.release();}
    // The end that stands out: that one is pushed, the other is down already.
    PushSpot spot(unsigned side) const {
        return {int(side),tip(side),scale(VoicePanel::out,-1),.0134f,.0134f,.0140f,.0140f};
    }
public:
    unsigned mask() const {return selected;}
    TraceDial dial;     // the wheel at their left: both at once
    bool red(unsigned i) const {return i<2 && (selected&(1u<<i));}
    static const char* label(unsigned i,bool japanese){
        if(i>1) return "";
        return japanese?(i?"右腕追従":"左腕追従"):(i?"R ARM TRACE":"L ARM TRACE");
    }
    static const char* warning(bool japanese){
        return japanese?"追従中は全武器停止":"ARM TRACE DISABLES ALL WEAPONS";
    }
    Vec aside(int i) const {return fingers[i].aside;}
    FingerTouch touch(int i) const {
        const auto& f=fingers[i];
        if(!f.on) return {};
        const unsigned k=unsigned(f.over);
        return {true,f.held?plus(pushed(k),scale(VoicePanel::out,low-high)):plus(tip(k),scale(VoicePanel::out,-std::min(f.depth,.004f))),
                scale(VoicePanel::out,-1),f.depth};
    }
    static Vec pivot(unsigned side){
        return plus({side?.47318f:.44637f,0,0},
                    plus(scale(VoicePanel::up,.6566f),scale(VoicePanel::out,.0795f)));
    }
    Vec tip(unsigned side) const {
        return plus(pivot(side),plus(scale(VoicePanel::up,red(side)?.0185f:-.0185f),
                                    scale(VoicePanel::out,high)));
    }
    // The end that has just gone down, where it stood before. A finger stays on that one until it is out again.
    static constexpr float high=.0104f,low=.0002f;      // an end out of the panel, up and down
    Vec pushed(unsigned side) const {
        const Vec from=minus(tip(side),pivot(side));
        return minus(tip(side),scale(VoicePanel::up,2*dot(from,VoicePanel::up)));
    }
    void reset(bool keepSelection=false){
        if(!keepSelection) selected=0;
        release();
    }
    // An arm that cannot be driven has no switch: it would only stop the weapons.
    void limit(unsigned arms){selected&=arms;}
    int by=-1;          // the hand that has changed a switch, in the update that says so
    // Once per pair, with the hands as they are. 27 mm apart: up to the middle between them each has its own.
    void update(const GlovePose (&poses)[2],float dt,bool live){
        by=-1;
        if(!live || !(dt>0 && dt<=.2f)){release();return;}
        const std::array<PushSpot,2> spots{spot(0),spot(1)};
        for(int i=0;i<2;++i){
            auto& f=fingers[i];
            // While it has the wheel, a finger has no rocker as well.
            const auto tip_=Ignition::point(poses[i],i,f.on || dial.on(i));
            const int drawn=dial.step(i,tip_,poses[i].sway);
            auto own=spots;
            if(f.held) own[size_t(f.over)].face=pushed(unsigned(f.over));
            f.step(dial.on(i)?std::nullopt:tip_,own,poses[i].sway);
            if(drawn && by<0){
                if(const unsigned to=drawn<0?both:0u;selected!=to){selected=to;by=i;}
                continue;
            }
            if(!f.fired || by>=0) continue;
            selected^=1u<<f.over;
            by=i;
        }
    }
};

// Use the existing Type A button mapping with both hands free. Stick motion
// replaces lever motion; it must not also fire scan, repair, boost or reset.
inline XINPUT_GAMEPAD pad(unsigned enabled,const Levers& levers,const Buttons (&buttons)[2],
                          AuxSwitches::Slot event=AuxSwitches::None,bool pause=false){
    if(!(enabled&both)) return switchPad(typeA(levers,buttons),event,pause);
    Levers sticks{};
    sticks.pushUp=true; // a thumb's stick looks as a gamepad's does, whatever is chosen for the stick of the cabin
    Buttons safe[2]{};
    for(int i=0;i<2;++i){
        auto v=buttons[i].stick;
        sticks.side[i].latched=true;
        if(std::abs(v.x)<=1 && std::abs(v.y)<=1) sticks.side[i].axis=v;
        sticks.side[i].thumb=true;
        safe[i].primary=buttons[i].primary;     // quick boost / jump
        safe[i].click=buttons[i].click;         // assault boost / target assist
    }
    return switchPad(typeA(sticks,safe),event==AuxSwitches::Scan?event:AuxSwitches::None,pause);
}

// Track actual XR releases before typeA hides the buttons of a free hand.
// The other controller, a missing action or a neutral XInput poll cannot
// release this guard. Stick travel must return to centre before it can
// turn back into a D-pad or boost command on leaving ARM TRACE.
class HandGate {
    bool trigger{},shoulder{},click{},direction{};
    bool thrust{},tracing{},deflected{},waitAxis{};   // thrust: quick boost and jump
    bool attached{};
public:
    // The stick means something else from now on: it has to come back first.
    void stickRests(){direction=true;}
    // And so do the lower button, and with `upper` the upper one: they have to be let go first.
    void buttonsRest(bool upper){thrust=true;shoulder=shoulder || upper;}
    // And the press of the stick with the lower button, where a menu or a film closes under the hand: on the lever and beside it they
    // rest by themselves, under ARM TRACE they went on (173).
    void pressesRest(){click=thrust=true;}
    // `quiet`: only the weapons have to be let go, for the answer to a question of the mission (choice_pad.hpp).
    // `flies`: the thumb moves the AC, with the stick on the glove (lever_detach.hpp). It is no key then: a command of the cabin, which has
    // the pad for a moment, does not stop it for longer than the lever, and it is pressed in as it leans.
    void filter(Buttons& b,const HandInput& h,bool lever,bool trace,bool isolated=false,bool quiet=false,bool flies=false){
        const auto q=h.rotation;
        // Out of sight, but on its stick, or free to fly with the thumb (ARM TRACE): the buttons need no place.
        const bool unseen=!h.tracked && h.unseen>0 && (lever || trace);
        if(!(unseen || (h.tracked && h.oriented)) || !finite(h.position) ||
           !(h.pressure>=0 && h.pressure<=1 && b.trigger>=0 && b.trigger<=1) ||
           !(std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1.f)<.001f)){
            trigger=shoulder=click=direction=true;
            thrust=waitAxis=deflected=true;
            tracing=trace;
            attached=false;
            b={};
            return;
        }
        // A free hand's last neutral sample cannot prove the weapon was
        // pressed after the grip latched. Require neutral on the lever.
        if(lever && !attached) trigger=shoulder=true;
        attached=lever;
        if(isolated || trace || !lever) trigger=shoulder=true;
        if((isolated && !flies) || trace || !lever) direction=true;
        if(quiet) trigger=shoulder=true;
        if(isolated || (!trace && !lever)) click=true;
        if(trigger){
            trigger=b.trigger>float(XINPUT_GAMEPAD_TRIGGER_THRESHOLD)/255.f;
            b.trigger=0;
        }
        if(!b.secondaryValid) shoulder=true;
        else if(!b.secondary) shoulder=false;
        if(shoulder) b.secondary=false;
        // A thumb that presses a stick in also leans on it. That is no repair kit and no boost, until it has come back.
        if(b.clickValid && b.click && !trace && !flies) direction=true;
        if(!b.clickValid) click=true;
        else if(!b.click) click=false;
        if(click) b.click=false;
        // A hidden quick boost/jump while reaching for the switch is not
        // a new press on entering hands-free control or regaining tracking.
        if(!b.primaryValid || isolated || (!trace && !lever)) thrust=true;
        if(b.primaryValid && !b.primary) thrust=false;
        if(thrust) b.primary=false;
        // A held D-pad or boost must not become translation or pitch.
        // A new deflection from a confirmed centred sample remains usable.
        if(isolated || (trace && !tracing && deflected)) waitAxis=true;
        tracing=trace;
        if(!b.stickValid || !(std::abs(b.stick.x)<=1 && std::abs(b.stick.y)<=1)){
            direction=waitAxis=deflected=true;
            b.stick={};
        }else{
            deflected=std::max(std::abs(b.stick.x),std::abs(b.stick.y))>.35f;
            if((trace && waitAxis) || (!trace && direction)) b.stick={};
            if(!deflected) direction=waitAxis=false;
        }
    }
};

// ARM TRACE stays on behind the game's own menu, where LB and RB turn the pages. With the weapons
// stopped where the game asks for them (`held`, weapon_hold.hpp) a menu gets the whole pad.
// Without that proof the pad is what keeps the weapons still, in a menu too.
constexpr unsigned padTrace(unsigned trace,bool menu,bool held){return menu && held?0:trace;}

// Apply even when SwitchPulse::read declined to merge a busy physical pad.
// Keep held triggers and shoulders disarmed until each has been released.
class WeaponGate {
    unsigned blocked{};
public:
    void engage(){blocked=15;}
    bool filter(unsigned enabled,XINPUT_GAMEPAD& p){
        constexpr WORD shoulders=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
        if(enabled&both) engage();
        if(!blocked) return false;
        bool changed=false;
        auto inhibit=[&](unsigned bit,BYTE& value){
            if(!(blocked&bit)) return;
            if(!(enabled&both) && value<=XINPUT_GAMEPAD_TRIGGER_THRESHOLD) blocked&=~bit;
            changed|=value!=0;
            value=0;
        };
        inhibit(1,p.bLeftTrigger);
        inhibit(2,p.bRightTrigger);
        WORD mute=WORD(((blocked&4)?XINPUT_GAMEPAD_LEFT_SHOULDER:0) |
                       ((blocked&8)?XINPUT_GAMEPAD_RIGHT_SHOULDER:0));
        if(!(enabled&both)){
            if(!(p.wButtons&XINPUT_GAMEPAD_LEFT_SHOULDER)) blocked&=~4u;
            if(!(p.wButtons&XINPUT_GAMEPAD_RIGHT_SHOULDER)) blocked&=~8u;
        }
        changed|=(p.wButtons&mute&shoulders)!=0;
        p.wButtons&=~mute;
        if(changed && (p.wButtons&XINPUT_GAMEPAD_DPAD_LEFT)){
            // Dropping only left would turn any other unblocked member
            // of a mixed purge into an attack. Require its release too.
            if(p.bLeftTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD) blocked|=1;
            if(p.bRightTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD) blocked|=2;
            if(p.wButtons&XINPUT_GAMEPAD_LEFT_SHOULDER) blocked|=4;
            if(p.wButtons&XINPUT_GAMEPAD_RIGHT_SHOULDER) blocked|=8;
            p.wButtons&=~(XINPUT_GAMEPAD_DPAD_LEFT|shoulders);
            p.bLeftTrigger=p.bRightTrigger=0;
        }
        return changed;
    }
};
} // namespace ac6::armtrace
