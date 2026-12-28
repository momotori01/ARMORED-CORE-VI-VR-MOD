// From the cabin to the game's own view and back (Cockpit::look, docs/view_mode.md), above all with an AC that is down.
// No window and no game: the cabin's own clocks and switches, a frame at a time as Display::copy() steps them.
#include "cockpit.hpp"
#include "log.h"
#include <cstdarg>
#include <cstdio>
namespace ervr {
void Log(LogLevel,const char*,...){}
}
// Cockpit has one friend, the Display of xr.hpp. That header is not in this program.
namespace ac6 {
class Display {
public:
    static void mapped(Cockpit& c){c.switchesMapped=true;}
};
}
using namespace ac6;
static int failures;
#define CHECK(x) do{if(!(x)){std::printf("FAILED line %d: %s\n",__LINE__,#x);++failures;}}while(0)
using Phase=EmergencyCamera::Phase;
struct Pilot_ {
    Cockpit cabin;
    Pair pair{};
    HandInput hands[2]{};
    Pilot_(){
        pair.panel={{0,0,0,1},{0,0,-2}};pair.time=5'000'000'000;
        Display::mapped(cabin);         // as with the cabin's own model; its power is on
        cabin.enableIgnition(false);
    }
    // 90 pictures a second. `down`: what the squad says of the own AC. `waits`: it can be put up again.
    void fly(float seconds,bool down,bool waits){
        for(int n=int(seconds*90+.5f);n>0;--n){
            pair.time+=11'111'111;
            cabin.reboot.active=waits;
            cabin.liveDamage=down?2u:0u;
            cabin.track(hands,pair);
        }
    }
    void rest(float seconds,bool waits){pair.time+=XrTime(seconds*1e9);cabin.reboot.active=waits;}   // nothing calls track()
};
int main(){
    {   // In the headset: the clock of the shutdown goes on without the cabin.
        Pilot_ p;
        p.fly(1,false,false);
        CHECK(p.cabin.emergency.phase==Phase::Normal);
        p.fly(3,true,true);
        CHECK(p.cabin.emergency.phase==Phase::Blackout);
        const auto stopped=p.cabin.emergency.stopped;
        p.cabin.look(true);
        p.fly(4,true,true);
        CHECK(p.cabin.plain && p.cabin.emergency.phase==Phase::Blackout);
        p.cabin.look(false);
        p.fly(.1f,true,true);
        CHECK(p.cabin.emergency.phase==Phase::Blackout && p.cabin.emergency.stopped==stopped);
        p.fly(3.2f,true,true);
        CHECK(p.cabin.emergency.phase==Phase::Camera && p.cabin.emergency.stopped==stopped);
        // Alone in a mission there is no restart: the shutdown goes on as well, and does not begin anew.
        p.cabin.look(true);
        p.fly(.2f,true,false);
        p.cabin.look(false);
        CHECK(p.cabin.emergency.phase==Phase::Camera && p.cabin.emergency.stopped==stopped);
        // Put up again while the game's own view is on: an ordinary cabin afterwards, nothing starts.
        p.cabin.look(true);
        p.fly(2,true,true);
        p.fly(3,false,false);
        p.cabin.look(false);
        CHECK(!p.cabin.emergency.dark() && p.cabin.ignition.powered);
        p.fly(.5f,false,false);
        CHECK(!p.cabin.emergency.dark() && !p.cabin.starting() && p.cabin.damageState()==0);
    }
    {   // Shot down in the game's own view: the switches stand as they did.
        Pilot_ p;
        p.fly(1,false,false);
        p.cabin.look(true);
        p.fly(12,true,true);
        p.cabin.look(false);
        CHECK(p.cabin.emergency.phase==Phase::Camera && p.cabin.ignition.ready());
    }
    {   // On a monitor nothing steps the cabin in the game's own view.
        Pilot_ p;
        p.fly(1,false,false);
        p.fly(12,true,true);
        CHECK(p.cabin.emergency.phase==Phase::Camera);
        p.cabin.look(true);
        p.rest(20,false);                       // up again long since
        p.cabin.look(false);
        CHECK(!p.cabin.emergency.dark() && p.cabin.ignition.powered);
        for(int i=0;i<200;++i){
            p.fly(1.f/90,false,false);
            CHECK(!p.cabin.emergency.dark() && !p.cabin.starting());
        }
        // Still down: it is still down.
        p.fly(12,true,true);
        p.cabin.look(true);
        p.rest(5,true);
        p.cabin.look(false);
        CHECK(p.cabin.emergency.phase==Phase::Camera);
        p.fly(.1f,true,true);
        CHECK(p.cabin.emergency.phase==Phase::Camera);
    }
    {   // A tick of the hands lasts one frame, whatever ends it.
        EjectHandle ring;
        ring.entered=0;ring.grabbed=1;ring.pulse=1;
        ring.cancel();
        CHECK(ring.entered<0 && ring.grabbed<0 && ring.pulse<0 && ring.owner<0);
    }
    std::printf(failures?"%d failed\n":"ok\n",failures);
    return failures?1:0;
}
