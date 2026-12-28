// Left and right in the lobby's list: what of the pad counts, what the game does not get meanwhile, and how fast a held
// button counts.
#include "coop_lobby_screen.hpp"
#include "pad.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"lobby hand line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
XINPUT_GAMEPAD pad(WORD buttons,int lx=0,int ly=0){XINPUT_GAMEPAD p{};p.wButtons=buttons;p.sThumbLX=SHORT(lx);p.sThumbLY=SHORT(ly);return p;}
bool is(const ac6::PadSides& s,bool left,bool right){return s.left==left && s.right==right;}
}
int main(){
    using ac6::sidesOf;using ac6::withoutSides;
    CHECK(is(sidesOf(pad(0)),false,false) && is(sidesOf(pad(XINPUT_GAMEPAD_DPAD_LEFT)),true,false) && is(sidesOf(pad(XINPUT_GAMEPAD_DPAD_RIGHT|XINPUT_GAMEPAD_A)),false,true));
    CHECK(is(sidesOf(pad(0,-32768)),true,false) && is(sidesOf(pad(0,32767,20000)),false,true) && is(sidesOf(pad(0,15000)),false,false));
    CHECK(is(sidesOf(pad(0,25000,-30000)),false,false));                 // rather down: that is the cursor's
    {auto p=pad(XINPUT_GAMEPAD_DPAD_LEFT|XINPUT_GAMEPAD_A,-32768,100);p.bRightTrigger=9;CHECK(withoutSides(p) && p.wButtons==XINPUT_GAMEPAD_A && !p.sThumbLX && p.sThumbLY==100 && p.bRightTrigger==9);}
    {auto p=pad(XINPUT_GAMEPAD_DPAD_DOWN,2000,-30000);CHECK(!withoutSides(p) && p.sThumbLX==2000 && p.wButtons==XINPUT_GAMEPAD_DPAD_DOWN);}
    {auto p=pad(XINPUT_GAMEPAD_B);CHECK(!withoutSides(p));}
    using ac6::coopnative::Nudge;
    {   // Held for a second and a half: at once, after 0.4 s, then ten a second.
        Nudge n;int sum=0,first=0;CHECK(!n.step(false,false,false,900));
        for(uint64_t t=1000;t<2500;t+=10){const int s=n.step(true,false,true,t);sum+=s;if(t==1000) first=s;}
        CHECK(first==1 && sum==12);
        CHECK(!n.step(true,false,false,2500) && n.step(true,true,false,2510)==-1 && !n.step(true,true,false,2520));
        CHECK(n.step(true,false,true,2530)==1);                          // straight to the other side
        CHECK(!n.step(true,true,true,2540));                             // both: nothing
    }
    {   // What is held while the cursor comes was not meant for the list.
        Nudge n;CHECK(!n.step(false,true,false,0));for(uint64_t t=0;t<2000;t+=50) CHECK(!n.step(true,true,false,t));
        CHECK(!n.step(true,false,false,2000) && n.step(true,true,false,2010)==-1);
    }
    std::puts("lobby hand: sides of the pad, what the game gets, repeat ok");
}
