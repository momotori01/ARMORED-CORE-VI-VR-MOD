// Keyboard and mouse as the pad of the cabin's sticks (src/desktop_keys.hpp), with the game's own table as it was read.
#include "../src/desktop_keys.hpp"
#include "../src/desktop_scan.hpp"
#include "../src/menu_input.hpp"
#include "../src/test_drive.hpp"
#include <cstdio>
#include <cstdlib>
#include <set>
using namespace ac6;
#define CHECK(...) do{ if(!(__VA_ARGS__)){ std::printf("line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1);} }while(0)
int main(){
    desktop::KeyTable table{};
    for(auto& e:table) e={-1,-1,0,0,0};
    // 2026-12-22, build/tmp/ws-strafe/keyassign-1: W S A D SPACE LSHIFT TAB LCONTROL C V Q E, the mouse for R3 and the arms.
    const auto key=[&](int action,int pad,int dik){table[action]={pad,dik+0x45,0,0,0};};
    key(0,3003,0x11);key(1,3003,0x1f);key(2,3002,0x1e);key(3,3002,0x20);key(4,2004,0x39);key(15,2006,0x2a);key(17,2005,0x0f);
    key(80,2010,0x1d);key(18,2000,0x2e);key(79,2001,0x2f);key(76,2008,0x10);key(77,2009,0x12);
    table[9]={2011,-1,0,8,0};table[14]={3001,-1,0,1,0};table[16]={3000,-1,0,2,0};
    CHECK(desktop::scanKey(table)==0x2f && desktop::scanPad(table) && desktop::scanPad({}));
    // The same reading has the menu's arrows as 0xBE, 0xC3, 0xC0 and 0xC1. The other keys of a player who moves with the arrows.
    CHECK(desktop::keyCode(0xBE)==DIK_UP && desktop::keyCode(0xC3)==DIK_DOWN && desktop::keyCode(0xC0)==DIK_LEFT && desktop::keyCode(0xC1)==DIK_RIGHT);
    CHECK(desktop::keyCode(0x46)==DIK_ESCAPE && desktop::keyCode(0x45+0x53)==DIK_DECIMAL && desktop::keyCode(0x45+0x54)==DIK_OEM_102 && desktop::keyCode(0x45+0x56)==DIK_F12);
    {
        std::set<int> all;
        int last=0;
        for(int n=-300;n<700;++n) if(const int k=desktop::keyCode(n)){CHECK(k>last && k<256 && all.insert(k).second);last=k;}
        for(const int k:{DIK_RCONTROL,DIK_RSHIFT,DIK_RMENU,DIK_NUMPADENTER,DIK_HOME,DIK_PRIOR,DIK_END,DIK_NEXT,DIK_INSERT,DIK_DELETE,DIK_DIVIDE}) CHECK(all.contains(k));
        CHECK(all.size()==144 && last==DIK_MEDIASELECT);
        auto other=table;other[79][1]=0xC3;CHECK(desktop::scanKey(other)==DIK_DOWN);
    }
    {auto other=table;other[79]={2007,-1,0,8,0};CHECK(!desktop::scanPad(other) && desktop::scanKey(other)==-1);}   // on something else
    std::set<int> keys,mouse;
    const auto pad=[&]{return desktop::keyPad(table,[&](int k,int m){return keys.contains(k) || mouse.contains(m);});};
    CHECK(pad().wButtons==0 && pad().sThumbLX==0 && pad().bLeftTrigger==0);
    keys={0x11};CHECK(pad().sThumbLY==32767 && pad().sThumbLX==0);
    keys={0x11,0x1e};CHECK(pad().sThumbLY>23000 && pad().sThumbLY<23200 && pad().sThumbLX<-23000);
    keys={0x11,0x1f};CHECK(pad().sThumbLY==0);
    keys={0x39,0x2a,0x10};CHECK(pad().wButtons==(XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_LEFT_SHOULDER));
    key(83,2002,0x19);keys={0x19};CHECK(pad().wButtons==XINPUT_GAMEPAD_DPAD_LEFT);      // P: purge
    keys={};mouse={1};CHECK(pad().bRightTrigger==255 && pad().bLeftTrigger==0);
    mouse={2,8};CHECK(pad().bLeftTrigger==255 && pad().wButtons==XINPUT_GAMEPAD_RIGHT_THUMB);
    // An empty or senseless table is no key at all, not even with everything down.
    for(int v:{0,-1,69,70000,-70000}){
        for(auto& e:table) e={v,v,v,v==0?0:-5,v};
        const auto p=desktop::keyPad(table,[](int,int){return true;});
        CHECK(p.wButtons==0 && p.sThumbLX==0 && p.sThumbLY==0 && p.bLeftTrigger==0 && desktop::scanKey(table)==-1);
    }
    // The keys and the mouse as the game read them last: for 200 ms, and only what was down in that reading.
    {
        BYTE k[256]{};
        k[0]=k[DIK_Z]=k[DIK_RETURN]=k[DIK_RIGHT]=k[255]=0x80;k[DIK_W]=0x7f;
        menuinput::seen(256,k,10'000);
        for(int c=-1;c<=256;++c) CHECK(menuinput::key(c,10'100)==(c==DIK_Z || c==DIK_RETURN || c==DIK_RIGHT || c==255));
        CHECK(menuinput::held(10'100)==(menuinput::Accept|menuinput::Right) && !menuinput::key(DIK_Z,10'200) && !menuinput::mouse(10'100));
        DIMOUSESTATE2 m{5,6,7,{0x80,0,0x80,0x80}};
        menuinput::seen(sizeof(m),&m,10'050);
        CHECK(menuinput::mouse(10'100)==5 && menuinput::key(DIK_Z,10'100) && !menuinput::mouse(10'250));
        k[DIK_Z]=0;menuinput::seen(256,k,10'110);CHECK(!menuinput::key(DIK_Z,10'111) && menuinput::key(DIK_RETURN,10'111));
        menuinput::seen(12,k,10'112);CHECK(menuinput::key(DIK_RETURN,10'113));                         // another device
    }
    // The player of an unattended run: nothing but what the program outside holds, and the way of the mouse whole over the time.
    {
        testdrive::Keys hands{};
        testdrive::Typist it(&hands);
        BYTE k[256]{};
        DIMOUSESTATE2 m{};
        it.give(256,k,1'000'000);it.give(sizeof(m),&m,1'000'000);
        for(const BYTE b:k) CHECK(!b);
        CHECK(!m.lX && !m.lY && !m.rgbButtons[0] && hands.reads[0]==1 && hands.reads[1]==1);
        hands.down[DIK_Z]=1;hands.down[0]=1;hands.buttons=2;hands.turn[0]=333;hands.turn[1]=-90;
        k[DIK_A]=0x80;
        it.give(256,k,1'010'000);
        for(int c=0;c<256;++c) CHECK(k[c]==(c==DIK_Z || c==DIK_A?0x80:0));
        LONG x=0,y=0;
        for(int i=1;i<=500;++i){
            m={};m.lX=1;
            it.give(sizeof(m),&m,1'000'000+uint64_t(i)*4'000);
            CHECK(!m.rgbButtons[0] && m.rgbButtons[1]==0x80 && !m.rgbButtons[2]);
            x+=m.lX-1;y+=m.lY;
        }
        CHECK(x>=665 && x<=666 && y<=-179 && y>=-180);
        hands.serial=1;hands.buttons=0;m={};it.give(sizeof(m),&m,4'000'000);CHECK(m.rgbButtons[1]==0x80);   // half written: the one before
        hands.serial=2;hands.turn[0]=NAN;hands.turn[1]=0;m={};it.give(sizeof(m),&m,4'010'000);CHECK(!m.rgbButtons[1] && !m.lX && !m.lY);
        CHECK(!testdrive::typist());                                                                     // not in a game somebody plays
    }
    // AUTO SCAN: one press for a frame that asks, in the device the player has, and let go of with the next frame.
    {
        const ScanRequest ask{1,true},quiet{-1,true};
        desktop::ScanTap tap;
        XINPUT_GAMEPAD p{};BYTE k[256]{};DWORD packet=5;
        CHECK(!tap.pad(p,packet,1000) && !tap.keys(k,1000) && packet==5);
        tap.publish(ask,0,true,1000);
        p.wButtons=XINPUT_GAMEPAD_A;p.sThumbLX=9000;
        CHECK(!tap.keys(k,1001) && tap.pad(p,packet,1001) && p.wButtons==(XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_DPAD_DOWN) && p.sThumbLX==9000 && packet==6);
        tap.publish(quiet,0,true,1016);
        p={};packet=5;
        CHECK(!tap.pad(p,packet,1017) && !p.wButtons && packet==7);
        // Not over another way of the D-pad, nor over the player's own scan; and not later than 50 ms.
        for(const int other:{XINPUT_GAMEPAD_DPAD_LEFT,XINPUT_GAMEPAD_DPAD_DOWN,XINPUT_GAMEPAD_START}){
            tap.publish(ask,0,true,2000);
            p={};p.wButtons=WORD(other);
            CHECK(!tap.pad(p,packet,2001) && p.wButtons==other);
            tap.publish(quiet,0,true,2100);
        }
        tap.publish(ask,0,true,3000);
        p={};CHECK(!tap.pad(p,packet,3050) && !p.wButtons);
        // The keyboard: its key and no other, and the pad gets nothing.
        tap.publish(ask,0x2f,true,4000);
        p={};CHECK(!tap.pad(p,packet,4001) && !p.wButtons && tap.keys(k,4001) && k[0x2f]==0x80);
        k[0x2f]=0;
        for(const BYTE b:k) CHECK(!b);
        tap.publish(quiet,0x2f,true,4016);
        CHECK(!tap.keys(k,4017) && !k[0x2f]);
        // No scan key, another window in front, or another device meanwhile: nothing.
        tap.publish(ask,-1,true,5000);CHECK(!tap.keys(k,5001) && !tap.pad(p,packet,5001));
        tap.publish(ask,0x2f,false,6000);CHECK(!tap.keys(k,6001));
        tap.publish(ask,0x2f,true,7000);tap.publish(quiet,0,true,7001);
        CHECK(!tap.keys(k,7002) && !tap.pad(p,packet,7002) && !p.wButtons);
    }
    // Turning at 50 degrees a second to the right is half the stick; standing still is none, also across +-180 degrees.
    for(float rate:{30.f,60.f,144.f}){
        desktop::TurnStick stick;
        const auto aim=[](float yaw,float pitch){return Vec{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};};
        XrVector2f s{};
        float yaw=2.8f;
        for(int i=0;i<rate;++i){yaw+=.8725f/rate;s=stick.step(aim(yaw,.2f),1/rate);CHECK(s.x>=0 && s.x<.52f);}
        CHECK(s.x>.48f && std::abs(s.y)<.02f);
        for(int i=0;i<rate;++i) s=stick.step(aim(yaw,.2f),1/rate);
        CHECK(s.x==0 && s.y==0);
        for(int i=0;i<rate/2;++i) s=stick.step(aim(yaw,.2f-i*.8725f/rate),1/rate);
        CHECK(s.y<-.45f && std::abs(s.x)<.02f);
        CHECK(stick.step({NAN,0,1},1/rate).x==0 && stick.step({},1/rate).y==0);
    }
    std::puts("desktop keys: the game's table, the sticks and the turning");
    return 0;
}
