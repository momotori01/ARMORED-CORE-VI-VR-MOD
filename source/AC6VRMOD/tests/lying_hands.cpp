// Whose hands the pilot has while controllers lie beside the gamepad (lying_hands.hpp), at the rates of the headsets.
#include "lying_hands.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#define CHECK(e) do{if(!(e)){std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#e);std::exit(1);}}while(0)
using namespace ac6;
namespace {
struct Rig {
    LyingHands lying;
    HandInput h[2]{};
    XINPUT_GAMEPAD p{};
    bool plays=true,on{};
    int hz,n{};
    int64_t now=1'000'000'000;
    explicit Rig(int rate):hz(rate){for(int i=0;i<2;++i){h[i].tracked=h[i].oriented=true;h[i].position={i?.3f:-.3f,.7f,-.4f};}}
    void frame(){
        now+=1'000'000'000/hz;++n;
        HandInput seen[2]{h[0],h[1]};
        for(auto& s:seen) s.position.x+=.004f*std::sin(float(n));   // what a headset sees of a thing that lies still
        on=lying.step(seen,p,plays,now);
    }
    bool run(int ms){for(int k=0;k<=ms*hz/1000;++k) frame();return on;}
};
}
int main(){
    for(int hz:{30,72,90,144}){
        {   // laid down, and then the gamepad: after two seconds, by a button, a trigger or a stick
            for(int by=0;by<3;++by){
                Rig r(hz);
                CHECK(!r.run(5000));
                if(by==0) r.p.wButtons=XINPUT_GAMEPAD_A;else if(by==1) r.p.bRightTrigger=255;else r.p.sThumbLY=30000;
                r.frame();CHECK(r.on);
                r.p={};CHECK(r.run(60000));                          // and it stays, whatever the gamepad does
                r.h[1].position.y+=.4f;CHECK(r.run(500));            // carried away: nothing pressed
                r.h[1].pressure=1;r.frame();CHECK(!r.on);            // gripped: at once
                r.h[1].pressure=0;CHECK(!r.run(5000));               // let go of: still the real ones
            }
        }
        {   // used a moment ago: not before the two seconds are over, but then without another press
            Rig r(hz);
            r.h[0].trigger=1;r.run(300);r.h[0].trigger=0;
            r.p.sThumbLX=30000;CHECK(!r.run(1800));CHECK(r.run(400));
        }
        {   // a stick that does not come back, a trigger under a cushion, a button that hangs: nothing done, for ever
            Rig r(hz);
            r.p.sThumbLX=14000;r.p.bLeftTrigger=200;r.p.wButtons=XINPUT_GAMEPAD_X;
            CHECK(!r.run(30000));
            r.p.sThumbLX=14700;CHECK(!r.run(3000));
            r.p.wButtons|=XINPUT_GAMEPAD_BACK;r.frame();CHECK(r.on);
        }
        for(int by=0;by<4;++by){   // held while a controller was touched, and let go of later: nothing done. The next push is
            Rig r(hz);
            XINPUT_GAMEPAD full{};
            if(by==0) full.sThumbLX=32767;else if(by==1) full.sThumbRY=-32768;else if(by==2) full.bRightTrigger=255;else full.wButtons=XINPUT_GAMEPAD_A;
            r.p=full;CHECK(!r.run(3000));
            r.p={};CHECK(!r.run(3000));
            r.p=full;r.frame();CHECK(r.on);
        }
        {   // the hands have the game, or nothing of a gamepad is there
            Rig r(hz);r.plays=false;r.run(5000);r.p.wButtons=XINPUT_GAMEPAD_A;CHECK(!r.run(3000));
            r.plays=true;r.frame();CHECK(r.on);
            r.plays=false;r.frame();CHECK(!r.on);
        }
        {   // in the hands, moving about over the switches: never the gamepad's, though it is pressed
            Rig r(hz);
            for(int k=0;k<20*hz;++k){r.h[0].position.z=-.4f+.15f*std::sin(k*6.f/hz);r.p.wButtons=k/hz%2?XINPUT_GAMEPAD_A:0;r.frame();CHECK(!r.on);}
        }
        {   // asleep on the table: no place any more
            Rig r(hz);r.run(1000);r.h[0]=r.h[1]={};r.run(4000);r.p.sThumbRY=-30000;r.frame();CHECK(r.on);
            Rig hold(hz);hold.h[1]={};hold.h[1].unseen=.5f;hold.h[1].pressure=1;hold.run(5000);hold.p.wButtons=XINPUT_GAMEPAD_A;CHECK(!hold.run(5000));   // out of sight, but gripped
        }
    }
    std::puts("lying hands ok: 4 rates, laid down, taken up, drift, over the switches, asleep, out of sight");
}
