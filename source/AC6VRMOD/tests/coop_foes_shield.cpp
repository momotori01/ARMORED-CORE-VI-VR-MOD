// The shield of an enemy in a stand-in for the game: read, lowered by the friends' hits, never raised from broken.
#include "coop_foes_shield.hpp"
#include "coop_foes_game.hpp"
namespace {
using By=cf::SharedDamage::By;
constexpr uint32_t kPart=0x80000;
void give(Game& g,uintptr_t c,float most,float pause,float broken){
    const auto p=c+kPart;
    g.block(p,0x100);
    g.poke<uint64_t>(p,g.base()+cf::rva::ShieldVtable);
    g.poke<uint64_t>(c+0x10000+cf::off::Mod_Shield,p);
    g.poke(p+cf::off::Shield_Most,most);g.poke(p+cf::off::Shield_Now,most);
    g.poke<uint64_t>(p+cf::off::Shield_Uses,p+cf::off::Shield_Row);
    g.poke(p+cf::off::Shield_Pause,pause);g.poke(p+cf::off::Shield_PauseBroken,broken);
}
float now(Game& g,uintptr_t c){return g.peek<float>(c+kPart+cf::off::Shield_Now);}
float wait(Game& g,uintptr_t c){return g.peek<float>(c+kPart+cf::off::Shield_Wait);}
// The part's own update as the game's code has it (0x1408A1040), for an enemy: a raised shield, 60 times a second.
constexpr uint32_t kBack=0x64,kBackBroken=0x68,kStands=0x78,kState=cf::off::Shield_State;
uint8_t state(Game& g,uintptr_t c){return g.peek<uint8_t>(c+kPart+kState);}
void play(Game& g,uintptr_t c,float dt=1/60.f){
    const auto p=c+kPart;
    auto left=g.peek<float>(p+cf::off::Shield_Wait),v=now(g,c);
    if(left>=0) g.poke(p+cf::off::Shield_Wait,left-=dt);
    if(left<=0) v=std::min(v+dt*g.peek<float>(p+(state(g,c)==1?kBackBroken:kBack)),g.peek<float>(p+cf::off::Shield_Most));
    const uint8_t is=state(g,c),next=uint8_t(is==1?(v<g.peek<float>(p+kStands)?1:2):v<=0?1:2);
    if(next==1 && is!=1) g.poke(p+cf::off::Shield_Wait,g.peek<float>(p+cf::off::Shield_PauseBroken));
    g.poke(p+cf::off::Shield_Now,v);g.poke(p+kState,next);
}
void values(){
    Game g;
    const auto worm=g.spawn(62500000,62500000,6250,100000,{0,0,50}),plain=g.spawn(30201212,30200203,3020,470,{0,0,60});
    g.update();
    CHECK(!cf::shieldOf(g,plain));                                             // most have none: no part, or one without a value
    give(g,plain,0,0,0);
    CHECK(!cf::shieldOf(g,plain));
    give(g,worm,7000,2,5);
    const auto s=cf::shieldOf(g,worm);
    CHECK(s && s->now==7000 && s->most==7000 && cf::shieldUnits(s->now)==70000 && cf::shieldUnits(.01f)==1 && cf::shieldUnits(-.0001f)==0);
    const auto f=*cf::read(g,worm);
    CHECK(cf::changeShield(g,f,-10000) && now(g,worm)==6000 && wait(g,worm)==2);
    g.poke(worm+kPart+cf::off::Shield_Wait,3.f);
    CHECK(cf::changeShield(g,f,-10) && now(g,worm)==5999 && wait(g,worm)==3);   // a longer wait stays
    CHECK(cf::changeShield(g,f,20000) && now(g,worm)==7000 && wait(g,worm)==3); // given back, never more than all
    CHECK(cf::changeShield(g,f,-90000) && now(g,worm)==0 && wait(g,worm)==5);   // broken: the game does the rest
    CHECK(cf::changeShield(g,f,500) && now(g,worm)==0);
    // Broken, and on its way back: not to be touched.
    g.poke(worm+kPart+cf::off::Shield_Now,900.f);g.poke<uint8_t>(worm+kPart+kState,1);
    const auto quiet=g.writes;
    CHECK(cf::shieldOf(g,worm)->broken && cf::changeShield(g,f,-500) && cf::changeShield(g,f,500) && now(g,worm)==900 && g.writes==quiet);
    // Raised, as a boss always has it: a shield like any other. A state the game does not have is none.
    for(const uint8_t raised:{uint8_t(2),uint8_t(3)}){g.poke(worm+kPart+kState,raised);CHECK(!cf::shieldOf(g,worm)->broken);}
    CHECK(cf::changeShield(g,f,-1000) && now(g,worm)==800);
    g.poke<uint8_t>(worm+kPart+kState,4);
    CHECK(!cf::shieldOf(g,worm));
    // The shield of an AC's weapon drains by itself: every PC has its own.
    give(g,worm,3300,0,25);
    g.poke<uint64_t>(worm+kPart+cf::off::Shield_Uses,worm+kPart+0x20);
    CHECK(!cf::shieldOf(g,worm));
    // Not this enemy any more, another object, nonsense: nothing is written.
    give(g,worm,7000,2,5);
    const auto writes=g.writes;
    auto other=f; ++other.handle;
    CHECK(!cf::changeShield(g,other,-10) && g.writes==writes);
    g.poke<uint64_t>(worm+kPart,0x1438067B8ull);
    CHECK(!cf::shieldOf(g,worm) && !cf::changeShield(g,f,-10) && g.writes==writes);
    give(g,worm,7000,2,5);
    g.poke(worm+kPart+cf::off::Shield_Now,std::nanf(""));
    CHECK(!cf::shieldOf(g,worm) && g.writes==writes);
    g.refuse=worm+kPart+cf::off::Shield_Now;
    g.poke(worm+kPart+cf::off::Shield_Now,7000.f);
    CHECK(!cf::changeShield(g,f,-10));
}
// Two PCs: the worm's shield is broken by both together, on both.
void together(){
    struct Pc{Game g;cf::SharedDamage sums{cf::shared::kShield};uintptr_t worm{};cf::Foe f;} pc[2];
    const cf::Key k{0xFFFFFFFF16A00000ull,62500000,0};
    uint64_t t=1000;
    for(auto& p:pc){
        p.worm=p.g.spawn(62500000,62500000,6250,100000,{0,0,50});p.g.update();give(p.g,p.worm,7000,0,0);p.f=*cf::read(p.g,p.worm);
        p.sums.begin(1,uint32_t(&p-pc)+1,t);
        CHECK(cf::shareShield(p.g,p.f,k,p.sums,By::Own,t));
    }
    const auto shoot=[&](int i,float v){const auto a=pc[i].worm+kPart+cf::off::Shield_Now;pc[i].g.poke(a,std::max(-.0001f,pc[i].g.peek<float>(a)-v));CHECK(cf::shareShield(pc[i].g,pc[i].f,k,pc[i].sums,By::Own,t));};
    const auto tell=[&](int i){t+=600;const auto p=pc[i].sums.packet(t);CHECK(p && pc[1-i].sums.hear(uint64_t(i)+1,*p,t));CHECK(cf::shareShield(pc[1-i].g,pc[1-i].f,k,pc[1-i].sums,By::Own,t));};
    shoot(0,2500);shoot(1,1500);
    tell(0);tell(1);
    CHECK(now(pc[0].g,pc[0].worm)==3000 && now(pc[1].g,pc[1].worm)==3000);
    shoot(0,2000);shoot(1,2000);
    tell(0);tell(1);
    CHECK(now(pc[0].g,pc[0].worm)<=0 && now(pc[1].g,pc[1].worm)<=0);
    // One without a shield costs nothing and is never told.
    const auto plain=pc[0].g.spawn(30201212,30200203,3020,470,{0,0,60});
    cf::SharedDamage none(cf::shared::kShield);none.begin(1,1,t);
    CHECK(cf::shareShield(pc[0].g,*cf::read(pc[0].g,plain),{1,30201212,0},none,By::Own,t) && !none.packet(t+600));
}
// A boss whose shield comes back (2800, ten seconds in all): a friend's hits that are told while it climbs do not hold it
// down, and it stands again when it would without any squad.
void back(){
    struct Pc{Game g;cf::SharedDamage sums{cf::shared::kShield};uintptr_t boss{};cf::Foe f;int stands{};} pc[2];
    Game alone;
    const cf::Key k{0xFFFFFFFF16A00000ull,51200200,0};
    const auto set=[](Game& g){
        const auto c=g.spawn(51200200,51200200,5120,100000,{0,0,50});
        g.update();give(g,c,2800,.5f,3);
        g.poke(c+kPart+kBack,400.f);g.poke(c+kPart+kBackBroken,400.f);g.poke(c+kPart+kStands,2799.f);g.poke<uint8_t>(c+kPart+kState,2);
        return c;
    };
    const auto hit=[](Game& g,uintptr_t c,float v){                                // 0x1408A1A00, 0x1408A1BB0
        const auto part=c+kPart;
        g.poke(part+cf::off::Shield_Now,std::max(-.0001f,now(g,c)-v));
        g.poke(part+cf::off::Shield_Wait,std::max(wait(g,c),g.peek<float>(part+cf::off::Shield_Pause)));
    };
    const auto same=set(alone);
    uint64_t t=1000;
    const auto share=[&](Pc& p){return cf::shareShield(p.g,p.f,k,p.sums,By::Own,t);};
    for(auto& p:pc){p.boss=set(p.g);p.f=*cf::read(p.g,p.boss);p.sums.begin(1,uint32_t(&p-pc)+1,t);CHECK(share(p));}
    // The first one breaks it alone while the second takes 600 off its own; that is told five seconds late.
    hit(alone,same,9000);hit(pc[0].g,pc[0].boss,9000);hit(pc[1].g,pc[1].boss,600);
    CHECK(share(pc[0]) && share(pc[1]) && now(pc[1].g,pc[1].boss)==2200);
    int stands=0,late=0;
    float climbing=0;
    for(int frame=1;frame<60*12;++frame){
        t+=16;
        for(int i=0;i<2;++i) if(const auto packet=pc[i].sums.packet(t);packet && (i==0 || frame>=300)){
            if(i && state(pc[0].g,pc[0].boss)==1){++late;climbing=std::max(climbing,now(pc[0].g,pc[0].boss));}
            CHECK(pc[1-i].sums.hear(uint64_t(i)+1,*packet,t));
        }
        for(auto& p:pc){CHECK(share(p));play(p.g,p.boss);if(!p.stands && frame>2 && state(p.g,p.boss)==2) p.stands=frame;}
        play(alone,same);
        if(!stands && frame>2 && state(alone,same)==2) stands=frame;
    }
    std::printf("a shield of 2800 stands again after %.2f s; for the two of a squad after %.2f and %.2f s\n",stands/60.,pc[0].stands/60.,pc[1].stands/60.);
    CHECK(late>3 && climbing>1000);                                                // it was told while the first one climbed
    CHECK(stands>500 && std::abs(pc[0].stands-stands)<=1 && std::abs(pc[1].stands-stands)<=2);
    CHECK(now(pc[0].g,pc[0].boss)==2800 && now(pc[1].g,pc[1].boss)==2800);
    // It stands, and is shared again.
    hit(pc[0].g,pc[0].boss,800);
    CHECK(share(pc[0]));
    t+=600;
    const auto packet=pc[0].sums.packet(t);
    CHECK(packet && pc[1].sums.hear(1,*packet,t) && share(pc[1]) && std::fabs(now(pc[1].g,pc[1].boss)-2000)<=1);
}
}
int main(){values();together();back();std::printf("foes shield: read, lowered, broken together, back together ok\n");}
