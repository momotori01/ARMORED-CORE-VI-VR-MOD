#pragma once
#include "pad.hpp"
#include "scan_pad.hpp"
#include "arm_trace_controls.hpp"
#include "pad_turn.hpp"

namespace ac6 {
// Serialized by the existing pad lock. Only a successful game-side read counts.
// An intervening neutral VR frame may be bridged, never another action.
class SwitchPulse {
    ScanDelivery scan;
    armtrace::WeaponGate weaponGate;
    unsigned traceMask{};
    static constexpr ULONGLONG holdMs=50,timeoutMs=100;
    static constexpr WORD shoulders=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
    XINPUT_GAMEPAD value{},previous{};
    ULONGLONG published{},started{};
    std::optional<ULONGLONG> sampled;
    DWORD serial{};
    bool live{},pulse{},seen{};
    static constexpr WORD guarded=shoulders|XINPUT_GAMEPAD_LEFT_THUMB|XINPUT_GAMEPAD_RIGHT_THUMB|
                                  XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_B;
    WORD blockedButtons{};
    // D-pad down comes from the held lever stick. Panel scan edges use
    // ScanDelivery separately. An interruption is not a stick release.
    bool blockedDown{};
    void interruptDown(){
        if(previous.wButtons&XINPUT_GAMEPAD_DPAD_DOWN) blockedDown=true;
    }
    bool blockedLeft{},blockedRight{};
    bool steamBusy{};
    PadTurn turn;
    int source=-1;

    // An isolated command or a physical takeover interrupts a held VR weapon.
    // Resuming the old level would look like a second press to the game.
    void blockHeld(const XINPUT_GAMEPAD& vr){
        // Do not toggle assist or repeat boost, quick boost or jump after takeover.
        blockedButtons|=vr.wButtons&guarded;
        blockedLeft|=vr.bLeftTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
        blockedRight|=vr.bRightTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
    }
    void waitForRelease(XINPUT_GAMEPAD& vr){
        blockedButtons&=vr.wButtons;
        vr.wButtons&=~blockedButtons;
        auto mask=[](bool& blocked,BYTE& trigger){
            if(!blocked) return;
            blocked=trigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
            trigger=0;
        };
        mask(blockedLeft,vr.bLeftTrigger);
        mask(blockedRight,vr.bRightTrigger);
    }

