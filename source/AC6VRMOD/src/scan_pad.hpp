#pragma once
#include "scan_panel.hpp"
#include "pad.hpp"

namespace ac6 {
// Called under the existing pad lock. Carry only D-pad down across polls,
// never an axis, a trigger, or a previous frame's buttons.
class ScanDelivery {
    static constexpr WORD exclusive=XINPUT_GAMEPAD_DPAD_UP|XINPUT_GAMEPAD_DPAD_DOWN|
        XINPUT_GAMEPAD_DPAD_LEFT|XINPUT_GAMEPAD_DPAD_RIGHT|XINPUT_GAMEPAD_START|XINPUT_GAMEPAD_BACK;
    ULONGLONG began{};
    int owner=-1;
    bool seen{},publishedDown{};
public:
    void cancel(){owner=-1;seen=false;}
    void publish(ScanRequest request,const XINPUT_GAMEPAD& pad,ULONGLONG now){
        if(!request.live || (pad.wButtons&exclusive)){cancel();return;}
        if(seen || now-began>=50) cancel();
        if(owner<0 && (request.hand==0 || request.hand==1)){
            owner=request.hand;
            began=now;
        }
    }
    void checkHand(const HandInput (&hands)[2]){
        if(owner<0) return;
        const auto& h=hands[owner];
        const auto q=h.rotation;
        if(!h.tracked || !h.oriented || !finite(h.position) ||
           !(h.pressure>=0 && h.pressure<=1) || !std::isfinite(h.trigger) ||
           !(std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1.f)<.001f)) cancel();
    }
    void read(XINPUT_GAMEPAD& pad,ULONGLONG now,DWORD& serial){
        if(now-began>=50 || (pad.wButtons&exclusive)) cancel();
        const bool down=owner>=0;
        if(down){
            pad.wButtons|=XINPUT_GAMEPAD_DPAD_DOWN;
            seen=true;
        }
        if(down!=publishedDown){++serial;publishedDown=down;}
    }
};
} // namespace ac6
