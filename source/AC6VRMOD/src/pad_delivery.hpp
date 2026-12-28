#pragma once
#include "switch_pulse.hpp"
#include <cstring>

namespace ac6 {
// Under the existing game-local pad lock, after caller/slot/diagnostic checks.
// A successful poll confirms only that this route was read. It cannot prove
// which actions the player assigned, nor that a simulation update used it.
class PadDelivery {
    struct Last {
        XINPUT_GAMEPAD state{};
        DWORD offered{},returned{};
        ULONGLONG when{};
        bool mixed{},virtualOnly{};
    };
    std::optional<Last> last;
    bool blank{};
public:
    void reset(){last.reset();blank=false;}
    bool recent(ULONGLONG now) const {
        return last && now-last->when<100;
    }
    // ARM TRACE needs proof that the weapons stay still. `held`: the game's own weapon actions
    // are stopped at their source, for every device (weapon_hold.hpp). Without it a poll of this
    // pad in the last 100 ms is the least, and only its triggers and shoulders are stopped.
    bool publish(SwitchPulse& overlay,const XINPUT_GAMEPAD* pad,ScanRequest scan,unsigned trace,
                 ULONGLONG now,bool foreground,bool available,bool steamActive=false,bool held=false,bool asked=false){
        if(!foreground || !available) reset();
        blank=!pad && foreground && available && last && last->virtualOnly;
        if(trace && (!available || !(held || recent(now)))){
            overlay.cancel();
            return false;
        }
        overlay.publish(pad,now,pad && foreground,scan,trace,steamActive,asked);
        return pad && foreground && available && overlay.accepted();
    }
    bool read(SwitchPulse& overlay,XINPUT_STATE& candidate,ULONGLONG now,bool focused,bool connected){
        const bool mixed=overlay.read(candidate,now,focused,connected);
        // Entering ARM TRACE deliberately publishes a single empty pair.
        // With a VR-only slot, that poll returns disconnected by design.
        // Never extend the original deadline, nor bridge real device loss.
        if(focused && !connected && !mixed && blank && recent(now)) return false;
        if(!focused || (!connected && !mixed)){
            reset();
            return mixed;
        }
        const DWORD offered=candidate.dwPacketNumber;
        auto& returned=candidate.dwPacketNumber;
        if(last && (mixed || last->mixed || last->returned!=last->offered)){
            // The raw packet number can catch up to the VR serial exactly as
            // a physical control wins. Equality-based consumers must see the
            // release. Preserve every control and repeated identical reads.
            static_assert(sizeof(XINPUT_GAMEPAD)==12);
            const bool same=std::memcmp(&last->state,&candidate.Gamepad,sizeof(candidate.Gamepad))==0;
            if(same && offered==last->offered) returned=last->returned;
            else if(!same && offered==last->returned) returned^=0x80000000u;
        }
        blank=false;
        last=Last{candidate.Gamepad,offered,returned,now,mixed,!connected};
        return mixed || offered!=returned;
    }
};
} // namespace ac6
