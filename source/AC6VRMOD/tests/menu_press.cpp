// The sticks pressed in where no AC is flown (menu_press.hpp), behind MenuPad and MenuStick as in the game, before PlayPad in the game's own
// view, and as the game reads its pad.
#include "menu_press.hpp"
#include "menu_stick.hpp"
#include "view_pad.hpp"
#include "pad_delivery.hpp"
#include "arm_trace_controls.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(e) do{if(!(e)){std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#e);std::exit(1);}}while(0)
using namespace ac6;
using namespace ac6::controllers;
namespace {
constexpr WORD L3=XINPUT_GAMEPAD_LEFT_THUMB,R3=XINPUT_GAMEPAD_RIGHT_THUMB,START=XINPUT_GAMEPAD_START,SELECT=XINPUT_GAMEPAD_BACK,RIGHT=R3|START;
struct Rig {
    MenuPad menu;MenuStick extra;MenuPress press;PlayPad play;
    Raw hands[2]{};
    bool ashore=true,flies=false;       // flies: a sortie in the game's own view (Display::sampleMenu)
    uint64_t now=1000;
    int selects{},starts{};
    explicit Rig(bool wand=false){
        for(int i=0;i<2;++i){hands[i].stickValid=!wand;hands[i].pad.present=hands[i].pad.hasMenu=wand;}
        frame();frame();
    }
    XINPUT_GAMEPAD pad(){
        now+=11;
        const auto p=menu.read(hands,flies);
        if(flies){extra.reset();return play.step(press.flying(p),hands,now);}
        play.reset();
        const auto o=press.step(extra.step(p,false,now),ashore);
        selects+=o.select;starts+=o.start;
        return o.pad;
    }
    WORD frame(){return pad().wButtons;}
    void held(WORD want,int n=100){for(int k=0;k<n;++k) CHECK(frame()==want);}
};
void presses(){
    Rig r;
    r.held(0);
    for(int n=1;n<4;++n){
        r.hands[0].click=true;r.held(SELECT);CHECK(r.selects==n);       // SELECT alone: in the SHOP L3 sorts, and SELECT is the help
        r.hands[0].click=false;r.held(0,3);
        r.hands[1].click=true;r.held(RIGHT);CHECK(r.starts==n);
        r.hands[1].click=false;r.held(0,3);
    }
    r.hands[0].click=r.hands[1].click=true;r.held(SELECT|RIGHT);
    r.hands[0].click=false;r.held(RIGHT);r.hands[1].click=false;r.held(0);
    // The buttons beside them go on.
    r.hands[1].primary=r.hands[1].click=true;r.held(XINPUT_GAMEPAD_A|RIGHT);
    r.hands[1].primary=r.hands[1].click=false;r.held(0,2);
    // The pause menu of a sortie: the game's own two.
    Rig p;p.ashore=false;
    p.hands[0].click=true;p.held(L3);p.hands[0].click=false;p.held(0,2);
    p.hands[1].click=true;p.held(R3);p.hands[1].click=false;p.held(0,2);
    CHECK(!p.selects && !p.starts);
    // A press stays what it was while the game goes from the one to the other.
    p.hands[0].click=p.hands[1].click=true;p.held(L3|R3);p.ashore=true;p.held(L3|R3);
    p.hands[0].click=p.hands[1].click=false;p.held(0,2);
    p.hands[0].click=p.hands[1].click=true;p.held(SELECT|RIGHT);p.ashore=false;p.held(SELECT|RIGHT);
    p.hands[0].click=p.hands[1].click=false;p.held(0,2);
    CHECK(p.selects==1 && p.starts==1);
    // A press held while the menu opens is nothing at all.
    Rig h;h.menu.reset();h.press.reset();h.hands[0].click=h.hands[1].click=true;
    h.held(0);CHECK(!h.selects && !h.starts);
}
// The game's own view, where nothing is reset between the flight and a film.
void film(){
    for(int i=0;i<2;++i){
        Rig r;
        const WORD own=i?R3:L3,is=i?RIGHT:SELECT;
        auto& thumb=r.hands[i].click;
        r.flies=true;r.held(0,5);
        thumb=true;r.held(own);                                         // assault boost, target assist
        r.flies=false;r.held(own);CHECK(!r.selects && !r.starts);       // the film begins under it: no press in the film
        thumb=false;r.held(0,3);
        thumb=true;r.held(is);
        r.flies=true;r.held(0);                                         // the AC flies again under the thumb: nothing, for as long as it stays down
        thumb=false;r.held(0,3);
        thumb=true;r.held(own);
        r.flies=false;r.held(own,3);r.flies=true;r.held(own);           // a menu of a moment: the press goes on
        thumb=false;r.held(0,3);
        // Up again in the last picture of the film, and down in the first of the flight: a press of the flight.
        r.flies=false;thumb=true;r.held(is,5);thumb=false;r.held(0,1);r.flies=true;thumb=true;r.held(own,5);
    }
    // Both over the end of a film: no core expansion either, and each by itself comes back.
    Rig b;b.hands[0].click=b.hands[1].click=true;b.held(SELECT|RIGHT);
    b.flies=true;b.held(0);
    b.hands[1].click=false;b.held(0,3);b.hands[1].click=true;b.held(R3);
    b.hands[0].click=false;b.frame();b.hands[0].click=true;b.held(WORD(L3|R3|XINPUT_GAMEPAD_Y));
    // The other buttons are what they were: the trigger that is held stays held in this view.
    Rig t;t.hands[1].trigger=1;t.hands[0].click=true;
    for(int k=0;k<5;++k){const auto p=t.pad();CHECK(p.bRightTrigger==255 && p.wButtons==SELECT);}
    t.flies=true;for(int k=0;k<5;++k){const auto p=t.pad();CHECK(p.bRightTrigger==255 && !p.wButtons);}
}
// As the game reads it (switch_pulse.hpp): a START alone is one of 50 ms, however long it is held. The two sticks are as long as the press.
void delivered(){
    for(WORD want:{SELECT,RIGHT,WORD(SELECT|RIGHT),START}){
        SwitchPulse overlay;PadDelivery to;
        ULONGLONG now=1000,first=0,last=0;int presses=0;WORD was=0;
        const auto run=[&](WORD down,int ms){
            for(const auto end=now+ms;now<end;now+=11){
                XINPUT_GAMEPAD p{};p.wButtons=down;
                to.publish(overlay,&p,{},0,now,true,true);
                XINPUT_STATE s{};to.read(overlay,s,now,true,false);
                const WORD got=s.Gamepad.wButtons;
                CHECK(!got || got==want);
                if(got && !was){++presses;first=now;}
                if(got) last=now;
                was=got;
            }
        };
        run(0,100);run(want,1500);run(0,200);
        CHECK(presses==1);
        if(want==START) CHECK(last-first<100);
        else CHECK(last-first>=1450);
    }
}
// In the cabin the hands have their own gate (armtrace::HandGate). On a lever and beside it a held press rests by itself in a menu; under ARM
// TRACE the hands stay live through it, and Display::menus() has them rest when the menu or the film comes and goes.
void cabin(){
    HandInput hand{};hand.tracked=hand.oriented=true;
    for(bool trace:{false,true}) for(bool lower:{false,true}){
        armtrace::HandGate gate;
        const auto down=[&](bool lever){
            Buttons b{};b.click=!lower;b.primary=lower;
            gate.filter(b,hand,lever && !trace,trace);
            return b.click || b.primary;
        };
        const auto up=[&](bool lever){Buttons b{};gate.filter(b,hand,lever && !trace,trace);CHECK(!b.click && !b.primary);};
        up(true);up(true);
        for(int k=0;k<5;++k) CHECK(down(true));         // in the flight
        gate.pressesRest();for(int k=0;k<5;++k) down(false);
        up(false);down(false);down(false);              // let go in the film and pressed anew: SELECT there
        gate.pressesRest();
        for(int k=0;k<50;++k) CHECK(!down(true));       // the flight again, still held
        up(true);CHECK(down(true));
    }
}
void wand(){
    Rig r(true);
    r.hands[0].pad.menu=true;r.held(SELECT);r.hands[0].pad.menu=false;r.held(0,2);
    r.hands[1].pad.menu=true;r.held(START);r.hands[1].pad.menu=false;r.held(0,2);
    r.hands[0].pad.pressed=true;r.hands[0].pad.at={.1f,-.1f};r.held(0);     // the middle of the left pad: nothing any more
    r.hands[0].pad.pressed=false;r.frame();
    r.hands[0].pad.pressed=true;r.hands[0].pad.at={0,-.8f};r.held(XINPUT_GAMEPAD_DPAD_DOWN);
    r.hands[0].pad.pressed=false;r.frame();
    r.hands[1].pad.pressed=true;r.hands[1].pad.at={0,0};r.held(XINPUT_GAMEPAD_A);
    CHECK(!r.selects && !r.starts);
    // In a sortie seen in the game's own view the middles are the presses of the sticks, as before.
    MenuPad play;PlayPad on;Raw h[2]{};h[0].pad.present=h[0].pad.hasMenu=h[1].pad.present=h[1].pad.hasMenu=true;
    on.step(play.read(h,true),h,1000);h[0].pad.pressed=true;CHECK(on.step(play.read(h,true),h,1011).wButtons==L3);
}
}
int main(){
    presses();film();cabin();delivered();wand();
    std::puts("menu press ok: SELECT and START, both ends of a film, as long as the press, a wand");
}
