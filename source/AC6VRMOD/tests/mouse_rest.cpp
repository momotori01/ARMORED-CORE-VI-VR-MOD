// src/mouse_rest.hpp: with the dashboard over the game the desk's mouse neither turns the AC nor uses a weapon, and the pilot comes
// back to the aim that was left; with the hands on the levers a knock against the mouse does nothing; who plays with the mouse keeps it.
#include "mouse_rest.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace {
using namespace ac6::mouserest;
#define CHECK(expr) do {if(!(expr)){std::fprintf(stderr,"mouse_rest:%d %s\n",__LINE__,#expr);std::exit(1);}} while(false)

// The game reads its mouse 200 times a second, the pictures come 90 times; what it reads turns the aim and pulls the triggers.
struct Desk {
    Rule rule{};
    Rule::In in{.cabin=true,.focus=true};
    uint64_t now{100000};
    long long aim{};
    int clicks{};
    Keep keep{};
    bool said_{true};
    // `ms` with the mouse at x, y counts a second.
    void run(int ms,int x=0,int y=0,bool click=false){
        for(int i=0;i<ms;++i){
            ++now;
            if(now%5==0){
                struct {int32_t ways[3];unsigned char button[8];} read{{x/200,y/200,0},{}};
                read.button[0]=click?0x80:0;
                pass(read.ways,sizeof read,now);
                aim+=read.ways[0]+read.ways[1];
                clicks+=read.button[0]!=0;
            }
            if(now%11==0 && said_){
                in.now=now;in.counts=said().counts.exchange(0);
                keep=rule.step(in);
                say(keep,now);
            }
        }
    }
    void hands(int ms){in.hands=in.held=true;run(ms);in.hands=false;}
};
void dashboard(){
    Desk d;
    d.hands(500);
    CHECK(d.keep==Keep::ways && d.aim==0);
    // 43 times: the dashboard opens, a note is written with the pointer, it closes, and the hand is still on the mouse.
    for(int i=0;i<43;++i){
        d.in.focus=false;
        d.run(40);                                              // the first moments
        d.run(900,20000,-9000,i%2==0);d.run(900,-15000,8000,true);d.run(300);
        CHECK(d.keep==Keep::all);
        d.in.focus=true;
        d.run(700,12000,3000);
        CHECK(d.aim==0 && d.clicks==0 && d.keep==Keep::ways);
        if(i%3==0) d.hands(100);
    }
    // The levers were let go before: the same, and what is done in the dashboard for long does not make a mouse player of anyone.
    d.in.held=false;d.run(3000);
    d.in.focus=false;d.run(5000,9000,9000);
    d.in.focus=true;d.run(100,9000,0);
    CHECK(d.aim==0 && d.keep==Keep::ways);
    // A key that is written there does not either.
    d.in.focus=false;d.in.keys=true;d.run(300);d.in.keys=false;d.in.focus=true;d.run(200,8000,0);
    CHECK(d.aim==0 && d.keep==Keep::ways);
}
void knock(){
    Desk d;
    d.hands(300);
    d.in.held=true;
    d.run(20000);d.run(3000,2000,1000);                         // the levers held still, and something pushes the mouse for long
    CHECK(d.aim==0 && d.keep==Keep::ways);
    // A gamepad: nobody holds a lever, and between two movements of the thumbs the mouse is pushed for a second.
    d.in.held=false;
    for(int i=0;i<5;++i){d.in.hands=true;d.run(200);d.in.hands=false;d.run(1200,3000,900);}
    CHECK(d.aim==0 && d.keep==Keep::ways);
    d.run(5000);
    for(int i=0;i<200;++i){d.run(45);d.run(5,200,-200);}         // a table that shakes: a count now and then
    CHECK(d.aim==0 && d.keep==Keep::ways);
    d.run(3000);d.run(150,30000,0);d.run(2000);                 // one push, far
    CHECK(d.aim==0 && d.keep==Keep::ways);
    // The buttons are not looked after here: with the focus they are the game's.
    d.run(50,0,0,true);
    CHECK(d.clicks>0);
}
void first(){
    // The levers are taken and nothing is done with them yet: the hands fly.
    Desk d;
    d.in.held=true;d.run(20);const auto at=d.aim;d.run(500,9000,0);
    CHECK(d.aim==at && d.keep==Keep::ways);
}
void desk(){
    // Keyboard and mouse from the start: as if this were not here.
    Desk d;
    d.run(1000,4000,0);
    CHECK(d.aim==4000 && d.keep==Keep::nothing);
    d.in.keys=true;d.run(500,4000,0);d.in.keys=false;d.run(1000,-6000,0,true);
    CHECK(d.aim==0 && d.clicks>100);
    // The dashboard stops it for this pilot as well; back in the game the mouse is there again.
    d.in.focus=false;d.run(20);d.run(1000,7000,0,true);
    const auto before=d.aim;const int shots=d.clicks;
    d.run(1000,7000,0,true);
    CHECK(d.aim==before && d.clicks==shots);
    d.in.focus=true;d.run(20);d.run(1000,3000,0);
    CHECK(d.aim>=before+3000);
    // The hands take over, lay the controllers down, and the mouse is taken in earnest: it is there within a second.
    d.hands(200);
    auto at=d.aim;
    d.run(400,5000,0);
    CHECK(d.aim==at);
    d.in.held=false;d.run(2000);d.run(1000,5000,0);
    CHECK(d.aim>at+1000 && d.keep==Keep::nothing);
    d.hands(100);at=d.aim;d.run(300,5000,0);
    CHECK(d.aim==at && d.keep==Keep::ways);
    // A key is enough, whatever the levers do.
    d.in.keys=true;d.run(30);d.in.keys=false;d.run(200,5000,0);
    CHECK(d.aim>at && d.keep==Keep::nothing);
}
void left(){
    // A menu, a page, the game's own view, the monitor: the mouse is what it was, with the dashboard open too.
    Desk d;
    d.hands(300);
    d.in.cabin=false;d.run(20);d.run(100,2000,0,true);
    CHECK(d.aim==200 && d.clicks==20 && d.keep==Keep::nothing);
    d.in.focus=false;d.run(100,2000,0,true);
    CHECK(d.aim==400 && d.clicks==40);
    d.in.cabin=d.in.focus=true;d.run(20);d.run(100,2000,0);
    CHECK(d.keep==Keep::ways && d.aim<=440);
    // No picture any more: nothing is held back for good.
    d.said_=false;d.run(1000);const auto at=d.aim;d.run(500,2000,0);
    CHECK(d.aim==at+1000);
    // The other fields of the record stay with the ways alone kept: the wheel and the buttons.
    say(Keep::ways,5);
    int32_t raw[5]{7,-9,120,int32_t(0x80),0};
    pass(raw,20,6);
    CHECK(raw[0]==0 && raw[1]==0 && raw[2]==120 && raw[3]==0x80);
    say(Keep::all,5);pass(raw,20,6);
    CHECK(raw[2]==0 && raw[3]==0);
    int32_t wide[4]{INT32_MIN,INT32_MAX,0,0};
    said().counts=0;pass(wide,16,1);
    CHECK(said().counts.load()==200000);
    Rule clock;                                                  // a clock that jumps
    for(const uint64_t t:{0ull,10ull,5ull,~0ull,3ull}) (void)clock.step({.now=t,.cabin=true,.focus=true,.counts=9});
}
}
int main(){
    dashboard();knock();first();desk();left();
    std::puts("mouse_rest OK: the dashboard 43 times without a move or a shot, a knock, a mouse player, menus");
}
