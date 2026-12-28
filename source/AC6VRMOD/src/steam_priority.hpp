#pragma once
#include "manual_steam.hpp"

namespace ac6 {
// Read-only, Present thread only. Observe activity, not bindings. Nothing in
// this sample is copied into XInput, treated as an XR edge, or stored on disk.
class SteamPriority {
    unsigned held{};
public:
    bool active(menu::steam::Status status,const menu::steam::Sample& input) noexcept {
        namespace si=menu::steam;
        if(status==si::NoDevice){held=0;return false;}
        if(status==si::Ambiguous) return true;
        if(status!=si::Ok && status!=si::Partial && status!=si::NoAction && status!=si::OtherMode)
            return held!=0;
        unsigned known=0,pressed=0;
        for(unsigned i=0;i<2;++i){
            auto a=input.sticks[i];
            if(a.active!=1 || a.mode!=6 || !(std::abs(a.x)<=1.001f && std::abs(a.y)<=1.001f)) continue;
            known|=1u<<i;
            constexpr float threshold=7800.f/32768.f;
            if(std::abs(a.x)>threshold || std::abs(a.y)>threshold) pressed|=1u<<i;
        }
        for(unsigned i=0;i<std::size(input.buttons);++i){
            auto b=input.buttons[i];
            if(b.active!=1 || b.state>1) continue;
            known|=4u<<i;
            if(b.state) pressed|=4u<<i;
        }
        // Missing actions cannot clear an already observed press.
        held=(held&~known)|pressed;
        return held!=0;
    }
};
} // namespace ac6
