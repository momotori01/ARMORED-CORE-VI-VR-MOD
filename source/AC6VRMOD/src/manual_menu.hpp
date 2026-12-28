#pragma once
#include <array>
#include <cstdint>

namespace ac6::menu {
enum Action : unsigned {
    Confirm=1,Back=2,Up=4,Down=8,Left=16,Right=32,RB=64,LB=128,
    LUp=256,LDown=512,LLeft=1024,LRight=2048,RUp=4096,RDown=8192,RLeft=16384,RRight=32768
};
inline constexpr const char* names[]={"confirm","back","up","down","left","right","RB","LB",
    "LS_up","LS_down","LS_left","LS_right","RS_up","RS_down","RS_left","RS_right"};
using Sink=void(*)(unsigned);
inline constexpr unsigned directFailed=1u<<31; // Status only, no key data.
using Connect=bool(*)(Sink);
enum Source:unsigned { Pad,Direct };
struct CombatSample {
    unsigned frame{};
    uint64_t ms{};
    int16_t lx{},ly{},rx{},ry{};
    bool r3{},l3{};
};
struct CombatLog {
    static constexpr uint64_t duration=180000;
    static constexpr unsigned limit=65536;
    uint64_t start{};
    unsigned rows{},used{},dropped{};
    std::array<CombatSample,256> samples{};
    CombatSample last{};
    bool ended(uint64_t now) const {
        return rows>=limit || now<start || now-start>=duration;
    }
    void record(CombatSample e){
        if(ended(e.ms)) return;
        if(rows && e.frame==last.frame && e.lx==last.lx && e.ly==last.ly &&
           e.rx==last.rx && e.ry==last.ry && e.r3==last.r3 && e.l3==last.l3) return;
        if(used==samples.size()){++dropped;return;}
        samples[used++]=last=e;
        ++rows;
    }
};
struct Event {
    unsigned frame;
    uint64_t ms;
    Source source;
    unsigned action;
    bool down;
};
struct Changes {
    // From garage detection, including time with the game in the background.
    static constexpr uint64_t duration=300000;
    unsigned last[2]{},wait[2]{};
    bool active{};
    void pause(){
        active=false;
        last[0]=last[1]=0;
        wait[0]=wait[1]=0xffffu;
    }
    void resume(){active=true;}
    unsigned stick(int x,int y,bool right) const {
        auto on=[&](int v,unsigned bit){return v>=(last[Pad]&bit?12000:18000)?bit:0u;};
        return on(y,right?RUp:LUp)|on(-y,right?RDown:LDown)|
               on(-x,right?RLeft:LLeft)|on(x,right?RRight:LRight);
    }
    template<class Write>
    void sample(Source s,unsigned mask,unsigned frame,uint64_t ms,Write write){
        // Input callbacks may continue while Present is stalled.
        if(!active || ms>=duration) return;
        mask&=s==Direct?63u:65535u;
        wait[s]&=mask;
        mask&=~wait[s];
        auto changed=mask^last[s];
        last[s]=mask;
        for(unsigned i=0;i<16;++i) if(changed&(1u<<i))
            write(Event{frame,ms,s,i,(mask&(1u<<i))!=0});
    }
};
}
