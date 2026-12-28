// The game's own rumble in the hands, with the ticks of the cabin over it: what the runtime is told, and above all that
// nothing goes on shaking. CPU only; the last two parts wait for the guard's real clock, some seconds.
#include "haptics.hpp"
#include <cstdio>
#include <thread>
#include <vector>

namespace {
using namespace ac6::haptics;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"haptics:%d %s\n",__LINE__,#x);return false;} }while(0)
bool near_(float a,float b){return std::abs(a-b)<.005f;}

// A runtime that holds a vibration as Virtual Desktop's does: past its length until the next sync, for ever without one.
struct Runtime {
    struct One { float strength{};bool light{};Nanos until{}; } hand[2];
    Nanos now=1000*ms;
    int plays{},stops{},perHand[2]{},lapsed{};      // lapsed: ran out by its length, no stop was sent
    void send(int i,const Order& o){
        if(o.kind==Order::Stop){++stops;hand[i]={};return;}
        ++plays;++perHand[i];
        hand[i]={o.strength,o.light,now+o.length};
    }
    void sync(){for(auto& h:hand) if(now>=h.until){lapsed+=h.strength>0;h={};}}
    bool still() const {return !hand[0].strength && !hand[1].strength;}
};
struct Rig {
    Runtime rt;
    Wish wish;
    Output out;
    bool live=true,gameRuns=true;
    uint16_t heavy{},light{};
    Rig(){open();}
    void open(){out.open([this](int i,const Order& o){rt.send(i,o);},false);}
    // One picture: the game's thread asks as often as it does in play, then the display looks.
    void step(Nanos length=11*ms){
        rt.now+=length;
        if(gameRuns) wish.ask(heavy,light,rt.now);
        if(live) rt.sync();
        out.frame(wish.take(rt.now),live,rt.now);
    }
    void run(Nanos length){for(const auto end=rt.now+length;rt.now<end;) step();}
};

bool recentre(){
    Rig r;
    for(int i=0;i<300;++i){
        r.rt.now+=10*ms;r.rt.sync();
        r.out.frame({},true,r.rt.now,true);
        REQUIRE(!r.rt.hand[0].strength && near_(r.rt.hand[1].strength,.32f) && !r.rt.hand[1].light);
    }
    REQUIRE(!r.rt.lapsed && r.rt.perHand[1]>75 && r.rt.perHand[1]<=120);
    r.out.frame({},true,r.rt.now+ms,false);
    REQUIRE(r.rt.still());
    r.out.frame({.8f,0},true,r.rt.now+2*ms,true);
    REQUIRE(near_(r.rt.hand[0].strength,.8f) && near_(r.rt.hand[1].strength,.32f));
    // During a right hold: no gap on the transition to pause, on a tick,
    // or on the longest sample interval just before the next renewal.
    r.rt.now+=2*ms;
    r.out.silenceGame();
    REQUIRE(!r.rt.hand[0].strength && near_(r.rt.hand[1].strength,.32f));
    r.out.tick(1,.6f,20*ms,r.rt.now);
    REQUIRE(near_(r.rt.hand[1].strength,.32f));
    for(int k=0;k<20;++k) for(int dt:{24,120}){
        r.rt.now+=dt*ms;
        REQUIRE(r.rt.hand[1].until>r.rt.now); // the left is ordinary 100 ms game rumble
        r.rt.sync();
        r.out.frame({0,.95f},true,r.rt.now,true);
        REQUIRE(near_(r.rt.hand[0].strength,.95f) && near_(r.rt.hand[1].strength,.32f));
    }
    r.out.frame({0,.32f},true,r.rt.now+ms,false);
    REQUIRE(near_(r.rt.hand[1].strength,.32f) && r.rt.hand[1].light);
    r.out.frame({},true,r.rt.now+2*ms,true);
    REQUIRE(!r.rt.hand[1].light && near_(r.rt.hand[1].strength,.32f));
    r.out.frame({},false,r.rt.now+3*ms,true);
    REQUIRE(r.rt.still());
    return true;
}
bool asked(){
    Rig r;
    // Nothing asked: nothing sent, not even a stop.
    r.run(500*ms);
    REQUIRE(!r.rt.plays && !r.rt.stops);
    // Held for a second: both hands, without a gap, at the strength of the game, with few calls.
    r.heavy=65535/2;r.step();
    REQUIRE(near_(r.rt.hand[0].strength,.5f) && near_(r.rt.hand[1].strength,.5f) && !r.rt.hand[0].light);
    for(int i=0;i<90;++i){r.step();REQUIRE(!r.rt.still());}
    REQUIRE(r.rt.perHand[0]==r.rt.perHand[1] && r.rt.perHand[0]<=20 && !r.rt.lapsed);
    // The same with the slowest pictures that a game in play has.
    for(int i=0;i<30;++i) r.step(38*ms);
    REQUIRE(!r.rt.lapsed);
    // The game's zero ends it in the next picture.
    r.heavy=0;r.step();
    REQUIRE(r.rt.still() && r.rt.stops==2);
    const int plays=r.rt.plays;
    r.run(500*ms);
    REQUIRE(r.rt.still() && r.rt.plays==plays && r.rt.stops==2);
    // The light motor alone is the finer feeling; with the heavy one stronger it is the plain one.
    r.light=0x7fff;r.step();
    REQUIRE(near_(r.rt.hand[0].strength,.5f) && r.rt.hand[0].light);
    r.heavy=0xffff;r.step();
    REQUIRE(near_(r.rt.hand[1].strength,1) && !r.rt.hand[1].light);
    // Two that are nearly as strong do not change the tone to and fro.
    r.heavy=r.light=0x4000;r.step();
    const bool tone=r.rt.hand[0].light;
    for(int i=0;i<40;++i){r.heavy=uint16_t(0x4000+(i&1?600:-600));r.step();REQUIRE(r.rt.hand[0].light==tone);}
    // The strength follows, up and down.
    float last=2;
    r.light=0;
    for(int v=0xff00;v>0x1000;v-=0x0800){r.heavy=uint16_t(v);r.step();REQUIRE(r.rt.hand[0].strength<last && near_(r.rt.hand[0].strength,v/65535.f));last=r.rt.hand[0].strength;}
    return true;
}
// A knock that lasted one frame of the game, between two pictures of the headset.
bool knock(){
    Rig r;r.step();
    r.wish.ask(0xc000,0,r.rt.now+1*ms);
    r.wish.ask(0,0,r.rt.now+6*ms);
    r.gameRuns=false;r.step();
    REQUIRE(near_(r.rt.hand[0].strength,.75f) && near_(r.rt.hand[1].strength,.75f));
    r.gameRuns=true;r.step();
    REQUIRE(r.rt.still());
    return true;
}
bool ends(){
    // The game stops asking, with the motors still on: a load, a hang, its end.
    {Rig r;r.heavy=0xffff;r.run(300*ms);REQUIRE(!r.rt.still());
     r.gameRuns=false;r.run(Wish::fresh+20*ms);REQUIRE(r.rt.still());
     const int n=r.rt.plays;r.run(1000*ms);REQUIRE(r.rt.still() && r.rt.plays==n);
     r.gameRuns=true;r.step();REQUIRE(!r.rt.still());}
    // The runtime listens no more (the headset is off, a dashboard is up): both hands are told to stop, once.
    {Rig r;r.heavy=0xffff;r.run(300*ms);
     r.live=false;r.step();REQUIRE(r.rt.still() && r.rt.stops==2);
     const int n=r.rt.plays;r.run(500*ms);REQUIRE(r.rt.stops==2 && r.rt.plays==n);
     r.live=true;r.step();REQUIRE(!r.rt.still());}
    // A change of the view, a pause, a menu: silence() at any moment; what the game still asks comes again.
    {Rig r;r.light=0x7fff;r.run(100*ms);
     r.out.silence();REQUIRE(r.rt.still() && r.rt.stops==2);
     r.step();REQUIRE(!r.rt.still());
     r.light=0;r.step();REQUIRE(r.rt.still());
     const int n=r.rt.stops;r.out.silence();REQUIRE(r.rt.stops==n+2);}     // also when nothing is known to play
    // The end of the session.
    {Rig r;r.heavy=0xffff;r.run(100*ms);
     r.out.silence();r.out.close();REQUIRE(r.rt.still());
     const int n=r.rt.plays,s=r.rt.stops;
     r.run(300*ms);r.out.tick(0,1,20*ms,r.rt.now);r.out.silence();REQUIRE(r.rt.plays==n && r.rt.stops==s);
     r.open();r.step();REQUIRE(!r.rt.still());}
    // At any random mix of all that: the hands are still one picture after the last reason to shake is gone.
    {Rig r;unsigned seed=7;const auto dice=[&](unsigned n){seed=seed*1664525u+1013904223u;return (seed>>16)%n;};
     for(int round=0;round<4000;++round){
         switch(dice(7)){
         case 0:r.heavy=uint16_t(dice(65536));break;
         case 1:r.light=uint16_t(dice(32768));break;
         case 2:r.heavy=r.light=0;break;
         case 3:r.live=!r.live;break;
         case 4:r.out.tick(int(dice(2)),dice(100)/100.f,Nanos(1+dice(60))*ms,r.rt.now);break;
         case 5:r.out.silence();break;
         case 6:r.gameRuns=!r.gameRuns;break;
         }
         r.step(Nanos(5+dice(60))*ms);
         if(round%8) continue;
         r.heavy=r.light=0;r.live=r.gameRuns=true;
         r.run(80*ms);
         REQUIRE(r.rt.still());
     }}
    return true;
}
bool ticks(){
    // Alone: at once, once, with its own length, and one stop after it.
    {Rig r;r.step();
     r.out.tick(1,.25f,20*ms,r.rt.now);
     REQUIRE(r.rt.plays==1 && near_(r.rt.hand[1].strength,.25f) && r.rt.hand[1].until==r.rt.now+20*ms && !r.rt.hand[0].strength);
     r.run(200*ms);REQUIRE(r.rt.plays==1 && r.rt.stops==1 && r.rt.still());
     // The weaker of two at the same time is not felt; the stronger takes its place.
     r.out.tick(0,.8f,60*ms,r.rt.now);r.out.tick(0,.25f,20*ms,r.rt.now);REQUIRE(r.rt.plays==2 && near_(r.rt.hand[0].strength,.8f));
     r.run(100*ms);
     r.out.tick(0,.25f,20*ms,r.rt.now);r.out.tick(0,.8f,60*ms,r.rt.now);REQUIRE(r.rt.plays==4 && near_(r.rt.hand[0].strength,.8f));
     r.out.tick(2,1,ms,r.rt.now);r.out.tick(-1,1,ms,r.rt.now);r.out.tick(0,0,ms,r.rt.now);r.out.tick(0,1,0,r.rt.now);REQUIRE(r.rt.plays==4);}
    // Over a rumble: more on top in that hand, the rumble goes on after it, in the other all the time.
    {Rig r;r.heavy=0x4000;r.run(100*ms);
     r.out.tick(0,.25f,20*ms,r.rt.now);REQUIRE(near_(r.rt.hand[0].strength,.5f) && near_(r.rt.hand[1].strength,.25f));
     r.step();REQUIRE(near_(r.rt.hand[0].strength,.5f));
     r.step();REQUIRE(near_(r.rt.hand[0].strength,.25f) && !r.rt.still());
     // A rumble at its full strength has no room above: a short gap instead.
     r.heavy=0xffff;r.step();
     r.out.tick(0,.25f,20*ms,r.rt.now);REQUIRE(near_(r.rt.hand[0].strength,.75f) && near_(r.rt.hand[1].strength,1));
     r.step();r.step();REQUIRE(near_(r.rt.hand[0].strength,1));
     // The rumble ends inside a tick: the tick is played to its end and no further.
     r.heavy=0x4000;r.step();
     r.out.tick(0,.8f,60*ms,r.rt.now);r.heavy=0;r.step();
     REQUIRE(r.rt.hand[0].strength>.7f && !r.rt.hand[1].strength);
     r.run(80*ms);REQUIRE(r.rt.still());}
    // Its end falls between the sync and the look of one picture, and no other picture comes: the stop is told then.
    {Rig r;r.step();r.out.tick(0,.25f,20*ms,r.rt.now);
     r.rt.now+=19*ms;r.rt.sync();REQUIRE(!r.rt.still());
     r.rt.now+=2*ms;r.out.frame({},true,r.rt.now);REQUIRE(r.rt.still());}
    // A change of the view inside a tick: the rest of the tick comes with the next picture, the rumble does not.
    {Rig r;r.heavy=0x8000;r.run(50*ms);r.out.tick(1,.3f,60*ms,r.rt.now);r.out.silence();REQUIRE(r.rt.still());
     r.heavy=0;r.step();REQUIRE(near_(r.rt.hand[1].strength,.3f) && !r.rt.hand[0].strength);
     r.run(80*ms);REQUIRE(r.rt.still());}
    return true;
}
// The hands or the gamepad: whichever the pilot used last.
bool owner(){
    Rig r;r.heavy=0x8000;r.step();REQUIRE(!r.rt.still());          // a gamepad that was never touched
    r.wish.padUsed(r.rt.now);r.step();REQUIRE(r.rt.still());
    r.wish.handsUsed(r.rt.now);r.step();REQUIRE(!r.rt.still());
    r.wish.padUsed(r.rt.now+1);r.step();REQUIRE(r.rt.still());
    return true;
}
bool lines(){
    Record rec;
    REQUIRE(!rec.add({},0,0));
    REQUIRE(!rec.add({.5f,0},.5f,10*ms) && !rec.add({.3f,.2f},.44f,20*ms));
    const auto l=rec.add({},0,30*ms);
    REQUIRE(l && l->length==20*ms && l->pictures==2 && near_(l->most.heavy,.5f) && near_(l->most.light,.2f) &&
            near_(l->mean.heavy,.4f) && near_(l->mean.light,.1f) && near_(l->sent,.5f));
    REQUIRE(!rec.add({},0,40*ms));
    return true;
}
template<class F> bool within(int most,F done){
    for(const auto end=ac6::haptics::clock()+most*ms;!done() && ac6::haptics::clock()<end;) Sleep(5);
    return done();
}
// The game's thread and the display's, and a display that is held up with the motors on.
bool threads(){
    struct Log { std::atomic<int> plays{},stops{}; } log;
    const auto now=[]{return ac6::haptics::clock();};
    Output out;out.open([&log](int,const Order& o){++(o.kind==Order::Play?log.plays:log.stops);},true);
    Wish w;
    std::jthread game([&](std::stop_token end){while(!end.stop_requested()){w.ask(0x9000,0x1000,now());Sleep(2);}});
    const auto picture=[&]{w.ask(0x9000,0x1000,now());out.frame(w.take(now()),true,now());};
    for(int i=0;i<20;++i){picture();Sleep(5);}
    const int before=log.stops,late=int(out.lateStops());
    picture();
    REQUIRE(log.plays>=2 && within(10000,[&]{return log.stops>=before+2;}) && int(out.lateStops())>late);
    // The guard has nothing more to say, and the next picture plays again.
    Sleep(600);
    const int stops=log.stops,plays=log.plays;
    Sleep(300);
    REQUIRE(log.stops==stops && log.plays==plays);
    picture();
    REQUIRE(log.plays==plays+2);
    // A tick whose end nobody looks at.
    out.silence();
    const int still=log.stops;
    out.tick(0,.25f,20*ms,now());
    REQUIRE(within(10000,[&]{return log.stops>=still+2;}));
    out.silence();out.close();
    const int done=log.stops;
    picture();Sleep(400);
    REQUIRE(log.stops==done);
    return true;
}
// A runtime that does not come back from the guard's call. The display's thread must go on, or the game stands still:
// this test then hangs instead of failing.
bool hangs(){
    static struct { std::atomic<int> in{},stops{};std::atomic<bool> hold{true}; } rt;     // outlives what is left behind
    const auto now=[]{return ac6::haptics::clock();};
    const auto send=[mine=GetCurrentThreadId()](int,const Order& o){
        if(o.kind!=Order::Stop) return;
        ++rt.in;
        while(rt.hold && GetCurrentThreadId()!=mine) Sleep(1);
        ++rt.stops;
    };
    for(const bool leave:{true,false}){
        Output out;out.open(send,true);
        const int in=rt.in;
        out.frame({1,0},true,now());
        REQUIRE(within(10000,[&]{return rt.in>in;}));
        // It plays again and is held up again: the guard does not send a second thread after the first.
        out.frame({1,0},true,now());out.tick(0,1,20*ms,now());
        Sleep(600);
        REQUIRE(rt.in==in+1);
        out.silence();
        REQUIRE(!out.close(leave));
        out.open(send,true);out.silence();      // the next connection
    }
    rt.hold=false;
    REQUIRE(within(10000,[]{return rt.stops>=12;}));
    // Let go with the motors on, by a display that may not call the runtime itself: the guard says stop, at once.
    const int before=rt.stops;
    {Output out;out.open(send,true);out.frame({1,0},true,now());out.close(true);}
    REQUIRE(within(10000,[&]{return rt.stops>=before+2;}));
    {Output out;out.open(send,true);out.frame({1,0},true,now());REQUIRE(out.close());}
    return true;
}
// A tick that waits for the picture in which the push is seen.
bool pictures(){
    {Rig r;r.step();
     r.out.tick(1,.6f,18*ms,r.rt.now,r.rt.now+15*ms);REQUIRE(!r.rt.plays);
     r.step(11*ms);REQUIRE(!r.rt.plays);
     r.step(11*ms);REQUIRE(r.rt.plays==1 && near_(r.rt.hand[1].strength,.6f) && r.rt.hand[1].until==r.rt.now+18*ms && r.out.behind()==7*ms);
     r.run(200*ms);REQUIRE(r.rt.plays==1 && r.rt.stops==1 && r.rt.still());
     // The picture is there already, or its time makes no sense: at once.
     r.out.tick(0,.5f,18*ms,r.rt.now,r.rt.now-5*ms);REQUIRE(r.rt.perHand[0]==1);r.run(100*ms);
     r.out.tick(0,.5f,18*ms,r.rt.now,r.rt.now+900*ms);REQUIRE(r.rt.perHand[0]==2);r.run(100*ms);
     // Of two for one picture the stronger is felt, whichever came first. Each hand has its own.
     r.out.tick(0,.8f,60*ms,r.rt.now,r.rt.now+5*ms);r.out.tick(0,.25f,20*ms,r.rt.now,r.rt.now+5*ms);r.out.tick(1,.3f,20*ms,r.rt.now,r.rt.now+5*ms);
     r.step();REQUIRE(near_(r.rt.hand[0].strength,.8f) && near_(r.rt.hand[1].strength,.3f));r.run(100*ms);
     // More than there is room for: none is lost.
     const int n=r.rt.perHand[0];
     for(int i=0;i<4;++i) r.out.tick(0,.2f+.1f*i,20*ms,r.rt.now,r.rt.now+5*ms);
     REQUIRE(r.rt.perHand[0]==n);r.out.tick(0,.9f,20*ms,r.rt.now,r.rt.now+5*ms);REQUIRE(r.rt.perHand[0]==n+1 && near_(r.rt.hand[0].strength,.9f));r.run(100*ms);}
    // The runtime does not listen any more, or the connection is another one: it does not come later.
    {Rig r;r.step();r.out.tick(0,.8f,60*ms,r.rt.now,r.rt.now+15*ms);r.live=false;r.step();r.live=true;r.run(200*ms);REQUIRE(!r.rt.plays);
     r.out.tick(0,.8f,60*ms,r.rt.now,r.rt.now+15*ms);r.open();r.run(200*ms);REQUIRE(!r.rt.plays);
     r.out.tick(0,.8f,60*ms,r.rt.now,r.rt.now+15*ms);r.out.close();r.run(200*ms);REQUIRE(!r.rt.plays);}
    // By the clock, no picture comes: within 3 ms of its time in nearly all cases, never early, and the guard ends it.
    struct { std::mutex lock;std::vector<Nanos> plays;int stops{}; } log;
    Output out;
    out.open([&](int,const Order& o){const std::lock_guard l(log.lock);if(o.kind==Order::Play) log.plays.push_back(ac6::haptics::clock());else ++log.stops;},true);
    std::vector<Nanos> late;
    for(int i=0;i<60;++i){
        const auto now=ac6::haptics::clock(),when=now+(4+i%17)*ms;
        {const std::lock_guard l(log.lock);log.plays.clear();}
        out.tick(i&1,.6f,5*ms,now,when);
        for(int k=0;k<200;++k){Sleep(1);const std::lock_guard l(log.lock);if(!log.plays.empty()) break;}
        {const std::lock_guard l(log.lock);
         REQUIRE(log.plays.size()==1 && log.plays[0]>=when);
         late.push_back(log.plays[0]-when);}
        out.frame({},true,ac6::haptics::clock());
        Sleep(6);
        out.frame({},true,ac6::haptics::clock());
    }
    std::sort(late.begin(),late.end());
    std::printf("a tick by the clock: %.2f ms late in the middle, %.2f of 9 in 10, %.2f at the most\n",late[30]/1e6,late[54]/1e6,late.back()/1e6);
    REQUIRE(late[54]<3*ms);
    int before=0;
    {const std::lock_guard l(log.lock);before=log.stops;}
    out.tick(0,.6f,18*ms,ac6::haptics::clock(),ac6::haptics::clock()+10*ms);
    REQUIRE(within(10000,[&]{const std::lock_guard l(log.lock);return log.stops>=before+2;}));
    out.tick(0,.6f,18*ms,ac6::haptics::clock(),ac6::haptics::clock()+50*ms);
    REQUIRE(out.close());
    size_t played=0;
    {const std::lock_guard l(log.lock);played=log.plays.size();}
    Sleep(120);
    const std::lock_guard l(log.lock);
    REQUIRE(log.plays.size()==played);
    return true;
}
}
int main(){
    if(!recentre() || !asked() || !knock() || !ends() || !ticks() || !pictures() || !owner() || !lines() || !threads() || !hangs()) return 1;
    std::puts("haptics OK");
    return 0;
}
