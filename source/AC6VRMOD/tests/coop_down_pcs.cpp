// Shot down and helped, between whole PCs: the real squad on the stand-in for Steam (coop_squad_steam.cpp), the real ACs
// on the fake game (coop_partner_game.hpp), joined as addon.cpp joins them, and on every PC the own shutdown
// (coop_air.hpp). The distance to the friend, who is down and who has left come over the line, as between two PCs.
// Nothing real is sent, and there is no voice.
#include "coop_squad_steam.hpp"
#include "coop_squadron.hpp"
#include "coop_air.hpp"
#include "coop_partner_game.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#undef CHECK
#define main steam_main
namespace steamside {
#include "coop_squad_steam.cpp"
}
#undef main
#undef CHECK
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"down pcs line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
using ac6::steamsquad::SteamSquad;
using Id=ac6::steamsquad::Id;
constexpr int32_t kTest=9100,kGarage=9001,kFull=11510;
uint64_t ticks=1000;
uint64_t clockNow(){return ticks;}
bool burst(const ac6::mem::Memory&,ac6::downed::Burst){return true;}
cp::Parts variant(int n){auto p=mine;p.id[Slot::Head]+=n*100;return p;}
const ac6::downed::Body body=ac6::downed::Body::around({100,5,50});

// Goes on, so that one run shows everything that is not right.
unsigned wrong=0;
#define STAGE(x) do{if(!(x)){std::fprintf(stderr,"down pcs line %d: %s\n",__LINE__,#x);++wrong;}}while(0)
// SquadDown::leave() is correction 1 of SWITCHES.md. Without it this test builds, too, and shows what happens then.
template<class Desk> void leaveDesk([[maybe_unused]] Desk& desk){if constexpr(requires{desk.leave();}) desk.leave();}

struct Cabin {                         // what the add-on of one PC has beside the squad
    static constexpr uintptr_t hull=World::me+0x20000,state=World::me+0x60000;
    World w;
    cp::Squadron acs{w,reset,clockNow,burst};
    SteamSquad& squad;
    cp::Flight<SteamSquad> flight{squad,acs};
    ac6::VoiceExchange exchange;
    ac6::CoopAir air{exchange};
    ac6::CoopAir::Cabin c;
    static constexpr int32_t kHome=kGarage;
    int32_t mission=kGarage;uint64_t load=1;unsigned known=0;int number;
    bool film=false;                   // the own pilot has no control: a film, or the world of this PC stands
    Cabin(SteamSquad& s,int n):squad(s),number(n){
        stand(100.f+40.f*float(n));
        w.poke(World::me+0x30000+ac6::mem::off::Phys_Orientation,std::array<float,4>{0,1,0,0});
        w.block(hull,0x400);w.poke<uint64_t>(World::me+0x10000+ac6::mem::off::Mod_Data,hull);
        w.block(state,0x40);w.poke<uint64_t>(World::me+0x50000+0xC8,state);   // where the game says that it is destroyed
        w.poke(World::own+cp::Paint::kAt,colours(n+1).raw);
        squad.paints([this]{return cp::Paint::own(w);});
        acs.onGameThread();
        fresh();
    }
    ~Cabin(){acs.end();}               // or the next scene finds its puppets in the list, and their memory is gone
    void stand(float x){w.poke(World::me+0x30000+ac6::mem::off::Phys_Position,ac6::mem::Vec3{x,5,50});}
    // A load. The new AC stands where the last one was in memory.
    void go(int32_t to){++load;mission=to;fresh();}
    void fresh(){
        w.poke<int32_t>(hull+ac6::revive::off::Data_Hp,7000+number);w.poke<int32_t>(hull+ac6::revive::off::Data_MaxHp,kFull);
        w.poke<uint8_t>(hull+ac6::revive::off::Data_Flags,uint8_t(0));w.poke<uint8_t>(World::me+0x366,uint8_t(0));
    }
    int32_t ap() const {return w.peek<int32_t>(hull+ac6::revive::off::Data_Hp);}
    bool doomed() const {return w.peek<uint8_t>(World::me+0x366)&1;}           // the game destroys it in its next update
    // The AP that the AC of `id` has in this world.
    int32_t shows(Id id) const {const auto at=acs.character(id);CHECK(at);return w.peek<int32_t>(at+0x20000+ac6::revive::off::Data_Hp);}
    void step(uint64_t ms){
        const bool out=mission!=kGarage;
        flight.step(!film,load,mission);
        acs.work();w.update();
        for(;known<w.count;++known){
            const auto made=Game::first+known*0x100000ull;
            w.ac(made,5,cp::rva::AiControllerVt);w.poke<int32_t>(made+0x20000+ac6::revive::off::Data_MaxHp,kFull);
        }
        c=air.step(w,int64_t(ms)*1'000'000,load,out?acs.company():0u,acs.friends(),{});
        if(out) (void)air.desk.update(w,World::me,body,double(ms)*.001);else leaveDesk(air.desk);
        for(const Id id:squad.others()) if(const auto at=acs.character(id)) w.think(at);
    }
};
struct Party {
    steamside::Table t;
    std::vector<std::unique_ptr<Cabin>> pc;
    // Everybody in one lobby, and out in the same mission. `made`: once for every PC, before its first frame.
    explicit Party(unsigned n,void(*made)(World&)=nullptr):t(n){
        for(unsigned i=0;i<n;++i) t[i].ac=ac6::steamsquad::gearOf(variant(int(i)).id);
        t.gather();
        CHECK(t[0].mission(7970));t.run(60);
        for(unsigned i=0;i<n;++i) {pc.push_back(std::make_unique<Cabin>(*t[i].squad,int(i)));if(made) made(pc.back()->w);}
        run(1500);t.allReady();run(4500);
        for(auto& p:pc) CHECK(p->squad.crew()==n);
        for(auto& p:pc) p->go(kTest);
        run(20000);
        for(auto& p:pc) CHECK(p->acs.company()==n-1 && !p->c.active);
    }
    ~Party(){for(auto& p:pc) p->squad.paints({});}
    static Id id(size_t i){return steamside::kFirst+i;}
    void run(uint64_t ms){for(const auto end=t.ms+ms;t.ms<end;){t.frame();ticks=t.ms;for(auto& p:pc) p->step(ticks);}}
};

