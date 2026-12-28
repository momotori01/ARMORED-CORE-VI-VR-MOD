#pragma once
#include "training_view.hpp"

namespace ac6 {
// Veto only. Never returns a camera, pose or authorization. The caller has
// already checked the current ticket, owner, model, generation and mount.
// Compare the vehicle forward *before* eye travel, recentering and filtering.
class MountedStep {
    Vec last{};
    XrTime stamp{};
    bool accepted{};
public:
    bool allow(XrTime time,Vec forward) noexcept {
        if(time<=0 || !finite(forward) || !(std::abs(dot(forward,forward)-1)<.002f) || time<stamp)
            return false;
        if(time==stamp) return accepted && trainingview::closeTo(last,forward,.0001f);
        // One abrupt change drops this whole ticket. A second fresh, current
        // pose close to it can stand on its own. No interpolation or clamping.
        const bool continuous=!stamp || trainingview::closeTo(last,forward,1.3f);
        last=forward;
        stamp=time;
        accepted=continuous;
        return accepted;
    }
};

// Presentation never supplies game data. If the stability test disarms while
// the launcher is still enabled, retain ONLY a requirement for a new bind.
// No cached eyes, cockpit image, controls, source identity or HUD on a gap.
class SeatPresentation {
    bool required{},waiting{};
    uint64_t since{};
public:
    bool needsMount()const noexcept {return required;}
    bool flat(uint64_t now,bool enabled,bool armed,bool torso,bool drawn,bool eyeWritten) noexcept {
        const bool mounted=required || torso;
        if(!enabled) *this={};
        else if(armed && torso) required=true;
        if(!mounted) return !armed && !drawn;
        // A readback mismatch may clear drawn even though the game buffer
        // still contains the left eye. Never offer that buffer as a menu.
        if(drawn || eyeWritten){
            if(drawn && armed) waiting=false;
            return false;
        }
        if(!required) return !armed;
        // Release to the existing room-fixed panel after a bounded loss.
        // This decision does not start or extend a camera or input ticket.
        if(!waiting || now<since){waiting=true;since=now;}
        return now-since>=100;
    }
};
} // namespace ac6
