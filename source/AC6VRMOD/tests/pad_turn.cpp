// Whose turn it is (pad_turn.hpp), by itself and through the delivery of pad.cpp: the hands beside a gamepad that lies there off
// its middle, a gamepad beside VR controllers that lie there, and going over from one to the other.
#include "pad_delivery.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define CHECK(e) do{if(!(e)){std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#e);std::exit(1);}}while(0)
using namespace ac6;
namespace {
using Pad=XINPUT_GAMEPAD;
constexpr Pad idle{};
constexpr WORD A=XINPUT_GAMEPAD_A,B=XINPUT_GAMEPAD_B,Up=XINPUT_GAMEPAD_DPAD_UP;
bool same(const Pad& a,const Pad& b){return !std::memcmp(&a,&b,sizeof a);}
// The VR side at 90 Hz and the game at 60, as pad.cpp has them.
struct Seat {
    SwitchPulse overlay;PadDelivery path;
    ULONGLONG now=1000;
    DWORD packet=5;
    Pad hands{},lap{},got{};
    bool live=true,plugged=true;
    void poll(){
        now+=16;
        if(live) path.publish(overlay,&hands,{},0,now-3,true,true);else path.publish(overlay,nullptr,{},0,now-3,true,true);
        XINPUT_STATE s{++packet,plugged?lap:idle};
        const bool in=path.read(overlay,s,now,true,plugged);
        got=in || plugged?s.Gamepad:idle;
    }
    void run(unsigned ms){for(const auto to=now+ms;now<to;) poll();}
    // At every poll from here on, not only at the last.
    void sees(const Pad& p,unsigned ms=300){for(const auto to=now+ms;now<to;){poll();CHECK(same(got,p));}}
};
const Pad lying[]={{0,0,0,9000,-3000},{0,0,0,0,0,-20000,12000},{0,0,0,32767,0},{0,90,0},{0,0,255},{B},{Up,40,0,-15000,9000,8000,-9000}};
const Pad acts[]={{0,0,0,-20000,32767},{0,0,0,0,0,32767,-12000},{0,255,0},{0,0,200},{A},{Up},{XINPUT_GAMEPAD_X,0,255,0,30000,-16000,0}};
// The user's evening: a gamepad plugged in that nobody touches. Every control of the hands counts, at once and unmixed.
void lever(){
    for(auto& lap:lying) for(auto& act:acts){
        Seat s;s.lap=lap;
        s.run(400);
        s.hands=act;s.sees(act);
        s.hands=idle;s.sees(idle,1500);          // nothing of what lies there comes through between two moves, either
        s.hands=act;s.sees(act);
        for(int n=0;n<200;++n){                  // it lies in a lap: a little noise
            s.lap=lap;s.lap.sThumbLX=SHORT(std::clamp(lap.sThumbLX+(n%7-3)*500,-32767,32767));
            s.poll();CHECK(same(s.got,act));
        }
        s.live=false;s.sees(idle,1000);          // the dashboard is open, or the hands are out of sight
        s.live=true;s.hands=act;s.sees(act);
    }
    // A lever held for a long time is a lever in use, also when the gamepad falls off the lap.
    Seat s;s.hands={0,0,0,1000,30000};
    for(int n=0;n<2000;++n){s.hands.sThumbLY=SHORT(28000+n%5*900);s.lap=n%300>250?Pad{A,0,255,-32767,0}:idle;s.poll();CHECK(same(s.got,s.hands));}
}
// Only a gamepad. The controllers lie there switched on: their sticks do not come back all the way, a trigger touches something.
void gamepad(){
    const Pad table[]={{},{0,0,0,3932,0},{0,0,0,0,-6500,3000,0},{0,51,0},{0,0,100,2000,0}};
    for(auto& hands:table) for(auto& act:acts){
        Seat s;s.hands=hands;
        s.run(700);
        s.lap=act;s.sees(act,2000);
        s.lap=idle;s.sees(idle);
        s.lap=act;s.sees(act);
        for(int n=0;n<200;++n){s.hands=hands;s.hands.sThumbLX=SHORT(hands.sThumbLX+(n%5-2)*150);s.poll();CHECK(same(s.got,act));}
        s.live=false;s.sees(act);s.live=true;s.sees(act);
    }
    // Without any VR controller nothing is changed at all.
    for(auto& act:acts){Seat s;s.live=false;s.lap=act;s.sees(act);}
    // A controller fell on its trigger or its stick: ten seconds, and the gamepad has the game again.
    for(Pad stuck:{Pad{0,0,255},Pad{0,0,0,0,32767},Pad{A}}){
        Seat s;s.hands=stuck;s.run(11000);
        s.lap={Up};s.sees({Up},3000);
        s.lap=idle;s.sees(idle);
        s.hands.wButtons^=B;s.poll();              // somebody takes it up
        auto now=s.hands;
        now.wButtons&=B;now.bLeftTrigger=now.bRightTrigger=0; // what it has been lying on counts once it was let go
        CHECK(same(s.got,now));
    }
}
// From one to the other: at once, nothing jumps and nothing stays pressed.
void over(){
    for(auto& hold:acts){
        Seat s;
        s.lap=hold;s.sees(hold);
        s.hands={0,0,0,0,30000};s.sees(s.hands);   // the gamepad's trigger is still held: out of the game now
        s.hands=idle;s.sees(idle,1200);            // and does not come back by itself
        const bool button=hold.wButtons!=B;
        s.lap.wButtons=WORD(hold.wButtons|(button?B:A));
        s.run(40);
        auto want=s.lap;want.wButtons=button?B:A;want.bLeftTrigger=want.bRightTrigger=0;
        CHECK(same(s.got,want));                   // the new press counts, the old one not before it was let go
        s.lap=idle;s.sees(idle);
        s.lap=hold;s.sees(hold);
    }
    // Half a second belongs to the hands: a gamepad put down then does not walk off with the AC.
    Seat s;s.hands={0,0,0,0,30000};s.run(100);s.hands=idle;s.poll();
    s.lap={A};s.sees(idle,400);s.run(200);CHECK(same(s.got,{A}));
    // The lever was held when the dashboard came. The player goes on with the gamepad, closes it, and the hands are empty.
    s={};s.hands={0,0,0,0,32767};s.run(100);s.live=false;s.run(700);
    s.lap={0,0,0,0,30000};s.sees(s.lap,2000);
    s.live=true;s.hands=idle;s.sees(s.lap,2000);
    // The stick of the gamepad was pushed when the hands took over. Let go and pushed again it counts as before.
    s={};s.lap={0,0,0,0,32767};s.sees(s.lap);s.hands={0,0,0,0,-32767};s.sees(s.hands);s.hands=idle;s.run(600);
    s.lap=idle;s.sees(idle);s.lap={0,0,0,0,32767};s.sees(s.lap);
    // Taken out: the hands go on. Put in again, too.
    s={};s.lap={0,0,0,9000};s.hands={0,0,0,0,30000};s.run(100);s.plugged=false;s.sees(s.hands);s.plugged=true;s.sees(s.hands);
}
// A switch of the cabin reaches the game whoever has it, and the gamepad has its game back after it.
void console(){
    for(int k=AuxSwitches::None;k<AuxSwitches::Count;++k){
        const auto press=switchPad({},AuxSwitches::Slot(k),k==AuxSwitches::None);
        for(auto& lap:{Pad{0,0,0,0,30000},Pad{0,0,0,9000},idle}){
            Seat s;s.lap=lap;s.run(300);CHECK(same(s.got,lap));
            s.hands=press;s.poll();CHECK(same(s.got,press));
            s.hands=idle;s.run(120);s.sees(lap);
        }
    }
}
}
int main(){
    lever();gamepad();over();console();
    std::puts("pad turn ok: the hands beside 7 ways a gamepad lies there, a gamepad beside 5 of the controllers, 7 ways over, every switch");
}