// The meter goes by the place that the friend's own PC tells. Then the friend wins while the AC lies there, and the next
// flight is alone.
void helped(){
    Party r(2);auto& a=*r.pc[0];auto& b=*r.pc[1];
    a.air.desk.shoot();r.run(600);
    CHECK(a.c.active && a.ap()==1 && b.shows(r.id(0))==1 && !b.c.active && b.ap()==7001);
    r.run(3000);CHECK(a.c.progress==0);                        // 40 m away
    b.stand(109);r.run(2500);CHECK(a.c.progress>.42f && a.c.progress<.55f);
    b.stand(111);r.run(500);CHECK(a.c.progress>.5f && a.c.progress<.65f);     // beside, for one who was nearer
    b.stand(115);r.run(1000);CHECK(a.c.progress>.3f && a.c.progress<.45f);     // away
    b.stand(104);r.run(3750);CHECK(a.c.ready && !a.c.queued && a.ap()==1);
    a.air.press();r.run(600);CHECK(!a.c.active && a.ap()==kFull/2 && b.shows(r.id(0))==kFull/2 && !a.doomed());

    a.air.desk.shoot();r.run(1000);CHECK(a.c.active);
    a.go(kGarage);b.go(kGarage);r.run(8000);STAGE(!a.c.active);
    a.go(kTest);r.run(3000);STAGE(!a.doomed() && a.ap()==7000 && !a.c.active);
}
// Shot at all the time while the friend stands beside it: the AP, the strain, the place and the meter are as without a shot, on
// both PCs. A hit goes the way of coopfoes::detail::hitTaken.
void underFire(){
    Party r(2);auto& a=*r.pc[0];auto& b=*r.pc[1];
    constexpr uintptr_t part=World::me+0x80000,stands=World::me+0x30000+ac6::mem::off::Phys_Position;
    a.w.block(part,0x200);a.w.poke<uint64_t>(part+8,uint64_t(World::me));a.w.poke<uint64_t>(World::me+0x10000+ac6::coopfoes::off::Mod_Strain,uint64_t(part));
    const auto strain=[&]{return a.w.peek<int32_t>(part+cp::off::Gauge_Strain);};
    const auto strike=[&]{                                     // false: it came to nothing
        if(a.air.desk.spares(a.w,part)) return false;
        a.w.poke<int32_t>(Cabin::hull+ac6::revive::off::Data_Hp,std::max(a.ap()-500,1));a.w.poke<int32_t>(part+cp::off::Gauge_Strain,strain()+50);
        auto at=a.w.peek<ac6::mem::Vec3>(stands);at.x-=1;a.w.poke(stands,at);return true;
    };
    r.run(100);CHECK(strike() && a.ap()==6500 && strain()==50);
    a.air.desk.shoot();r.run(600);CHECK(a.c.active && a.ap()==1);
    b.stand(104);const auto lies=a.w.peek<ac6::mem::Vec3>(stands).x;float last=0;unsigned nothing=0;
    for(int n=0;n<115;++n){
        for(int k=0;k<4;++k) nothing+=!strike();
        r.run(100);
        CHECK(a.c.active && a.ap()==1 && strain()==50 && a.w.peek<ac6::mem::Vec3>(stands).x==lies && a.c.progress>=last && b.shows(r.id(0))==1);
        last=a.c.progress;
    }
    CHECK(nothing==460 && a.c.ready && !a.doomed());
    a.air.press();r.run(600);CHECK(!a.c.active && a.ap()==kFull/2 && !strike());   // its cabin is dark still
    r.run(3000);CHECK(strike() && a.ap()==kFull/2-500 && strain()==100);
}
// Both down: the end on both PCs after five seconds, and the retry of both is protected again.
void both(){
    Party r(2);auto& a=*r.pc[0];auto& b=*r.pc[1];
    a.air.desk.shoot();b.air.desk.shoot();r.run(3500);CHECK(a.c.active && b.c.active && !a.doomed() && !b.doomed());
    r.run(3000);CHECK(!a.c.active && !b.c.active && a.doomed() && b.doomed() && !a.ap() && !b.ap());
    a.go(kTest);b.go(kTest);r.run(20000);CHECK(a.acs.company()==1 && b.acs.company()==1);
    a.air.desk.shoot();r.run(600);STAGE(a.c.active && a.ap()==1 && !a.doomed() && b.shows(r.id(0))==1);
}
// The friend leaves the lobby: in the middle of the meter that is the game's own end, at 100 % the AC waits for its starter.
void leaves(bool full){
    Party r(2);auto& a=*r.pc[0];auto& b=*r.pc[1];
    a.air.desk.shoot();b.stand(104);r.run(full?6000:2500);CHECK(a.c.active && a.c.ready==full && a.c.progress>.4f);
    b.go(kGarage);r.run(200);CHECK(r.t[1].press(ac6::coopnative::Row::Leave));r.run(4000);
    CHECK(!a.acs.company());
    if(!full){CHECK(!a.c.active && a.doomed() && !a.ap());return;}
    CHECK(a.c.active && a.c.ready && a.ap()==1 && !a.doomed());
    r.run(180000);CHECK(a.c.active && a.c.ready && !a.c.queued && a.ap()==1 && !a.doomed());    // nothing starts it but its pilot
    a.air.press();r.run(300);CHECK(!a.c.active && a.ap()==kFull/2 && !a.doomed());
}
// Three: who is down helps nobody, and nobody has lost as long as one is up. That one helps both at once.
void three(){
    Party r(3);auto& a=*r.pc[0];auto& b=*r.pc[1];auto& last=*r.pc[2];
    b.stand(103);r.run(500);a.air.desk.shoot();b.air.desk.shoot();r.run(8000);
    CHECK(a.c.active && b.c.active && a.c.progress<.05f && b.c.progress<.05f && !a.doomed() && !b.doomed());
    last.stand(105);r.run(5800);CHECK(a.c.ready && b.c.ready);
    a.air.press();r.run(600);CHECK(!a.c.active && a.ap()==kFull/2 && b.c.active && b.c.ready && last.shows(r.id(0))==kFull/2 && last.shows(r.id(1))==1);
}
// One is at 100 % and never touches the starter. The others are shot down: that is the end for them after five seconds, as if he were
// not there, and again after their retry. He lies there all the time, in his own world and in theirs, neither up nor destroyed; and he
// goes home with them, and out again as everybody.
void sits(){
    Party r(3);auto& a=*r.pc[0];auto& b=*r.pc[1];auto& last=*r.pc[2];
    a.air.desk.shoot();b.stand(104);r.run(11000);CHECK(a.c.ready);
    const auto lies=[&]{return a.c.active && a.c.ready && !a.c.queued && a.ap()==1 && !a.doomed();};
    r.run(90000);CHECK(lies());
    for(int again=0;again<2;++again){
        b.air.desk.shoot();last.air.desk.shoot();r.run(3500);CHECK(b.c.active && last.c.active && !b.doomed() && !last.doomed());
        r.run(3000);CHECK(b.doomed() && last.doomed() && !b.c.active && !last.c.active && lies());
        b.go(kTest);last.go(kTest);r.run(20000);
        CHECK(lies() && b.acs.company()==2 && last.acs.company()==2 && !b.c.active && !last.c.active && b.shows(r.id(0))==1 && last.shows(r.id(0))==1);
        r.run(70000);CHECK(lies());
    }
    for(auto& p:r.pc) p->go(kGarage);
    r.run(8000);CHECK(!a.c.active && !a.doomed());
    for(auto& p:r.pc) p->go(kTest);
    r.run(20000);CHECK(!a.c.active && !a.doomed() && a.ap()==7000);
}
}  // namespace

int main(){
    helped();sits();underFire();both();leaves(false);leaves(true);three();
    if(wrong){std::fprintf(stderr,"down pcs: %u things lost or left over\n",wrong);return 1;}
    std::puts("down pcs: the way to a friend, both down, who leaves, two helped by one, one who does not start, the next sortie ok");
}
