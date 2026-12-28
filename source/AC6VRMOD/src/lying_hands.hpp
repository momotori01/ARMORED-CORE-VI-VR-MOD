#pragma once
// Controllers that were in the hands once and lie there now, while the player has the gamepad.
//
// Nearly everybody plays with one of the two (BACKLOG 110), but the controllers are often touched when the headset is put on, and
// from then on they are seen. The pilot's own hands follow the gamepad all the same (Display::padHands) once the controllers have
// neither been moved nor pressed for two seconds and something is done on the gamepad that was not so before. Whatever is pressed or
// gripped on a controller gives the cabin back to the real hands at once. A stick that does not come back to its middle is
// nothing done, and neither is letting go of something.
#include <Windows.h>
#include <Xinput.h>
#include <cstdint>
#include <cstdlib>
#include "controls.hpp"

namespace ac6 {
class LyingHands {
    static constexpr float moved=.05f;              // metres: less is the noise of a thing that lies there
    static constexpr int64_t still=2'000'000'000;   // ns
    static constexpr int pushed=8000;
    struct Place { Vec at{};bool known{}; } place[2];
    XINPUT_GAMEPAD rest{};                          // the gamepad when a controller was used last, less what was let go of since
    int64_t last{};
    bool pad{},begun{};
    static bool shut(const HandInput& h) noexcept {
        return h.pressure>=(h.force?.10f:.75f) || h.trigger>.3f || h.click || h.primary || h.secondary ||
               std::abs(h.stick.x)>.35f || std::abs(h.stick.y)>.35f;
    }
    bool fresh(const XINPUT_GAMEPAD& p) const noexcept {
        const auto far_=[](SHORT a,SHORT b){return std::abs(int(a)-int(b))>pushed;};
        const auto pull=[](BYTE a,BYTE b){return a>XINPUT_GAMEPAD_TRIGGER_THRESHOLD && b<=XINPUT_GAMEPAD_TRIGGER_THRESHOLD;};
        return (p.wButtons&~rest.wButtons) || pull(p.bLeftTrigger,rest.bLeftTrigger) || pull(p.bRightTrigger,rest.bRightTrigger) ||
               far_(p.sThumbLX,rest.sThumbLX) || far_(p.sThumbLY,rest.sThumbLY) || far_(p.sThumbRX,rest.sThumbRX) || far_(p.sThumbRY,rest.sThumbRY);
    }
    void ease(const XINPUT_GAMEPAD& p) noexcept {
        rest.wButtons&=p.wButtons;
        const auto back=[](auto& a,auto b){if(std::abs(int(b))<std::abs(int(a))) a=b;};
        back(rest.bLeftTrigger,p.bLeftTrigger);back(rest.bRightTrigger,p.bRightTrigger);
        back(rest.sThumbLX,p.sThumbLX);back(rest.sThumbLY,p.sThumbLY);back(rest.sThumbRX,p.sThumbRX);back(rest.sThumbRY,p.sThumbRY);
    }
public:
    // Once a frame. `plays`: the game has the gamepad's input and not the hands' (padPlays()). True: the hands are the gamepad's.
    bool step(const HandInput (&h)[2],const XINPUT_GAMEPAD& p,bool plays,int64_t now) noexcept {
        bool used=!begun,pressed=false;
        begun=true;
        for(int i=0;i<2;++i){
            if(!h[i].tracked && !(h[i].unseen>0)) continue;
            pressed|=shut(h[i]);
            if(!h[i].tracked) continue;
            const Vec d=minus(h[i].position,place[i].at);
            if(!place[i].known || dot(d,d)>moved*moved){place[i]={h[i].position,true};used=true;}
        }
        if(pressed || !plays) pad=false;
        if(used || pressed){last=now;if(!pad) rest=p;}
        ease(p);
        if(!pad && plays && now-last>=still && fresh(p)) pad=true;
        return pad;
    }
    void reset() noexcept {*this={};}
};
} // namespace ac6
