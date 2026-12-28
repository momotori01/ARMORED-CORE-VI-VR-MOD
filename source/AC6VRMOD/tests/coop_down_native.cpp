// coop_down_native.hpp on a fake game that treats AP the way exe+0x82C6A0 does: with the bit it stops at 1.
static const char* const kTest="native down";
#include "coop_down_game.hpp"

namespace {
using coopdown::OwnDown;
using coopdown::PartnerDown;
const downed::Body body=downed::Body::around({0,0,0});
const downed::Motions motions;

void ownAc(){
    Game g;g.character(Game::a,8900,{});
    OwnDown d;
    double t=0;
    auto run=[&](uint64_t sortie,uint64_t restarted=0,uintptr_t c=Game::a){
        if(c) g.press(c);
        const auto s=d.step(g,c,{sortie,restarted,body,t+=1/60.});
        if(c) g.motion(c);
        return s;
    };
    // Solo: the game's own destruction.
    CHECK(!run(0).down && !g.bit(Game::a));
    auto s=run(7);CHECK(g.pressed(Game::a) && g.bit(Game::a) && !s.down && s.ap==8900 && s.apMax==8900 && !s.shutdown);
    g.hit(Game::a,8000);CHECK(!run(7).down);
    g.hit(Game::a,2000);CHECK(!g.destroyed && g.ap(Game::a)==1);
    s=run(7);CHECK(s.down && s.wentDown && s.shutdown==1 && s.bursts.count && !g.pressed(Game::a));
    CHECK(g.motion(Game::a)==motions.fall);
    g.hit(Game::a,500);s=run(7);CHECK(s.down && !s.wentDown && s.shutdown==1 && !g.destroyed);
    CHECK(run(7,2).down && g.ap(Game::a)==1); // not this shutdown
    g.poke<int32_t>(Game::data(Game::a)+revive::off::Data_Hp,8900);s=run(7);CHECK(s.down && s.ap==1 && g.ap(Game::a)==1);
    s=run(7,1);CHECK(!s.down && s.gotUp && s.ap==4450 && g.ap(Game::a)==4450);
    // It lies until its pilot can see it get up, and cannot be hurt before the controls answer.
    const auto flat=[&]{const auto n=g.motion(Game::a);return n>=10000 && n<=10131;};
    for(int i=0;i<150;++i){s=run(7,1);CHECK(!s.down && !s.gotUp && s.lies && s.helpless && d.rises() && !g.pressed(Game::a) && flat() && !g.destroyed);}
    for(int i=0;i<15;++i) s=run(7,1);
    CHECK(!s.lies && s.helpless && g.pressed(Game::a) && g.motion(Game::a)==motions.rise && g.ap(Game::a)==4450);
    for(int i=0;i<40;++i) s=run(7,1);
    CHECK(!s.lies && !s.helpless && !d.rises() && g.pressed(Game::a));
    g.hit(Game::a,9000);s=run(7,1);CHECK(s.wentDown && s.shutdown==2 && s.down); // the old answer does not count again
    CHECK(run(7,1).down && !run(7,2).down);
    // A checkpoint: a load without an AC, then a new one. The old memory is not touched.
    g.hit(Game::a,9000);CHECK(run(7,2).shutdown==3);
    const auto old=g.peek<uint8_t>(Game::data(Game::a)+revive::off::Data_Flags);
    CHECK(run(7,2,0).shutdown==3 && g.peek<uint8_t>(Game::data(Game::a)+revive::off::Data_Flags)==old);
    g.character(Game::b,8900,{});
    s=run(7,2,Game::b);CHECK(!s.down && g.bit(Game::b) && s.shutdown==3 && s.ap==8900);
    // The end of the sortie, and the next one counts from 1 again.
    s=run(0,0,Game::b);CHECK(!s.down && !g.bit(Game::b));
    run(8,0,Game::b);g.hit(Game::b,9000);CHECK(run(8,3,Game::b).shutdown==1 && run(8,3,Game::b).down);
    d.release(g);CHECK(!g.bit(Game::b));
    // Bit set by the game itself, as in the AC test: never taken away.
    Game own;own.character(Game::a,100,{});own.poke<uint8_t>(Game::data(Game::a)+revive::off::Data_Flags,1);
    OwnDown e;CHECK(!e.step(own,Game::a,{1,0,body,1}).down);e.step(own,Game::a,{0,0,body,2});CHECK(own.bit(Game::a));
    // Unreadable: nothing is claimed.
    own.blocks.erase(Game::data(Game::a));CHECK(!e.step(own,Game::a,{2,0,body,3}).down);
}
// The game processes the drop in its first handler, before the death mark reaches the second one.
void keepWeapons(){
    Game g;g.character(Game::a,8900,{});g.character(Game::b,9500,{});
    OwnDown d;PartnerDown p;downed::Bursts bursts;
    const auto step=[&](double t,uint64_t restart,bool down){
        const auto s=d.step(g,Game::a,{7,restart,body,t});
        CHECK(p.step(g,Game::b,{down?1:4750,down},body,t,bursts));
        g.motion(Game::a);g.motion(Game::b);
        return s;
    };
    step(0,0,false);
    // A deliberate purge before the hit must not be undone.
    g.dropped[Game::a]=2;
    for(int cycle=0;cycle<2;++cycle){
        const double t=10.*cycle;
        g.hit(Game::a,9000);
        CHECK(step(t+.1,cycle,true).wentDown);
        const auto before=g.otherSpecial;
        g.hand(Game::a,727,0);g.hand(Game::b,729,1);
        CHECK(g.otherSpecial==before+2);
        for(int frame=0;frame<460;++frame){
            const bool waiting=frame<220;
            const auto s=step(t+.12+frame/60.,cycle+!waiting,waiting);
            CHECK(s.down==waiting && s.gotUp==(frame==220));
            CHECK(g.dropped[Game::a]==2 && g.dropped[Game::b]==0);
        }
    }
    // Release the local pilot only. The stock dispatcher still drops both hands.
    d.release(g);g.hand(Game::a,728,0);g.hand(Game::b,728,0);
    CHECK(g.dropped[Game::a]==3 && g.dropped[Game::b]==0);
    g.dropped[Game::a]=0;g.hand(Game::a,728,0);g.hand(Game::a,728,1);
    CHECK(g.dropped[Game::a]==3);
}
// The destruction marks of the downed motions stay out while the AC is held.
void mark(){
    Game g;g.character(Game::a,8900,{});g.character(Game::b,8900,{});
    const auto stock=g.peek<uint64_t>(Game::a+0xE0000);
    OwnDown d;PartnerDown p;downed::Bursts bursts;double t=0;
    const auto run=[&](uint64_t sortie,double seconds){for(const auto end=t+seconds;t<end;){t+=1/60.;(void)d.step(g,Game::a,{sortie,0,body,t});(void)p.step(g,Game::b,{4000,g.ap(Game::a)==1},body,t,bursts);g.motion(Game::a);g.motion(Game::b);}};
    run(7,1);CHECK(g.peek<uint64_t>(Game::a+0xE0000)!=stock);
    Game::others=0;g.hand(Game::a,0,46);g.hand(Game::a,1,12);CHECK(Game::others==2);
    g.hit(Game::a,9000);run(7,12);
    CHECK(g.motion(Game::a)==motions.hold && g.motion(Game::b)==motions.hold);
    CHECK(!g.destroyed && g.ap(Game::a)==1 && g.ap(Game::b)==1 && !g.gone(Game::a) && !g.gone(Game::b));
    // Given up: the game's own table is back, and the mark counts again.
    d.release(g);CHECK(g.peek<uint64_t>(Game::a+0xE0000)==stock && !g.bit(Game::a));
    g.motion(Game::a);CHECK(g.destroyed && g.ap(Game::a)==0 && g.gone(Game::a) && !g.gone(Game::b));
    // Something else at that place: nothing is changed, and there is no pose that would destroy the AC.
    Game odd;odd.character(Game::a,8900,{});odd.poke<uint64_t>(Game::a+0xE0000,stock+8);
    OwnDown e;(void)e.step(odd,Game::a,{1,0,body,1});odd.hit(Game::a,9000);
    CHECK(e.step(odd,Game::a,{1,0,body,1.1}).down && odd.peek<uint64_t>(Game::a+0xE0000)==stock+8 && odd.motion(Game::a)==0);
}
// No enemy aims at who lies there or has just got up, on the own PC and on the others. Alone nothing changes.
uint64_t ms{};
uint64_t fakeClock(){return ms;}
void enemies(){
    using coopdown::DeathMark;
    const auto real=DeathMark::clock.load();ms=real()+1000;DeathMark::clock=&fakeClock;
    Game g;g.character(Game::a,8900,{});g.character(Game::b,8900,{});
    OwnDown d;PartnerDown p;downed::Bursts bursts;double t=0;uint64_t asks=0;
    const auto run=[&](uint64_t sortie,uint64_t again,double seconds){
        for(const auto end=t+seconds;t<end;){
            t+=1/60.;ms+=17;
            cooppartner::Intent i;i.request[0]=asks;g.poke<uint64_t>(Game::a+0xB0000+cooppartner::off::Req_Now,asks);
            (void)d.step(g,Game::a,{sortie,again,body,t});
            (void)p.step(g,Game::b,{4000,g.ap(Game::a)==1,coopdown::attacks(i)},body,t,bursts);
            g.motion(Game::a);g.motion(Game::b);
        }
    };
    const auto both=[&](bool want){return g.unseen(Game::a)==want && g.unseen(Game::b)==want;};
    run(0,0,.1);CHECK(both(false));
    run(7,0,.1);CHECK(both(false));
    g.hit(Game::a,9000);run(7,0,.1);CHECK(both(true));
    run(7,0,20);CHECK(both(true) && !g.destroyed);
    run(7,1,6);CHECK(both(true) && g.ap(Game::a)==4450);
    run(7,1,.4);CHECK(both(false) && !g.destroyed);
    // The trigger that is held all the while counts from the moment the controls answer. Moving, a reload and a repair do not.
    uint64_t shutdown=1;
    const auto again=[&](uint64_t held,double after){
        g.hit(Game::a,9000);asks=held;run(7,shutdown,.5);CHECK(both(true));
        ++shutdown;run(7,shutdown,after);
    };
    again(1ull<<20,3);CHECK(both(true));run(7,shutdown,.4);CHECK(both(false));
    for(const uint64_t calm:{1ull<<7|1ull<<8|1ull<<3|1ull<<38,0xFull<<30,1ull<<37}){again(calm,6);CHECK(both(true));run(7,shutdown,.4);CHECK(both(false));}
    for(const int bit:{19,21,22,25,27,63,14,52,29,51}){
        again(0,4);CHECK(both(true));
        asks=1ull<<bit;run(7,shutdown,1/60.);asks=0;run(7,shutdown,1/60.);CHECK(both(false)); // one shot, and it stays so
        run(7,shutdown,1);CHECK(both(false));
    }
    // Shot down again, and given up: the game's own table is back.
    g.hit(Game::a,9000);run(7,shutdown,.1);CHECK(both(true));
    d.release(g);CHECK(!g.unseen(Game::a) && g.unseen(Game::b) && g.peek<uint64_t>(Game::a+0xE0000)==g.base()+DeathMark::kTable);
    // The updates end without a word, whatever the reason: both can be aimed at a quarter of a second later. They go on: hidden again.
    run(7,shutdown,.1);CHECK(both(true));
    ms+=100;CHECK(both(true));ms+=200;CHECK(both(false));
    run(7,shutdown,.1);CHECK(both(true));
    // The end of the sortie, then the next one: the one that lay there does not begin it hidden.
    run(0,0,1/60.);CHECK(!g.unseen(Game::a));
    // What the game sets by itself for an event stays, while nothing is hidden here, too: by a mark, and what was there before.
    const auto bits=Game::a+0xC0000+0x18;
    Game e;e.character(Game::a,8900,{});OwnDown o;
    for(const uint64_t sortie:{0,7}){
        (void)o.step(e,Game::a,{sortie,0,body,1});
        CHECK(!e.unseen(Game::a));e.hand(Game::a,0,DeathMark::kNoTarget);CHECK(e.peek<uint32_t>(bits)==0x800);
        (void)o.step(e,Game::a,{sortie,0,body,1.1});e.hand(Game::a,16,0);CHECK(e.peek<uint32_t>(bits)==0x800);
    }
    o.release(e);CHECK(e.peek<uint32_t>(bits)==0x800);
    // More of them than there are places for: nothing breaks, and the places come back.
    std::vector<uintptr_t> many;Game crowd;std::vector<DeathMark> marks(10);
    for(int n=0;n<10;++n){many.push_back(Game::a+0x1000000ull*n);crowd.character(many.back(),100,{});CHECK(marks[n].hold(crowd,many.back(),true));}
    int hidden=0;for(const auto c:many) hidden+=crowd.unseen(c);
    CHECK(hidden>=6 && hidden<=8);
    ms+=300;for(const auto c:many) CHECK(!crowd.unseen(c));
    CHECK(marks[9].hold(crowd,many[9],true) && crowd.unseen(many[9]));marks[9].release(crowd);CHECK(!crowd.unseen(many[9]));
    DeathMark::clock=real;
}
void partner(){
    Game g;g.character(Game::a,8900,{0,0,0});g.character(Game::b,9500,{3,0,4});
    PartnerDown p;
    downed::Bursts bursts;
    CHECK(p.step(g,Game::b,{7000,false},body,1,bursts) && g.ap(Game::b)==7000 && !bursts.count);
    g.hit(Game::b,8000);CHECK(!g.destroyed); // a shot in this world only
    CHECK(p.step(g,Game::b,{6900,false},body,1.1,bursts) && g.ap(Game::b)==6900);
    CHECK(p.step(g,Game::b,{99999,false},body,1.2,bursts) && g.ap(Game::b)==9500 && p.step(g,Game::b,{-5,false},body,1.3,bursts) && g.ap(Game::b)==1);
    CHECK(p.step(g,Game::b,{1,true},body,1.4,bursts) && bursts.count && g.motion(Game::b)==motions.fall);
    CHECK(p.lies() && p.step(g,Game::b,{4750,false},body,3.9,bursts) && p.lies() && g.ap(Game::b)==4750 && g.motion(Game::b)==motions.fall);
    // Shot down again meanwhile: counted from the next restart, not from the last.
    CHECK(p.step(g,Game::b,{1,true},body,4.5,bursts) && p.step(g,Game::b,{4750,false},body,6.9,bursts) && p.lies() && g.motion(Game::b)==motions.fall);
    CHECK(p.step(g,Game::b,{4750,false},body,9,bursts) && !p.lies() && g.ap(Game::b)==4750 && g.motion(Game::b)==motions.rise);
    CHECK(!p.step(g,0,{1,false},body,10,bursts));
    CHECK(coopdown::between(g,Game::a,Game::b)==5.f && !coopdown::between(g,Game::a,0));
    // Five seconds beside it.
    RebootStandby r;
    RebootStandby::View v;
    for(int64_t t=1;t<=51;++t){v=r.step(t*100'000'000,1,RebootStandby::Ally{42,*coopdown::between(g,Game::a,Game::b)});CHECK(t==51 || !v.ready);}
    CHECK(v.ready && v.rescuer==42);
}
}
int main(){
    ownAc();mark();enemies();partner();keepWeapons();
    std::puts("native down: own AC, partner ok");
}
