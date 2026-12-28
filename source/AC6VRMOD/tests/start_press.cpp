// Nothing starts the cabin but its pilot (BACKLOG 161): which press of A or Z counts (src/start_press.hpp), whose A it is
// (src/pad_pilot.hpp), and that one short press is enough for the pilot's hands to do all of it (src/desktop_start.hpp), through the
// real Ignition, at 30 to 144 pictures a second. CPU only.
#include "../src/start_press.hpp"
#include "../src/desktop_start.hpp"
#include "../src/pad_pilot.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace ac6;
using desktop::StartPress;
using Wait=StartPress::Wait;
#define CHECK(...) do{ if(!(__VA_ARGS__)){ std::printf("line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1);} }while(0)
namespace {
constexpr float dt=1.f/90;
struct Desk {
    StartPress p;
    Wait what=Wait::start;
    void run(bool free,int pad,int key,float seconds){for(int n=std::max(1,int(seconds/dt+.5f));n>0;--n) p.step(what,free,pad,key,dt);}
    bool asked() const {return p.asked();}
};
void presses(){
    for(const bool z:{false,true}){
        const auto run=[&](Desk& d,bool free,int down,float seconds){d.run(free,z?0:down,z?down:0,seconds);};
        const auto alone=[&](Desk& d,bool free,int down,float seconds){d.run(free,z?-1:down,z?down:-1,seconds);};    // the other one is not there
        {   // Nobody does anything, for an hour.
            Desk d;
            run(d,true,0,3600);CHECK(!d.asked());
            alone(d,true,0,60);CHECK(!d.asked());
            alone(d,true,1,dt);CHECK(d.asked());        // and then one press of one picture
        }
        {   // Down since before the AC was handed over: not that press, however long. The next one.
            Desk d;
            run(d,false,1,3);run(d,true,1,30);CHECK(!d.asked());
            run(d,true,0,dt);CHECK(!d.asked());
            run(d,true,1,dt);CHECK(d.asked());
        }
        {   // A scene that is skipped by pressing on and on, and a bit longer than it stands.
            Desk d;
            for(int n=0;n<20;++n){run(d,false,1,.06f);run(d,false,0,.06f);}
            for(int n=0;n<4;++n){run(d,true,1,.06f);run(d,true,0,.06f);}
            CHECK(!d.asked());
            run(d,true,0,1);CHECK(!d.asked());
            run(d,true,1,dt);CHECK(d.asked());
        }
        {   // The menu of the game, a question of the mission: what closes it is not for the cabin. Nor is its release.
            Desk d;
            run(d,true,0,5);
            run(d,false,0,2);run(d,false,1,.1f);run(d,true,1,1);run(d,true,0,1);CHECK(!d.asked());
            run(d,true,1,dt);CHECK(d.asked());
        }
        {   // The gamepad goes away, or another window comes to the front, with the button down.
            Desk d;
            run(d,true,0,5);
            d.run(true,-1,-1,2);run(d,true,1,2);CHECK(!d.asked());
            run(d,true,0,dt);run(d,true,1,dt);CHECK(d.asked());
        }
        {   // Asked for once: it goes on without the button, over a menu as well, and ends with the start.
            Desk d;
            run(d,true,0,1);run(d,true,1,dt);
            run(d,true,0,2);CHECK(d.asked());
            run(d,false,0,600);CHECK(d.asked() && !d.p.overdue(Wait::start));     // the menu does not count for the hands
            run(d,true,0,3.8f);CHECK(!d.p.overdue(Wait::start));
            run(d,true,0,.4f);CHECK(d.p.overdue(Wait::start) && !d.p.overdue(Wait::restart));
            d.what=Wait::none;run(d,true,1,1);CHECK(!d.asked() && !d.p.overdue(Wait::start));
            d.what=Wait::start;run(d,true,1,10);CHECK(!d.asked());               // the next sortie wants its own press
        }
        {   // After a shutdown: at once at 100 %, but not what was down while the bar filled.
            Desk d;
            d.what=Wait::none;run(d,true,1,5);
            d.what=Wait::restart;run(d,true,1,5);CHECK(!d.asked());
            run(d,true,0,dt);run(d,true,1,dt);CHECK(d.asked());
            Desk e;
            e.what=Wait::none;run(e,true,0,5);
            e.what=Wait::restart;run(e,true,0,dt);run(e,true,1,dt);CHECK(e.asked());
        }
        {   // Shot down with the press just made: that one is over.
            Desk d;
            run(d,true,0,1);run(d,true,1,dt);CHECK(d.asked());
            d.what=Wait::restart;run(d,true,1,20);CHECK(!d.asked());
        }
    }
    {   // One picture that comes late is no half second.
        StartPress p;
        p.step(Wait::start,true,0,0,30);p.step(Wait::start,true,1,1,30);CHECK(!p.asked());
    }
}
// Whose A it is. What the VR hands put into the pad of the game comes after this, so nothing of it is here.
void whose(){
    PadPilot pilot;
    XINPUT_GAMEPAD none{},a{};
    a.wButtons=XINPUT_GAMEPAD_A;
    ULONGLONG now=5000;
    CHECK(!pilot.own(now));
    // Controllers only: Steam Input names no gamepad, the hands have the game and press A on and on.
    StartPress press;
    for(int n=0;n<9000;++n){
        now+=11;
        pilot.step(false,none,true,now);
        const auto* p=pilot.own(now);
        press.step(Wait::start,true,p?int((p->wButtons&XINPUT_GAMEPAD_A)!=0):-1,-1,dt);
        CHECK(!p && !press.asked());
    }
    // A gamepad lies there as well: it is that, and not the hands.
    for(int n=0;n<900;++n){
        now+=11;
        pilot.step(true,none,true,now);
        const auto* p=pilot.own(now);
        CHECK(p && !p->wButtons);
        press.step(Wait::start,true,0,-1,dt);
        CHECK(!press.asked());
    }
    now+=11;pilot.step(true,a,true,now);
    CHECK(pilot.own(now) && pilot.own(now)->wButtons==XINPUT_GAMEPAD_A);
    press.step(Wait::start,true,1,-1,dt);CHECK(press.asked());
    CHECK(pilot.own(now+199) && !pilot.own(now+200));     // the game does not read any more
    // Gone.
    pilot.step(false,none,false,now+3000);CHECK(!pilot.own(now+3000));
    // And who plays with it alone: what it says is what is down now, not what lay there before.
    PadPilot sole;
    for(int n=0;n<200;++n){
        now+=11;
        const auto& is=n/10%2?a:none;
        sole.step(true,is,false,now);
        CHECK(sole.own(now) && sole.own(now)->wButtons==is.wButtons);
    }
}
// Every switch by one press of one picture, and nothing without it.
void hands(){
    const XrPosef anchor{{0,.3826834f,0,.9238795f},{.4f,1.2f,-1.7f}};
    for(const float rate:{30.f,45.f,60.f,90.f,144.f}) for(const int kind:{0,1,2}){     // cold; some of them up; all of them up (after a shutdown)
        const float step=1/rate;
        Ignition panel;
        panel.legacyPause=false;
        if(kind) for(int k=0;k<Ignition::switches;++k) panel.travel[k]=kind==2 || k%3==0?1.f:0.f;
        desktop::StartHands start;
        StartPress press;
        GlovePose gloves[2];
        const auto picture=[&](bool a,bool menu){
            const auto what=panel.powered?Wait::none:kind==2?Wait::restart:Wait::start;
            press.step(what,!menu,int(a),0,step);
            if(press.asked()) start.ask();
            const auto to=start.step(panel,panel.startEnabled && !panel.powered,false,press.asked() && !menu,step,anchor);
            for(int i=0;i<2;++i){
                HandInput h;
                if(to[i]) h=*to[i];
                else{gloves[i]={};continue;}
                gloves[i].update(h,anchor);
            }
            panel.update(gloves,step);
            CHECK(!panel.pausePulse);
        };
        for(int n=0;n<int(rate*600);++n){picture(false,false);CHECK(!panel.powered && !start.away());}      // ten minutes
        picture(true,false);
        int n=1;
        bool menu=kind==1;      // the menu comes in the middle of it, once
        for(;!panel.powered && n<int(rate*20);++n){
            picture(false,false);
            if(menu && n==int(rate*.8f)){
                menu=false;
                for(int k=0;k<int(rate*3);++k) picture(false,true);
                CHECK(!panel.powered && !start.away());
            }
        }
        CHECK(panel.powered && !press.overdue(Wait::start));
        if(rate==90) std::printf("%s: %.2f s from the press to the starter\n",kind==0?"cold":kind==1?"three up, a menu in between":"all of them up",n*step);
        CHECK(n*step<(kind==2?1.f:4.5f));
        for(int k=0;k<int(rate*2);++k) picture(k%2,false);        // pressed on: the starter is not pushed again
        CHECK(!start.away());
    }
}
// Everything at random, the right thing by the simplest rules beside it.
void anyhow(){
    std::mt19937 r(161);
    unsigned starts=0;
    for(int round=0;round<4000;++round){
        StartPress p;
        bool free=false,down=false,upSeen=false,asked=false;
        float since=0;
        for(int n=0;n<900;++n){
            if(r()%120==0) free=!free;
            if(r()%25==0) down=!down;
            since=free?since+dt:0;
            const bool counts=free && since>=StartPress::calm;
            asked|=counts && upSeen && down;
            upSeen=counts && !down;
            p.step(Wait::start,free,down,-1,dt);
            CHECK(p.asked()==asked);
            if(asked) break;
        }
        starts+=asked;
    }
    CHECK(starts>1000);
}
}
int main(){
    presses();whose();hands();anyhow();
    std::puts("start press: nothing by itself, nothing of the VR controllers, and one press is enough");
    return 0;
}
