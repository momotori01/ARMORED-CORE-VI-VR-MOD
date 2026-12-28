// No device calls, screen capture, real input or external services.
#include "manual_menu.hpp"
#include <cstdio>
#include <vector>
using namespace ac6::menu;
#define REQUIRE(c) do{if(!(c)){std::printf("FAIL %d %s\n",__LINE__,#c);return 1;}}while(false)
int main(){
    std::vector<Event> events;
    Changes ch;
    auto add=[&](Event e){ events.push_back(e); };
    ch.sample(Pad,RB,0,0,add); REQUIRE(events.empty());
    ch.resume();
    ch.sample(Direct,Confirm|0xffff0000u|RB,3,49,add);
    ch.sample(Direct,Confirm,4,50,add);
    REQUIRE(events.size()==1 && events[0].action==0 && events[0].source==Direct);
    ch.sample(Direct,0,5,55,add);
    REQUIRE(events.size()==2 && !events.back().down && events.back().frame==5 && events.back().ms==55);
    ch.sample(Pad,RB,5,55,add);
    REQUIRE(events.back().action==6 && events.back().down);
    ch.sample(Pad,0,6,65,add);
    REQUIRE(events.size()==4 && !events.back().down);
    for(bool right:{false,true}){
        REQUIRE(!ch.stick(17999,-17999,right));
        auto d=ch.stick(-18000,18000,right);
        REQUIRE(d==unsigned(right?(RLeft|RUp):(LLeft|LUp)));
        ch.sample(Pad,d,7,70,add);
        REQUIRE(ch.stick(-12000,12000,right)==d);
        REQUIRE(!ch.stick(-11999,11999,right));
        ch.sample(Pad,0,8,75,add);
    }
    ch.pause();auto n=events.size();
    ch.sample(Pad,Back,9,80,add);
    ch.resume();
    ch.sample(Pad,Back,10,90,add);
    REQUIRE(events.size()==n);
    ch.sample(Pad,0,11,95,add);
    ch.sample(Pad,Back,12,100,add);
    REQUIRE(events.size()==n+1 && events.back().action==1);
    // No Present, foreground changes or a held button may extend the menu window.
    Changes timed;
    timed.resume();
    n=events.size();
    timed.sample(Direct,Confirm,123,299999,add);
    timed.sample(Pad,RB,123,299999,add);
    REQUIRE(events.size()==n+2);
    timed.sample(Direct,0,123,300000,add);
    timed.sample(Pad,0,123,300000,add);
    timed.pause();timed.resume();
    timed.sample(Direct,Back,124,300001,add);
    timed.sample(Pad,LB,124,300001,add);
    REQUIRE(events.size()==n+2);
    CombatLog late;
    late.start=310000;
    late.record({125,310000});late.record({126,489999});late.record({127,490000});
    REQUIRE(late.rows==2 && late.ended(490000));
    std::puts("PASS menu: 300s cutoff for both sources, focus rearm, separate late combat window");
    CombatLog log;
    log.start=25000;
    CombatSample s{900,25000,-32768,32767,0,100,false,false};
    log.record(s);log.record(s);REQUIRE(log.rows==1);
    s.r3=true;log.record(s);s.r3=false;log.record(s);
    REQUIRE(log.rows==3 && log.samples[1].r3 && !log.samples[2].r3);
    s.frame++;s.ms=204999;log.record(s);REQUIRE(log.rows==4);
    s.frame++;s.ms=205000;log.record(s);REQUIRE(log.ended(s.ms) && log.rows==4);
    log={};
    for(unsigned i=0;i<70000;++i){
        s.frame=i;s.ms=i;log.record(s);log.used=0;
    }
    REQUIRE(log.rows==65536 && log.ended(70000));
    std::puts("PASS combat: unchanged samples, R3 edges, 180 seconds, 65536 rows");
    std::puts("PASS manual: disabled, allowed actions, edges, relative clocks, dual sticks, focus rearm");
}