    static bool same(const XINPUT_GAMEPAD& a,const XINPUT_GAMEPAD& b){
        return a.wButtons==b.wButtons && a.bLeftTrigger==b.bLeftTrigger &&
               a.bRightTrigger==b.bRightTrigger && a.sThumbLX==b.sThumbLX &&
               a.sThumbLY==b.sThumbLY && a.sThumbRX==b.sThumbRX && a.sThumbRY==b.sThumbRY;
    }
    static bool command(const XINPUT_GAMEPAD& p){
        // Only the exact isolated states produced by switchPad() may survive a frame.
        using A=AuxSwitches;
        if(same(p,switchPad({},A::None,true))) return true;
        for(int k=A::Scan;k<A::Count;++k)
            if(same(p,switchPad({},A::Slot(k),false))) return true;
        return false;
    }
    static bool busy(const XINPUT_GAMEPAD& p){
        return p.wButtons || p.bLeftTrigger>30 || p.bRightTrigger>30 ||
               std::abs(int(p.sThumbLX))>7800 || std::abs(int(p.sThumbLY))>7800 ||
               std::abs(int(p.sThumbRX))>7800 || std::abs(int(p.sThumbRY))>7800;
    }
    void set(const XINPUT_GAMEPAD& next){
        if(!live || !same(value,next)) ++serial;
        value=next;
        live=true;
    }
    void expire(ULONGLONG now){
        if(!live) return;
        if(now-published>=timeoutMs){
            interruptDown();
            // Timing out a sample is not evidence that a weapon was released.
            // Keep the release guard and the last ordinary VR input only.
            // Expire the sample, not the noncombat selection. A fresh
            // publication or explicit cancellation ends the selection.
            if(command(previous)) previous={};
            else blockHeld(previous);
            live=pulse=seen=false;
            value={};
            return;
        }
        // If a neutral publication already arrived while the switch was
        // unread, expose that release on the poll immediately after delivery.
        if(pulse && (now-started>=holdMs || (seen && same(previous,{})))){
            interruptDown();
            pulse=false;
            set({});
        }
    }
public:
    bool accepted() const {return live;}
    // The hands have the game, not a gamepad that is plugged in as well (pad_turn.hpp).
    bool handsTurn() const {return turn.theirs();}
    void cancel(){
        interruptDown();
        traceMask=0;
        scan.cancel();
        live=pulse=seen=false;
        value=previous={};
        source=-1;
        steamBusy=false;
        blockedButtons=0;
        blockedLeft=blockedRight=false;
    }
    // `asked`: a question of the mission stands (choice_pad.hpp). The D-pad's left is its answer then, never a purge.
    void publish(const XINPUT_GAMEPAD* pad,ULONGLONG now,bool focused,ScanRequest request={},unsigned trace=0,bool steamActive=false,
                 bool asked=false){
        if(!pad || !focused){cancel();return;}
        expire(now);
        if(asked && pulse && (value.wButtons&XINPUT_GAMEPAD_DPAD_LEFT)){
            // A purge of the frames before, perhaps not read yet, would answer it.
            pulse=seen=false;
            previous={};
            set({});
        }
        // No old purge/trigger pulse may cross into noncombat.
        if((trace&armtrace::both) && !traceMask){
            pulse=seen=false;
            previous={};
            ++serial;
        }
        traceMask=trace&armtrace::both;
        // The XR sync precedes rendering and GPU submission. A slow frame
        // must not restart the 100 ms input lifetime at publication.
        const auto stamp=sampled.value_or(now);
        sampled.reset();
        auto p=*pad;
        if(traceMask){
            // Arm the physical guard even if a full on/off cycle falls
            // between game polls. Keep the VR channel separate.
            weaponGate.engage();
            p.bLeftTrigger=p.bRightTrigger=0;
            p.wButtons&=~(asked?shoulders:shoulders|XINPUT_GAMEPAD_DPAD_LEFT);
        }
        if(now-stamp>=timeoutMs){
            interruptDown();
            if(p.wButtons&XINPUT_GAMEPAD_DPAD_DOWN) blockedDown=true;
            if(!command(p)) blockHeld(p);
            scan.cancel();
            live=pulse=seen=false;
            value=previous={};
            return;
        }
        const auto priorStamp=published;
        published=stamp;
        steamBusy=steamActive;
        if(steamBusy){
            // Cancel unread pulses without releasing the physical weapon
            // guard. Never turn a purge into a held trigger or a later chord.
            interruptDown();
            if(p.wButtons&XINPUT_GAMEPAD_DPAD_DOWN) blockedDown=true;
            // An isolated switch frame hides the prior level. It cannot
            // prove that jump, boost or a weapon was actually released.
            const auto& held=command(p)?previous:p;
            if(!command(held)) blockHeld(held);
            scan.cancel();
            pulse=seen=false;
            previous={};
            set({});
            return;
        }
        scan.publish(request,p,now);
        if(p.wButtons&XINPUT_GAMEPAD_DPAD_DOWN){
            if(blockedDown) p.wButtons&=~XINPUT_GAMEPAD_DPAD_DOWN;
        }else if(command(p)) interruptDown();
        else blockedDown=false;
        bool isolated=command(p);
        if(!isolated && (p.wButtons&XINPUT_GAMEPAD_DPAD_LEFT) &&
           ((p.wButtons&shoulders) || p.bLeftTrigger || p.bRightTrigger)){
            // Never turn malformed chords into either a purge or a weapon press.
            cancel();
            return;
        }
        // A command may include a weapon of its own. It neither releases
        // a blocked control nor establishes a new held weapon.
        // The scan of the left stick by itself hides nothing: what is not in it has been let go, and may be pressed again at once.
        if(isolated && p.wButtons!=XINPUT_GAMEPAD_DPAD_DOWN){
            if(!command(previous)) blockHeld(previous);
        }else waitForRelease(p);
        bool repeated=isolated && same(previous,p);
        previous=p;
        if(pulse && !seen && same(p,{})){
            // Bridged idle cannot extend a delayed purge's original sample.
            published=priorStamp;
            return;
        }
        // A sustained stick-down scan is indistinguishable from the scan switch.
        // Preserve the live stick level, but never extend pause or purge commands.
        if(repeated && p.wButtons!=XINPUT_GAMEPAD_DPAD_DOWN) return;
        if(!repeated) seen=false;
        pulse=isolated;
        if(pulse){started=now;source=-1;}
        set(p);
    }
    // The next XR sample arrives after submission and before the next
    // Cockpit::track. Keep the emitting hand across bridged neutral frames.
    void checkHand(const HandInput (&hands)[2],const AuxSwitches& aux,const Ignition& ignition){
        scan.checkHand(hands);
        if(!pulse || seen) return;
        if(source<0) source=ignition.pausePulse?ignition.pauseHand():aux.pulseHand();
        if(source<0) return; // Stick-down scan has no switch owner.
        const auto& h=hands[source];
        auto q=h.rotation;
        if(h.tracked && h.oriented && finite(h.position) && h.pressure>=0 && h.pressure<=1 &&
           h.trigger>=0 && h.trigger<=1 &&
           std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1.f)<.001f) return;
        pulse=false;
        set({});
    }
    // Called on the next sync, before Cockpit::track and the next publication.
    // Re-evaluate the real grip on a copy. Only withdraw ordinary VR weapons
    // here. Never create a new press or split an intentional purge chord.
    // `gloves`: the hands whose stick is on the glove (LeverDetach::gloves). No lever answers for their weapons.
    void observe(const HandInput (&hands)[2],const Buttons (&buttons)[2],const Levers& levers,
                 const XrPosef& panel,ULONGLONG sampleMs,const AuxSwitches& aux,const Ignition& ignition,
                 const XINPUT_GAMEPAD* menu=nullptr,unsigned gloves=0){
        sampled=sampleMs;
        checkHand(hands,aux,ignition);
        if(menu){
            // The levers have no say in a menu, where the controllers are a gamepad.
            // Only what they no longer hold is withdrawn.
            if(!live || pulse || traceMask) return;
            auto next=value;
            next.wButtons&=menu->wButtons;
            if(!menu->bLeftTrigger) next.bLeftTrigger=0;
            if(!menu->bRightTrigger) next.bRightTrigger=0;
            if(!same(next,value)) set(next);
            return;
        }
        if(!live || pulse || traceMask || !(value.bLeftTrigger || value.bRightTrigger ||
                                          (value.wButtons&shoulders))) return;
        auto next=value;
        for(int i=0;i<2;++i){
            auto grip=levers.side[i];
            const auto& hand=hands[i];
            const auto q=hand.rotation;
            const bool held=grip.latched;
            grip.update(hand,grips[i],panel,levers.toggle);
            const bool glove=(gloves&1u<<i)!=0;
            const bool valid=(glove || (held && grip.latched)) && (hand.oriented || hand.unseen>0) &&
                std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1.f)<.001f;
            if(!valid || !(hand.trigger>float(XINPUT_GAMEPAD_TRIGGER_THRESHOLD)/255.f && hand.trigger<=1))
                (i?next.bRightTrigger:next.bLeftTrigger)=0;
            if(!valid || !(glove?(gloves&4u<<i)!=0:buttons[i].secondaryValid && buttons[i].secondary))
                next.wButtons&=~(i?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER);
        }
        if(!same(next,value)) set(next);
    }
    bool read(XINPUT_STATE& state,ULONGLONG now,bool focused,bool connected=true){
        if(!focused){cancel();return false;}
        expire(now);
        const auto lying=state.Gamepad;
        auto vr=value;
        bool hands=live && !steamBusy;
        if(!connected || steamBusy) turn.reset();
        // A switch of the cabin goes through whoever has the game, and does not change it.
        else hands=turn.step(hands && !pulse?&vr:nullptr,state.Gamepad,now) || (hands && pulse);
        // Only a real physical sample can release a physical control.
        // Test priority before filtering, so a held weapon still wins the
        // channel. A later VR purge cannot masquerade as physical input.
        const bool taken=!hands && busy(state.Gamepad);
        const bool weapons=connected && weaponGate.filter(traceMask,state.Gamepad);
        if(hands) state.Gamepad={};     // also while they are out of sight for a moment: the gamepad lies there as before
        const bool changed=weapons || !same(lying,state.Gamepad);
        if(!live || taken || steamBusy){
            scan.cancel();
            if(live && steamBusy){
                interruptDown();
                if(!pulse) blockHeld(value);
                pulse=false;
                set({});
            }
            if(changed) state.dwPacketNumber+=serial;
            return changed;
        }
        if(pulse){
            state.Gamepad=value;
            seen=true;
        }else if(hands) state.Gamepad=vr;
        scan.read(state.Gamepad,now,serial);
        state.dwPacketNumber+=serial;
        return true;
    }
};
} // namespace ac6
