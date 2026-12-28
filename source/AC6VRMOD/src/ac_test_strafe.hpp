#pragma once
#include <cmath>
#include <cstdint>

namespace ac6::actest {
// A slow HUD readback can leave the first 32 valid seat samples running
// past 4.5 s. The keyboard trial is still neutral before 5 s. Require a
// confirmed seat before that deadline and on every frame thereafter.
struct StrafeSeat {
    bool seen{};
    bool accept(uint64_t ms,unsigned frame,uint64_t source,bool ground){
        if(!source)return !seen && ms<5000;
        if(!ground || !frame || source!=frame-1 || (!seen && ms>=5000))return false;
        seen=true;
        return true;
    }
};
// Single-use, flat AC TEST only. No button, menu, jump, yaw or trigger channel.
// Times are relative to the accepted OPERATION recording, never a window timer.
struct Strafe {
    uint64_t start{},last{};
    unsigned frame{},warm{},consumed{};
    bool closed{};
    float turnCamera{},turnSeat{};
    void stop(){closed=true;}
    bool fresh(uint64_t now)const{return last && now>=last && now-last<=100;}
    void update(uint64_t now,uint64_t elapsed,unsigned current,unsigned model,
                bool valid,bool atSpawn,float cameraX,float seatX){
        if(closed)return;
        if(!valid || !current || now<=elapsed || elapsed>=7950 ||
           (start && start!=now-elapsed)){stop();return;}
        if(!start)start=now-elapsed;
        if(elapsed<2500)return; // allow display probe to finish
        // Before any seat command can be issued, a long HUD readback may
        // interrupt warm-up. Discard the old run. Never bridge a frame gap.
        if(elapsed<4000 && frame && current==frame+1 && now>last && !fresh(now) && !consumed){
            warm=0;frame=0;last=0;
        }
        if(model!=8070 || !std::isfinite(cameraX) || !std::isfinite(seatX) ||
           std::abs(cameraX-seatX)>2 || std::abs(cameraX)>28 ||
           (frame && (current!=frame+1 || !fresh(now)))){stop();return;}
        if(elapsed<5000){
            if(!atSpawn){stop();return;}
            ++warm;
        }else if(warm<32 || (elapsed>=5140 && !(consumed&1)) ||
                 (elapsed<6800 && (cameraX<-.1f || seatX<-.1f)) ||
                 (elapsed>=5600 && elapsed<6800 && (cameraX<.4f || seatX<.4f)) ||
                 (elapsed>=5950 && !(consumed&2)) ||
                 (elapsed>=6940 && !(consumed&4)) ||
                 (elapsed>=6800 && (cameraX>turnCamera+.1f || seatX>turnSeat+.1f)) ||
                 (elapsed>=7400 && (turnCamera-cameraX<.4f || turnSeat-seatX<.4f)) ||
                 (elapsed>=7750 && !(consumed&8))){stop();return;}
        if(elapsed>=6500 && elapsed<6800){turnCamera=cameraX;turnSeat=seatX;}
        frame=current;last=now;
    }
    int read(uint64_t now,bool safe){
        if(closed || !start)return 0;
        if(!safe || now<start){stop();return 0;}
        // Allow a late first display readback plus the existing 200 ms grace.
        // A running sequence still has the original 100 ms freshness limit.
        if(!last && now-start<3700)return 0;
        if(last && now>=last && now-start<4000 && !consumed)return 0;
        if(!fresh(now)){stop();return 0;}
        const auto ms=now-start,issued=last-start;
        // Probe each default key briefly. A new, signed displacement in
        // both samples is mandatory before the longer pulse in that direction.
        if(issued>=5000 && ms<5140){consumed|=1;return -1;}
        if(issued>=5600 && ms<5950){consumed|=2;return -1;}
        if(issued>=6800 && ms<6940){consumed|=4;return 1;}
        if(issued>=7400 && ms<7750){consumed|=8;return 1;}
        return 0;
    }
};
}
