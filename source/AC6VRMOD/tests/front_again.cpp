// When the game asks for its place in front after the headset's menu (front_again.hpp), at the rates of the headsets.
#include "front_again.hpp"
#include <cstdio>
#include <cstdlib>
#pragma comment(lib,"user32")
#define CHECK(e) do{if(!(e)){std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#e);std::exit(1);}}while(0)
using namespace ac6;
namespace {
struct Rig {
    FrontAgain f;
    unsigned hz;
    double now=50000;
    int asked{},told{};
    ULONGLONG lasted{},last{};
    // `comes`: Windows gives the place this many ms after it was asked for the first time; below 0 never.
    void run(int ms,bool given,bool& front,int comes=-1){
        double first=0;
        for(const double end=now+ms;now<end;){
            now+=1000./hz;
            const auto t=ULONGLONG(now);
            if(first && comes>=0 && now-first>=comes) front=true;
            if(f.step(given,front,t)){++asked;CHECK(!front && (!last || t-last>=FrontAgain::again));last=t;if(!first) first=now;}
            told+=f.stuck(t);
            if(f.lasted()) lasted=f.lasted();
        }
    }
};
}
int main(){
    for(unsigned hz:{30u,72u,80u,90u,120u,144u}){
        {   // as it was on 2026-12-24: another window stays in front. Now it is asked for, and comes.
            Rig r{{},hz};bool front=true;
            r.run(3000,true,front);CHECK(!r.asked);
            r.run(5000,false,front);front=false;
            r.run(200,true,front,20);CHECK(!r.asked);                      // Windows and SteamVR may still be at it
            r.run(1000,true,front,20);CHECK(front && r.asked==1 && !r.told);
            r.run(20000,true,front);CHECK(r.asked==1);
        }
        {   // most of the time it is in front at once
            Rig r{{},hz};bool front=true;
            r.run(20000,true,front);CHECK(!r.asked && !r.told);
            front=false;r.run(20000,true,front);                            // the player's own doing, later: left alone, and in the log
            CHECK(!r.asked && r.told==1 && !r.lasted);
            front=true;r.run(100,true,front);CHECK(r.lasted>19000 && r.lasted<20200 && r.told==1);
        }
        {   // in front, and gone within the first second: SteamVR was a moment late
            Rig r{{},hz};bool front=true;
            r.run(400,true,front);front=false;
            r.run(300,true,front,50);CHECK(r.asked==1 && front);
        }
        {   // Windows says no: a few times, and then no more
            Rig r{{},hz};bool front=false;
            r.run(30000,true,front);
            CHECK(r.asked>=4 && r.asked<=6 && r.told==1);
            // the next time the headset gives them back it is asked for again
            const int before=r.asked;
            r.run(100,false,front);r.last=0;r.run(600,true,front);CHECK(r.asked==before+1);
        }
        {   // the headset's menu is up, or it lies on the table: nothing
            Rig r{{},hz};bool front=false;
            r.run(30000,false,front);CHECK(!r.asked && !r.told);
        }
    }
    CHECK(!ownWindow());                                                    // a test has none
    std::puts("front again ok: 6 rates, asked for once, left alone later, refused, headset off");
}
