// REBOOT in the cabin: the game gets nothing of the pad, the keyboard and the mouse but what opens its menu (input_rest.hpp), by the
// two places through which all of it goes (menu_input.hpp).
#include "menu_input.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"input_rest line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace ac6;
namespace {
bool still(const XINPUT_GAMEPAD& p,WORD but=0){return p.wButtons==but && !p.bLeftTrigger && !p.bRightTrigger && !p.sThumbLX && !p.sThumbLY && !p.sThumbRX && !p.sThumbRY;}
void pads(){
    menuinput::PadRest r;
    XINPUT_GAMEPAD p{};
    p.wButtons=0xFFFF;p.bLeftTrigger=255;p.bRightTrigger=200;p.sThumbLX=-32768;p.sThumbLY=30000;p.sThumbRX=9000;p.sThumbRY=-9000;
    const auto all=p;
    CHECK(!r.step(p,false) && !std::memcmp(&p,&all,sizeof p));      // the AC runs: untouched
    CHECK(r.step(p,true) && still(p,XINPUT_GAMEPAD_START));
    p=all;CHECK(r.step(p,false) && still(p,XINPUT_GAMEPAD_START));  // the power is on, all of it still held
    p={};p.wButtons=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_RIGHT_SHOULDER;p.sThumbLX=9000;p.bLeftTrigger=40;p.sThumbRX=100;
    CHECK(r.step(p,false) && still(p)==false && p.sThumbRX==100 && !p.wButtons && !p.sThumbLX && !p.bLeftTrigger);
    p={};p.wButtons=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_X;p.sThumbRX=20000;p.bRightTrigger=255;
    CHECK(r.step(p,false) && p.wButtons==XINPUT_GAMEPAD_X && p.sThumbRX==20000 && p.bRightTrigger==255);     // let go of before, or new
    p={};(void)r.step(p,false);
    p=all;CHECK(!r.step(p,false) && !std::memcmp(&p,&all,sizeof p));
    // Whatever is pressed: nothing but START, and after it nothing without a fresh press.
    std::mt19937 dice(145);
    for(int n=0;n<200000;++n){
        XINPUT_GAMEPAD q{};
        q.wButtons=WORD(dice());q.bLeftTrigger=BYTE(dice());q.bRightTrigger=BYTE(dice());
        q.sThumbLX=SHORT(dice());q.sThumbLY=SHORT(dice());q.sThumbRX=SHORT(dice());q.sThumbRY=SHORT(dice());
        const auto was=q;
        (void)r.step(q,true);
        CHECK(still(q,was.wButtons&XINPUT_GAMEPAD_START));
        q=was;(void)r.step(q,false);
        CHECK(!(q.wButtons&~XINPUT_GAMEPAD_START) && q.bLeftTrigger<=XINPUT_GAMEPAD_TRIGGER_THRESHOLD && q.bRightTrigger<=XINPUT_GAMEPAD_TRIGGER_THRESHOLD &&
              std::abs(int(q.sThumbLX))<=8000 && std::abs(int(q.sThumbLY))<=8000 && std::abs(int(q.sThumbRX))<=8000 && std::abs(int(q.sThumbRY))<=8000);
        q={};(void)r.step(q,false);
    }
}
// A tutorial window of the game waits unseen (BACKLOG 197): START and Escape rest as well, and say that they were pressed.
void window(){
    constexpr WORD start=XINPUT_GAMEPAD_START;
    menuinput::PadRest r;
    XINPUT_GAMEPAD p{};
    const auto give=[&](WORD b,bool rests,bool all){p={};p.wButtons=b;(void)r.step(p,rests,all);return p.wButtons;};
    CHECK(give(start,true,false)==start && !r.asked());             // held since before the window: no press for it, and not given on
    CHECK(give(start,true,true)==0 && !r.asked());
    CHECK(give(0,true,true)==0 && !r.asked());
    CHECK(give(start|XINPUT_GAMEPAD_A,true,true)==0 && r.asked() && !r.asked());
    CHECK(give(start,true,true)==0 && !r.asked());                  // one press is one
    CHECK(give(start,false,false)==0 && give(start,true,false)==0); // the window is seen: the press that asked for it does not close it
    CHECK(give(0,false,false)==0 && give(start,false,false)==start && !r.asked());
    CHECK(give(0,false,false)==0 && give(XINPUT_GAMEPAD_A,true,true)==0 && !r.asked());
    CHECK(give(XINPUT_GAMEPAD_A,false,false)==0 && give(0,false,false)==0 && give(XINPUT_GAMEPAD_A,false,false)==XINPUT_GAMEPAD_A);
    menuinput::KeyRest k;
    BYTE b[256];
    const auto key=[&](bool down,bool rests,bool all){std::memset(b,0,sizeof b);b[DIK_ESCAPE]=b[DIK_W]=down?0x80:0;k.step(b,rests,all);return b[DIK_ESCAPE]!=0;};
    CHECK(key(true,true,false) && !b[DIK_W] && !k.asked());
    CHECK(!key(true,true,true) && !k.asked() && !key(false,true,true));
    CHECK(!key(true,true,true) && k.asked() && !k.asked());
    CHECK(!key(true,false,false) && !b[DIK_W] && !key(false,false,false));
    CHECK(key(true,false,false) && b[DIK_W] && !k.asked());
    // By the two places. What nobody asked for is forgotten with the window.
    const auto pad=[&](WORD w){XINPUT_GAMEPAD q{};q.wButtons=w;(void)menuinput::pad(q);return q.wButtons;};
    menuinput::rest(true,true);
    CHECK(pad(start)==0 && menuinput::menuAsked() && !menuinput::menuAsked() && pad(0)==0);
    std::memset(b,0,sizeof b);menuinput::calm(256,b);b[DIK_ESCAPE]=0x80;menuinput::calm(256,b);
    CHECK(!b[DIK_ESCAPE] && menuinput::menuAsked());
    b[DIK_ESCAPE]=0;menuinput::calm(256,b);
    CHECK(pad(start)==0);menuinput::rest(true);CHECK(!menuinput::menuAsked() && pad(start)==0 && pad(0)==0 && pad(start)==start);
    menuinput::rest(false);CHECK(pad(0)==0 && pad(start)==start && pad(0)==0);
}
void keys(){
    menuinput::KeyRest r;
    BYTE k[256];
    std::memset(k,0x80,sizeof k);
    r.step(k,false);
    for(BYTE b:k) CHECK(b==0x80);
    r.step(k,true);
    for(int i=0;i<256;++i) CHECK(k[i]==(i==DIK_ESCAPE?0x80:0));
    std::memset(k,0x80,sizeof k);k[DIK_W]=0;
    r.step(k,false);
    for(int i=0;i<256;++i) CHECK(k[i]==(i==DIK_ESCAPE?0x80:0));
    std::memset(k,0x80,sizeof k);
    r.step(k,false);
    for(int i=0;i<256;++i) CHECK(k[i]==(i==DIK_ESCAPE || i==DIK_W?0x80:0));
    std::memset(k,0,sizeof k);r.step(k,false);
    std::memset(k,0x80,sizeof k);r.step(k,false);
    for(BYTE b:k) CHECK(b==0x80);
    menuinput::MouseRest m;
    BYTE d[20];
    std::memset(d,0x80,sizeof d);
    m.step(d,8,true);
    for(BYTE b:d) CHECK(!b);
    std::memset(d,0x80,sizeof d);d[13]=0;
    m.step(d,8,false);
    for(int i=0;i<20;++i) CHECK(d[i]==(i<12?0x80:0));               // it aims again, its buttons were held
    d[13]=0x80;m.step(d,8,false);CHECK(d[13]==0x80);
}
// Through the two places, by the clock.
void places(){
    XINPUT_GAMEPAD p{};
    p.wButtons=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_START;p.sThumbLY=32767;p.bRightTrigger=255;
    const auto held=p;
    CHECK(!menuinput::pad(p) && p.wButtons==held.wButtons);
    menuinput::rest(true);
    CHECK(menuinput::resting() && menuinput::pad(p) && still(p,XINPUT_GAMEPAD_START));
    // The pages of the MOD and the key that starts without a hand still see what the player holds.
    CHECK(menuinput::held(GetTickCount64())&menuinput::Accept);
    BYTE k[256]{};
    k[DIK_W]=k[DIK_Z]=k[DIK_ESCAPE]=0x80;
    menuinput::seen(256,k,GetTickCount64());
    menuinput::calm(256,k);
    CHECK(!k[DIK_W] && !k[DIK_Z] && k[DIK_ESCAPE] && menuinput::key(DIK_Z,GetTickCount64()));
    DIMOUSESTATE m{5,6,7,{0x80,0,0,0}};
    menuinput::calm(sizeof m,&m);CHECK(!m.lX && !m.lY && !m.lZ && !m.rgbButtons[0]);
    DIMOUSESTATE2 m2{5,6,7,{0x80,0,0,0,0,0,0,0x80}};
    menuinput::calm(sizeof m2,&m2);CHECK(!m2.lX && !m2.rgbButtons[0] && !m2.rgbButtons[7]);
    BYTE other[40];
    std::memset(other,0x55,sizeof other);
    menuinput::calm(sizeof other,other);                            // a joystick of DirectInput: not ours
    for(BYTE b:other) CHECK(b==0x55);
    p=held;CHECK(menuinput::pad(p) && still(p,XINPUT_GAMEPAD_START));
    // A page over the pause menu takes all of it, START too.
    menuinput::take(true);p=held;CHECK(menuinput::pad(p) && still(p));menuinput::take(false);
    menuinput::rest(false);
    p=held;CHECK(menuinput::pad(p) && still(p,XINPUT_GAMEPAD_START));
    p={};CHECK(!menuinput::pad(p));
    p=held;CHECK(!menuinput::pad(p) && p.wButtons==held.wButtons && p.sThumbLY==held.sThumbLY);
    // Nobody says it any more (Present stands): the game has its input back after a second.
    menuinput::rest(true);
    CHECK(menuinput::resting());
    Sleep(1100);
    CHECK(!menuinput::resting());
}
}
int main(){pads();keys();window();places();std::puts("PASS no power: nothing of the player reaches the game but the way to its menu");}
