// REBOOT on the left panel (BACKLOG 145): the power goes off in the middle of a sortie and comes back by the starter alone. And every
// way out of the dark: shot down, a film, another sortie, the game's own view, a menu, no hands. The real Cockpit::track(), a picture
// at a time, with the hands that work the switches for a player who holds a button (desktop_start.hpp). No window and no game.
#include "cockpit.hpp"
#include "desktop_start.hpp"
#include "log.h"
#include <cstdarg>
#include <cstdio>
namespace ervr {
void Log(LogLevel,const char*,...){}
}
namespace ac6 {
class Display {                 // the one friend of Cockpit
public:
    static void mapped(Cockpit& c,bool on=true){c.switchesMapped=on;c.gloveCount=1;}   // as with the cabin and the hands of the MOD
    static bool rebooting(const Cockpit& c){return c.rebooting;}
};
}
using namespace ac6;
static int failures;
#define CHECK(x) do{if(!(x)){std::printf("FAILED line %d: %s\n",__LINE__,#x);if(++failures>20) std::exit(1);}}while(0)
using Phase=EmergencyCamera::Phase;
using I=Ignition;
struct Pilot_ {
    static constexpr float rate=90,dt=1/rate;
    Cockpit cabin;
    Pair pair{};
    HandInput hands[2]{};
    desktop::StartHands fingers;
    bool armed=true;
    explicit Pilot_(bool procedure=false){
        pair.panel={{0,0,0,1},{0,0,-2}};pair.time=5'000'000'000;
        Display::mapped(cabin);
        cabin.enableIgnition(procedure);
        fly(1);
        CHECK(!cabin.starting() && cabin.ignition.powered);
    }
    void picture(){pair.time+=11'111'111;cabin.track(hands,pair,armed);}
    void fly(float seconds){for(int n=int(seconds*rate+.5f);n>0;--n) picture();}
    // The hands push what there is to push, as long as the button is held.
    void hold(float seconds){
        for(int n=int(seconds*rate+.5f);n>0;--n){
            const auto to=fingers.step(cabin.ignition,cabin.ignition.startEnabled && !cabin.ignition.powered,false,true,dt,pair.anchor());
            for(int i=0;i<2;++i) hands[i]=to[i].value_or(HandInput{});
            picture();
        }
        rest();
    }
    void rest(){hands[0]=hands[1]={};fingers.clear();}
    bool dark() const {return cabin.starting() && !cabin.ignition.powered && cabin.cut.on;}
    bool runs() const {return !cabin.starting() && cabin.ignition.powered && !cabin.cut.on && cabin.ignition.ready() && cabin.damageState()==0;}
    bool closed(){                  // is the hands' part of the pad shut? The word is the stick's (Display::pad).
        bool is=true;
        [&](auto& c){if constexpr(requires{c.handsRest;}) is=c.handsRest;}(cabin);
        return is;
    }
    bool open(){
        bool is=false;
        [&](auto& c){if constexpr(requires{c.handsRest;}) is=c.handsRest;}(cabin);
        return !is;
    }
    void starts(){                  // after the starter: the picture in two seconds, all of it over in a little more than four
        CHECK(cabin.ignition.powered && cabin.starting() && cabin.cut.on && closed());
        int n=0;
        while(cabin.starting() && n<1000){picture();++n;}
        CHECK(std::abs(n-int(I::shortPicture*rate))<4 && !cabin.cut.on && open() && Display::rebooting(cabin));
        while(Display::rebooting(cabin) && n<1000){picture();++n;}
        CHECK(std::abs(n-int(I::shortEnd*rate))<6 && runs() && cabin.powerUps==heard+1);     // with its sound, once (BACKLOG 172)
        heard=cabin.powerUps;
    }
    unsigned heard{};               // the start sounds up to here
};
static void whole(){
    for(const bool procedure:{false,true}) for(const bool armed:{true,false}){
        Pilot_ p(procedure);
        p.armed=armed;
        if(!armed) p.fly(.1f);
        p.cabin.scan.automatic=true;
        p.cabin.voice.enabled=true;
        allylock::board().press();
        const auto seat=p.cabin.seat.position;
        const auto up=p.cabin.powerUps,colds=p.cabin.coldStarts;
        p.cabin.cutPower();
        CHECK(p.dark() && p.cabin.ignition.ready() && p.cabin.damageState()==0 && !allylock::board().view().on);
        p.picture();
        CHECK(p.dark() && p.closed() && !p.cabin.scan.automatic && !p.cabin.armPanel.mask() && p.cabin.voice.enabled && !p.cabin.emergency.dark());
        // The display: nothing for three seconds, then the bar, full after thirteen.
        int words=0,filling=0,ready=0;
        float bar=0;
        for(int n=1;n<int(13.5f*Pilot_::rate);++n){
            p.picture();
            const float t=float(n)/Pilot_::rate;
            const int says=p.cabin.rebootWords;
            CHECK(p.dark() && p.closed() && p.cabin.ignition.ready());
            CHECK(says==RebootPanel::None || says==RebootPanel::Charging || says==RebootPanel::Ready);
            if(t<2.95f) words+=says!=0;
            filling+=says==RebootPanel::Charging;ready+=says==RebootPanel::Ready;
            CHECK(p.cabin.cut.progress()>=bar && p.cabin.cut.progress()-bar<.002f);
            bar=p.cabin.cut.progress();
            CHECK(p.cabin.ignition.startEnabled==(says==RebootPanel::Ready));
        }
        CHECK(!words && std::abs(filling-900)<6 && ready>30 && bar==1);
        // Nobody starts it: it waits, for ten minutes and more.
        p.fly(620);
        CHECK(p.dark() && p.cabin.rebootWords==RebootPanel::Ready);
        for(int n=0;n<200 && !p.cabin.ignition.powered;++n) p.hold(Pilot_::dt*2);     // too short to count
        CHECK(p.dark());
        int n=0;
        while(!p.cabin.ignition.powered && n<40){++n;p.hold(1.5f);}
        CHECK(n==1);
        // hold() went on for a moment after the push: the start has begun by then.
        while(p.cabin.starting()) p.picture();
        CHECK(!p.cabin.cut.on && p.open());
        p.fly(5);
        CHECK(p.runs() && p.cabin.powerUps==up+1 && p.cabin.coldStarts==colds && p.cabin.seat.position.z==seat.z);
        CHECK(!p.cabin.scan.automatic);                             // as after a shutdown: the pilot puts it on again
        // A second time in the same sortie, with other lamps.
        const auto first=p.cabin.cut.back.lamp[0].current+p.cabin.cut.back.lamp[1].done;
        p.cabin.cutPower();p.picture();
        CHECK(p.dark() && p.cabin.cut.seconds<.1f && first!=p.cabin.cut.back.lamp[0].current+p.cabin.cut.back.lamp[1].done);
    }
}
// The starter sleeps until the bar is full: a hand that is on it all the time starts nothing before.
static void early(){
    Pilot_ p;
    p.cabin.cutPower();
    float at=0;
    for(int n=0;n<int(20*Pilot_::rate) && !at;++n){
        // A finger that goes in and out of the starter without end.
        const float depth=.03f*std::sin(float(n)*.25f)-.012f;
        GlovePose g;g.index=.15f;g.visible=true;
        const Vec seen=minus(minus(plus(I::buttons[I::Starter],scale(I::push[I::Starter],depth)),I::fingertip(g,1)),eyePoint);
        const auto anchor=p.pair.anchor();
        p.hands[1].tracked=p.hands[1].oriented=true;
        p.hands[1].rotation=anchor.orientation;
        p.hands[1].position=plus(anchor.position,rotate(anchor.orientation,{seen.x,seen.y,2-seen.z}));
        p.picture();
        if(p.cabin.ignition.powered) at=float(n)/Pilot_::rate;
    }
    CHECK(at>12.9f && at<14);
    p.rest();
    p.starts();
}
static void waysOut(){
    for(const float when:{.5f,2.f,5.f,9.f,14.f}){
        {   // Shot down in the dark: the shutdown as ever, with nothing left to tear, and the ordinary restart after it.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            CHECK(p.dark());
            p.cabin.liveDamage=2;p.picture();
            CHECK(!p.cabin.cut.on && p.open() && p.cabin.damageState()==2 && p.cabin.emergency.phase==Phase::Blackout && p.cabin.emergency.unlit && p.cabin.ignition.ready());
            p.fly(11);
            CHECK(p.cabin.emergency.phase==Phase::Camera && p.cabin.ignition.ready());
            p.cabin.liveDamage=0;
            p.fly(1.3f);
            CHECK(!p.cabin.emergency.dark());
            p.fly(5);
            CHECK(p.runs());
        }
        {   // Low AP and hits: it stays dark, nothing is red and nothing starts by itself.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            p.cabin.liveDamage=1;p.fly(2);
            CHECK(p.dark() && p.cabin.damageState()==0);
            while(!p.cabin.cut.ready()) p.picture();
            p.picture();p.hold(1.5f);
            while(p.cabin.starting()) p.picture();
            CHECK(!p.cabin.cut.on && p.cabin.damageState()==1);
        }
        {   // A film on the flat screen: shown as ever, and the dark goes on after it where it was.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            const float was=p.cabin.cut.seconds;
            p.cabin.cinema=true;p.fly(8);
            CHECK(p.cabin.cut.seconds==was && p.open());
            p.cabin.cinema=false;p.picture();p.picture();
            CHECK(p.dark() && p.closed() && p.cabin.cut.seconds-was<.05f && p.cabin.ignition.ready());
        }
        {   // One that is seen from the seat: the outside comes on the panels and goes again. The clock stands.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            const float was=p.cabin.cut.seconds;
            p.cabin.ride.on=true;p.fly(6);
            CHECK(p.cabin.cut.seconds==was && p.open() && p.cabin.ride.shown()==1 && p.dark());
            p.hold(2);CHECK(p.dark());
            p.cabin.ride.on=false;p.fly(3);
            CHECK(p.dark() && p.closed() && p.cabin.ride.shown()==0 && std::abs(p.cabin.cut.seconds-was-3)<.1f);
        }
        {   // The menu of the game: the clock stands, the starter does not answer, and the menu can be asked for and closed.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            const float was=p.cabin.cut.seconds;
            p.cabin.menuUp=true;p.fly(5);p.hold(2);
            CHECK(p.cabin.cut.seconds==was && p.dark());
            p.cabin.starterKey(false);p.cabin.starterKey(true);CHECK(p.dark());
            p.cabin.menuUp=false;p.fly(1);
            CHECK(p.dark() && std::abs(p.cabin.cut.seconds-was-1)<.05f);
        }
        for(const bool cold:{true,false}){   // Another sortie, or the same one again: as every sortie begins.
            Pilot_ p(true);
            p.cabin.cutPower();p.fly(when);
            p.cabin.sortie();
            CHECK(!p.cabin.cut.on && p.open() && p.cabin.ignition.powered && !p.cabin.starting());
            if(cold) p.cabin.enableIgnition(true);
            p.fly(1);
            // Without the cockpit's own file the procedure is not to be had here: the cabin is up. That it is cold with it is in
            // coop_down_scene.cpp.
            CHECK(!p.cabin.cut.on && !Display::rebooting(p.cabin) && (p.cabin.starting()==(cold && p.cabin.ignitionEnabled())));
        }
        {   // Out of the mission by the pause menu: the garage is not dark. And nothing of it is left in a cabin that runs.
            Pilot_ p;
            p.cabin.leaveCut();CHECK(p.runs());
            p.cabin.cutPower();p.fly(when);
            p.cabin.menuUp=true;p.fly(.5f);
            p.cabin.leaveCut();
            CHECK(!p.cabin.cut.on && p.open() && !p.cabin.starting() && !Display::rebooting(p.cabin) && p.cabin.ignition.ready() && p.cabin.ignition.powered);
            p.fly(1);p.cabin.menuUp=false;p.fly(1);
            CHECK(p.runs());
            p.cabin.cutPower();
            while(!p.cabin.cut.ready()) p.picture();
            p.cabin.starterKey(false);p.cabin.starterKey(true);p.fly(.5f);
            p.cabin.leaveCut();p.fly(.1f);
            CHECK(p.runs());
        }
        {   // The game's own view, and back: the cabin is up.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            p.cabin.look(true);
            CHECK(!p.cabin.cut.on && p.open() && !p.cabin.starting());
            p.fly(3);p.cabin.look(false);p.fly(1);
            CHECK(p.runs());
        }
        {   // No hand can be drawn any more, or no switch is where it was: the power is on.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            Display::mapped(p.cabin,false);p.picture();
            CHECK(!p.cabin.cut.on && p.open() && !p.cabin.starting() && p.cabin.ignition.powered);
        }
        {   // The controllers are gone, and a gamepad or the keyboard is there instead. What was down before 100 % does not count.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            for(int n=0;n<int(15*Pilot_::rate);++n){p.cabin.starterKey(true);p.picture();}
            CHECK(p.dark() && p.cabin.cut.ready());
            p.cabin.starterKey(false);p.picture();CHECK(p.dark());
            p.cabin.starterKey(true);
            p.starts();
        }
        {   // The levers are given up and taken again in the dark (F11, controllers lost and found): it stays as it is.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            for(int n=0;n<4;++n){p.armed=!p.armed;p.fly(.3f);CHECK(p.dark() && p.cabin.ignition.ready());}
            p.armed=false;
            while(!p.cabin.cut.ready()) p.picture();
            p.picture();p.hold(1.5f);
            CHECK(p.cabin.ignition.powered);
        }
        {   // The setting of the start procedure is changed meanwhile.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            p.cabin.enableIgnition(false);p.fly(.1f);
            CHECK(p.runs());
        }
        {   // Pictures that come seldom or not at all: no time has passed, and nothing is left over.
            Pilot_ p;
            p.cabin.cutPower();p.fly(when);
            const float was=p.cabin.cut.seconds;
            p.pair.time+=60'000'000'000;p.picture();p.picture();
            CHECK(p.dark() && p.cabin.cut.seconds-was<.2f);
        }
    }
    {   // Shot down in the middle of the start after REBOOT.
        Pilot_ p;
        p.cabin.cutPower();
        while(!p.cabin.cut.ready()) p.picture();
        p.cabin.starterKey(false);p.cabin.starterKey(true);p.fly(.6f);
        CHECK(p.cabin.starting() && p.cabin.ignition.powered);
        p.cabin.liveDamage=2;p.fly(11);
        CHECK(!p.cabin.cut.on && !p.cabin.starting() && p.cabin.emergency.phase==Phase::Camera && p.cabin.ignition.ready());
        p.cabin.liveDamage=0;p.fly(7);
        CHECK(p.runs());
    }
}
int main(){
    whole();
    early();
    waysOut();
    std::printf(failures?"%d failed\n":"PASS REBOOT: dark until the starter, and no way that ends in the dark\n",failures);
    return failures?1:0;
}
