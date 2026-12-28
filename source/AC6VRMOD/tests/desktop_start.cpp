// The pilot's own hands start the cabin (src/desktop_start.hpp) through the real Ignition, at 30 to 144 pictures a second.
#include "../src/aux_switches.hpp"
#include "../src/coop_squad_down.hpp"
#include "../src/desktop_start.hpp"
#include <cstdio>
#include <cstdlib>
using namespace ac6;
#define CHECK(...) do{ if(!(__VA_ARGS__)){ std::printf("line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1);} }while(0)
int main(){
    for(const XrPosef anchor:{XrPosef{{0,0,0,1},{0,0,-2}},XrPosef{{0,.3826834f,0,.9238795f},{.4f,1.2f,-1.7f}}})
    for(const float rate:{30.f,60.f,90.f,144.f}){
        const float dt=1/rate;
        Ignition panel;
        panel.legacyPause=false;
        desktop::StartHands start;
        GlovePose gloves[2];
        Vec last[2]{grips[0],grips[1]};
        float fastest=0;
        AllyButton square;
        bool live=false;     // the cabin runs
        int pushed=0;
        AuxSwitches aux;     // SCAN, AUTO SCAN and the four of the purge
        ScanPanel scan;
        int toggled=0,asked=0;
        const auto step=[&](bool wanted,bool scans=false){
            const auto to=start.step(panel,panel.startEnabled && !panel.powered,live,wanted,dt,anchor,scans);
            for(int i=0;i<2;++i){
                HandInput h;
                if(to[i]) h=*to[i];
                else{h.tracked=h.oriented=true;h.pressure=1;h.rotation=anchor.orientation;}
                if(!to[i]){gloves[i]={};last[i]=grips[i];continue;}
                gloves[i].update(h,anchor);
                CHECK(gloves[i].visible);
                const Vec d=minus(gloves[i].basis.position,last[i]);
                fastest=std::max(fastest,std::sqrt(dot(d,d))*rate);
                last[i]=gloves[i].basis.position;
            }
            panel.update(gloves,dt);
            pushed+=square.update(gloves,dt,live);
            GlovePose seen[2]{gloves[0],gloves[1]};
            for(int i=0;i<2;++i) if(!to[i]) seen[i].update(desktop::holding(i,XINPUT_GAMEPAD{},Levers{},anchor),anchor);
            aux.update(seen,dt,live);
            CHECK(aux.pulse==AuxSwitches::None && !aux.purging());      // on no way over the console
            toggled+=aux.autoHand>=0;
            CHECK(aux.autoHand!=0);
            scan.update(dt,live,seen,-1,aux.autoHand,false);
            asked+=scan.request.hand>=0;
            return int(bool(to[0]))+2*int(bool(to[1]));
        };
        // Not wanted, or only touched: nobody moves.
        for(int n=0;n<rate;++n) CHECK(step(false)==0);
        for(int n=0;n<rate*.2f;++n) CHECK(step(true)==0);
        for(int n=0;n<rate;++n) CHECK(step(false)==0);
        for(int k=0;k<Ignition::Count;++k) CHECK(panel.travel[k]==0);
        // Held for a second and let go: some are in, they stay, the hands go home and nothing more happens.
        for(int n=0;n<rate*1.3f;++n) step(true);
        for(int n=0;n<rate*1.5f;++n) step(false);
        int in=0;
        for(int k=0;k<Ignition::switches;++k) in+=panel.travel[k]==1;
        CHECK(in>=2 && in<Ignition::switches && !panel.powered && step(false)==0);
        // Held again: the rest, and the starter last.
        float took=0;
        bool ready=false;
        while(!panel.powered && took<10){
            step(true);took+=dt;
            ready|=panel.ready();
            CHECK(!panel.powered || ready);
        }
        CHECK(panel.powered && took<5);
        // The button may stay down: the hands go back, and the starter is not pushed twice.
        for(int n=0;n<rate*2;++n){step(true);CHECK(!panel.pausePulse);}
        CHECK(step(true)==0);
        // The cabin runs. The hold that started it pushes nothing more; a new one is the left hand on IFF OVERRIDE, once.
        for(int n=0;n<rate*2;++n){live=true;CHECK(step(true)==0);}
        step(false);
        for(int n=0;n<rate*.9f;++n) CHECK(step(true)==0);
        for(int n=0;n<rate*.5f;++n) CHECK(step(false)==0);
        CHECK(!pushed);
        int away=0;
        for(int n=0;n<rate*4;++n) away|=step(true);
        CHECK(away==1 && pushed==1 && step(true)==0);
        for(int n=0;n<rate;++n) step(false);
        for(int n=0;n<rate*1.1f;++n) step(true);                 // let go of early: the push that has begun is finished
        for(int n=0;n<rate*2;++n) step(false);
        CHECK(pushed==2 && panel.powered && !panel.pausePulse);
        // The scan button: a press is the game's own; held for a second it is the right hand on AUTO SCAN, once for a hold.
        CHECK(!toggled && !scan.automatic);
        for(int n=0;n<rate*.9f;++n) CHECK(step(false,true)==0);
        for(int n=0;n<rate*.5f;++n) CHECK(step(false)==0);
        away=0;
        for(int n=0;n<rate*4;++n) away|=step(false,true);
        CHECK(away==2 && toggled==1 && scan.automatic && step(false,true)==0);
        asked=0;
        for(int n=0;n<rate*5;++n) step(false);
        CHECK(asked>=9 && asked<=11);                            // every half second, also while the hand is on its stick
        for(int n=0;n<rate*2;++n) step(false,true);
        for(int n=0;n<rate;++n) step(false);
        CHECK(toggled==2 && !scan.automatic && pushed==2 && !panel.pausePulse);
        // Both buttons at once: each hand has its own way.
        away=0;
        for(int n=0;n<rate*3;++n) away|=step(true,true);
        for(int n=0;n<rate;++n) step(false);
        CHECK(away==3 && pushed==3 && toggled==3 && scan.automatic);
        live=false;
        step(false);
        CHECK(!scan.automatic);
        // From cold in one hold.
        panel.reset();panel.legacyPause=false;
        float whole=0;
        while(!panel.powered && whole<10){step(true);whole+=dt;}
        CHECK(panel.powered && whole<4.5f);
        // A restart that is not allowed yet: all switches are in, the starter waits for the word.
        Ignition again;
        again.running();again.powered=false;again.startEnabled=false;again.legacyPause=false;
        panel=again;start.clear();
        for(int n=0;n<rate*2;++n) CHECK(step(true)==0 && !panel.powered);
        panel.startEnabled=true;
        for(int n=0;n<rate*2 && !panel.powered;++n) step(true);
        CHECK(panel.powered);
        // Shot down: the power word stays, the switches fall. The same hold puts them up, the starter is not theirs.
        for(int k=0;k<Ignition::switches;++k) panel.travel[k]=0;
        panel.startEnabled=false;
        float up=0;
        while(!panel.ready() && up<10){step(true);up+=dt;}
        CHECK(up<4);
        for(int n=0;n<rate;++n) step(true);
        CHECK(step(true)==0 && panel.ready());
        // The same hands as the co-op gets them after a shutdown (Display::submittedSeat, SeatRestart): nothing before the
        // meter is full, then one push of the starter, and none for a player who does not hold the button.
        {
            Ignition cabin;
            cabin.running();cabin.legacyPause=false;
            // From the version on whose switches fall with the AC: none has current at first. Before that they stay up.
            const auto current=[&](bool on){[&](auto& c){if constexpr(requires{c.asleep;}) c.asleep=on?0u:255u;}(cabin);};
            [](auto& c){if constexpr(requires{c.trip();}) c.trip();}(cabin);
            current(false);
            desktop::StartHands hands;
            coopdown::SeatRestart seat;
            int64_t when=1'000'000'000;
            const auto shown=[&](bool full,bool wanted){
                when+=int64_t(dt*1e9f);
                const auto to=hands.step(cabin,full,false,wanted,dt,anchor);
                HandInput h[2];
                for(int i=0;i<2;++i) h[i]=to[i]?*to[i]:desktop::holding(i,XINPUT_GAMEPAD{},Levers{},anchor);
                RestartHands key;
                GlovePose pose[2];
                for(int i=0;i<2;++i) pose[i].update(h[i],anchor);
                cabin.update(pose,dt);
                CHECK(!cabin.pausePulse);
                [&](auto& k){if constexpr(requires{k.switches;}) k.switches=cabin.ready();}(key);
                key.when=when;key.lobby=1;key.session=2;key.sortie=3;key.pilot=4;key.lease=5;key.shutdown=6;key.actor=7;
                auto sent=RestartHands::capture(key,anchor,h);
                CHECK(sent);
                sent->switches=cabin.ready();   // as Display::submittedSeat
                return seat.step(sent,6,full).pressed;
            };
            const bool falls=!cabin.ready();
            for(int n=0;n<rate*2;++n) CHECK(!shown(false,true));
            CHECK(cabin.ready()!=falls);                              // no current: the hands leave them alone
            current(true);
            for(int n=0;n<rate*5;++n) CHECK(!shown(false,true));
            CHECK(cabin.ready());                                     // up again, and the starter waits for the meter
            for(int n=0;n<rate*2;++n) CHECK(!shown(true,false));
            int n=0;
            CHECK(!hands.holds());
            while(!shown(true,true)) CHECK(++n<rate*3);
            CHECK(hands.holds());
            CHECK(n>rate*.3f);
        }
        std::printf("%3.0f a second: all in one hold %.2f s, hands at most %.1f m/s\n",rate,whole,fastest);
    }
    std::puts("desktop start: eight switches, the starter, IFF OVERRIDE and AUTO SCAN by the pilot's hands");
    return 0;
}
