#pragma once
#include <cstdint>

namespace ac6::actest {
// Only for a stale automated trial. No device state or real input stamps.
// The first QPC is after the last accepted update, not the elapsed clock.
struct StrafeStale {
    unsigned frame{};
    uint64_t updated{},begin{},checked{},closed{};
    void update(unsigned current,uint64_t stamp) noexcept {
        if(!closed){frame=current;updated=stamp;}
    }
    void stop(uint64_t entered,uint64_t validated,uint64_t stopped) noexcept {
        if(!frame || !updated || closed || entered<updated || validated<entered || stopped<validated)return;
        begin=entered;checked=validated;closed=stopped;
    }
};

// Single trial, serialized by the garage guard. No device data, key codes,
// window identifiers or user activity. A zero neutral means unobserved.
class StrafeQpc {
    struct Pulse {
        uint64_t begin{},end{},neutral{};
    } pulses[4]{};
    bool finished{},invalid{};
    uint64_t last{};
public:
    // Called after producing the synthetic response. consumed is cumulative,
    // so even adjacent pulses on the same side are separate measurements.
    template<class Clock>
    void observe(unsigned consumed,int direction,Clock clock) noexcept {
        if(finished || invalid)return;
        const unsigned i=consumed==1?0:consumed==3?1:consumed==7?2:consumed==15?3:4;
        if(i>=4)return;
        auto& p=pulses[i];
        if(!direction && (!p.begin || p.neutral))return;
        if(direction && (direction!=(i<2?-1:1) || p.neutral)){invalid=true;return;}
        const uint64_t now=clock();
        if(!now || now<last){invalid=true;return;}
        last=now;
        if(!direction){p.neutral=now;return;}
        if(!p.begin)p.begin=now;
        p.end=now;
    }
    // Once, after the trial has closed. A missing neutral is never inferred
    // from a timeout, a later phase, focus loss or a motion guard.
    template<class Emit>
    void finish(Emit emit) {
        if(finished)return;
        finished=true;
        if(invalid)return;
        for(unsigned i=0;i<4;++i){
            const auto& p=pulses[i];
            if(p.begin)emit(i+1,i<2?-1:1,p.begin,p.end,p.neutral);
        }
    }
};
} // namespace ac6::actest
