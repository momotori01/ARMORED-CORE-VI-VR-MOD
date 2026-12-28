// coop_foes_native.hpp on a fake game: the creator's states and the way the
// game makes AP and stagger values are played as seen in the live runs.
#include "coop_foes_native.hpp"
#include "coop_pinned.hpp"
#include "coop_foes_trial.hpp"
#include "coop_foes_game.hpp"

namespace {
const cf::Kind drone{3020,30201212,30200203};
// The mission's and what the creator has made.
std::vector<cf::Foe> everyone(const Game& g){
    auto all=cf::enemies(g);
    for(const auto c:cf::charactersOf(g,cf::creatorSet(g))) if(const auto f=cf::read(g,c);f && f->ap>0) all.push_back(*f);
    return all;
}

void readsEnemies(){
    Game g;
    const auto c=g.spawn(drone.npc,drone.think,drone.model,470,{1,2,3});
    const auto dummy=g.spawn(1,1,cf::kDummyModel,1,{});
    const auto ac=g.spawn(11401000,11401040,0,10000,{4,5,6},11400000),own=g.spawn(0,0,0,8900,{},0);
    const auto made=g.spawn(drone.npc,drone.think,drone.model,470,{},-1,true);
    g.poke<uint64_t>(own+cf::off::Ac_Ai,0); // an AC that a pilot drives
    CHECK(cf::enemies(g).empty()); // not updated yet: no AP
    g.update();g.update();
    auto all=cf::enemies(g);
    CHECK(all.size()==2 && all[0].chr==c && all[0].kind==drone && all[0].ap==470 && all[0].apMax==470 && all[0].side==5 && all[0].position.y==2);
    CHECK(all[0].team==cf::Team::Enemy1 && all[0].active && cf::setOf(all[0].handle)==Game::mapSet);
    CHECK(all[1].chr==ac && all[1].kind==(cf::Kind{0,11401000,11401040,11400000}) && all[1].ap==10000 && all[1].active);
    CHECK(cf::read(g,dummy) && !cf::read(g,own) && !cf::read(g,0) && !cf::read(g,c+8));
    CHECK(cf::setOf(cf::read(g,made)->handle)==cf::kCreatorSet && cf::charactersOf(g,cf::creatorSet(g))==std::vector<uintptr_t>{made});
    // The script has it still in reserve, has hidden it, or its model is not there yet.
    const auto state=g.peek<uint64_t>(c+cf::off::Chr_Place)+8;
    const auto active=[&]{const auto f=cf::read(g,c);CHECK(f);return f->active;};
    g.poke<uint32_t>(state,0x30404);CHECK(!active() && cf::enemies(g).size()==2);
    g.poke<uint32_t>(state,0);CHECK(!active());
    g.poke<uint32_t>(state,0x20404);CHECK(!active());
    g.poke<uint8_t>(c+0x60000+cf::off::Model_Loaded,1);CHECK(active());
    g.poke<uint32_t>(c+0x60000+cf::off::Model_Flags,0x800);CHECK(!active());
    // Whichever map it is: the numbers seen in the game, the first one there can be, and the sets that are no maps.
    const auto mapAt=[&](uint32_t n){g.poke<uint64_t>(g.sets+Game::mapSet*8ull,0);g.poke<uint64_t>(g.sets+n*8ull,g.map);const auto seen=cf::enemies(g).size();g.poke<uint64_t>(g.sets+n*8ull,0);g.poke<uint64_t>(g.sets+Game::mapSet*8ull,g.map);return seen;};
    for(const uint32_t n:{0x3D,0x40,0x41,0x51,0x54,0x59,0x5A,0x6A,0x6E,0x71,0x73}) CHECK(mapAt(n)==2);
    for(const uint32_t n:{0x38,0x39,0x3A,0x3C}) CHECK(mapAt(n)==0);
    CHECK(cf::enemies(g).size()==2);
    g.poke<int32_t>(c+0x20000+cf::off::Data_Ap,0); // shot down
    CHECK(cf::enemies(g).size()==1);
    // A set that cannot be right, and a world without them.
    g.poke<int32_t>(Game::map+cf::off::Set_Capacity,-1);
    CHECK(cf::enemies(g).empty());
    g.poke<int32_t>(Game::map+cf::off::Set_Capacity,128);g.poke<uint64_t>(g.wcm+cf::off::WCM_Sets,0);
    CHECK(cf::enemies(g).empty());
}
// Every number that a handle can have for its map, one by one. The missions are 0x3D (2010) to 0x71 (7990), the AC TEST is
// 0x73. Only the five from 0x38 on are no maps.
void everyMap(){
    Game g;
    const auto c=g.spawn(drone.npc,drone.think,drone.model,470,{1,2,3});
    g.update();g.update();
    g.poke<uint64_t>(g.sets+Game::mapSet*8ull,0);
    CHECK(cf::enemies(g).empty());
    for(uint32_t n=0;n<=0xFF;++n){
        const bool map=n<0x38 || n>0x3C;
        const auto was=g.peek<uint64_t>(g.sets+n*8ull);
        g.poke<uint64_t>(g.sets+n*8ull,g.map);
        const auto all=cf::enemies(g);
        if(all.size()!=(map?1u:0u)) std::fprintf(stderr,"the set %02X\n",n);
        CHECK(all.size()==(map?1u:0u) && (!map || all[0].chr==c));
        g.poke<uint64_t>(g.sets+n*8ull,was);
    }
}
void durability(){
    Game g;
    const auto c=g.spawn(drone.npc,drone.think,drone.model,470,{}),other=g.spawn(drone.npc,drone.think,drone.model,470,{});
    g.update();g.update();
    auto f=*cf::read(g,c);
    CHECK(cf::setBaseAp(g,f,611));
    CHECK(!cf::setBaseAp(g,f,611)); // the value is not the one that was read: never twice
    g.update();
    CHECK(cf::read(g,c)->ap==611 && cf::read(g,c)->apMax==611 && cf::read(g,other)->ap==470);
    f=*cf::read(g,c);
    g.poke<uint64_t>(c+cf::off::Chr_Handle,5); // another character took the place
    CHECK(!cf::setBaseAp(g,f,700));

    cf::StaggerRows rows;
    f=*cf::read(g,other);
    CHECK(cf::StaggerRows::limit(g,other)==374);
    CHECK(rows.raise(g,f,1.3f));
    g.update();
    CHECK(cf::StaggerRows::limit(g,other)==374+112 && cf::StaggerRows::limit(g,c)==374); // only this one
    CHECK(g.peek<int32_t>(g.row+cf::off::Npc_StaggerBonus)==10);                          // the shared row is as before
    CHECK(!rows.raise(g,f,1.3f));                                                         // never twice
    CHECK(!rows.raise(g,*cf::read(g,c),.5f) && !rows.raise(g,*cf::read(g,c),NAN));
    // An AC: the stability of its frame goes through a curve and is added.
    const auto ac=g.spawn(11401000,11401040,0,10000,{},11400000),gear=ac+0x80000;
    g.update();g.update();
    CHECK(!cf::StaggerRows::limit(g,ac) && !rows.raise(g,*cf::read(g,ac),1.3f)); // nothing to read yet
    const auto frame=g.params(cf::kFrameParam,{5006600,15180000,25010000,30010000,30019900});
    for(int i=0;i<5;++i){g.poke<int32_t>(frame+i*0x400+cf::off::Frame_Stability,300+i*50);g.poke<int32_t>(frame+i*0x400+cf::off::Frame_Instead,i==3?30019900:-1);}
    g.poke<int32_t>(g.params(cf::kCommonParam,{0})+cf::off::Common_Stability,10);
    g.poke(g.params(cf::kCurveParam,{100,300})+0x400,std::array<float,15>{0,1000,2000,3000,4000, 0,900,1600,2000,2200, 1,2,-2,1,1});
    g.block(gear,0x200);g.poke<uint64_t>(ac+cf::off::Ac_Gear,gear);
    g.poke(gear+cf::off::Gear_Frame,std::array<int32_t,4>{5006600,15180000,30010000,25010001}); // 300+350+500 (another row stands for it)+400+10
    CHECK(cf::frameLimit(g,ac)==1119 && cf::StaggerRows::limit(g,ac)==364+10+1119);
    CHECK(rows.raise(g,*cf::read(g,ac),1.3f) && cf::setBaseAp(g,*cf::read(g,ac),13000));
    g.update();
    CHECK(cf::StaggerRows::limit(g,ac)==1493+448 && cf::read(g,ac)->ap==13000 && !rows.raise(g,*cf::read(g,ac),1.3f));
    {   // One of the creator's says no NpcParam. It is read as what it was made as, a friend's own body, too; the own AC never is.
        const auto made=g.spawn(12001000,12001100,0,10000,{},12000000,true),same=g.spawn(10201000,10201000,0,10000,{},10200000,true),own=g.spawn(0,0,0,9000,{},1),odd=g.spawn(0,10201000,0,9000,{},10200000);
        CHECK(cf::kindOf(g,made)==cf::Kind(0,12001000,12001100,12000000) && cf::kindOf(g,same)==cf::Kind(0,10201000,10201000,10200000) && cf::read(g,same) && !cf::kindOf(g,own));
        CHECK(!cf::kindOf(g,odd));                             // one that the mission has placed says it itself
    }
    g.poke<int32_t>(frame+cf::off::Frame_Stability,1240);CHECK(cf::frameLimit(g,ac)==1900); // a curve that bends the other way
    g.poke<int32_t>(frame+cf::off::Frame_Stability,9000);CHECK(cf::frameLimit(g,ac)==2200);
    g.poke<int32_t>(g.file+0x40+24,1); // the row id is not there
    CHECK(cf::StaggerRows::limit(g,c)==0 && !rows.raise(g,*cf::read(g,c),1.3f));
}
void creates(){
    using S=cf::Creator::State;
    Game g;
    cf::Creator c;
    const auto before=g.fields();
    CHECK(c.request(g,drone,{10,20,30},0) && c.state()==S::Busy && !c.request(g,drone,{},0));
    uintptr_t chr=0;
    unsigned n=0;
    for(;!chr && n<20;++n){g.update();chr=c.poll(g,n*16);}
    CHECK(chr && c.state()==S::Free && cf::read(g,chr)->kind==drone && cf::read(g,chr)->position.z==30);
    CHECK(g.fields()==before && !c.poll(g,500));
    // The one before stays.
    CHECK(c.request(g,drone,{},1000));
    for(chr=0,n=0;!chr && n<20;++n){g.update();chr=c.poll(g,1000);}
    CHECK(chr && g.count==2 && g.peek<uint64_t>(g.made)==chr && g.peek<uint64_t>(g.wcm+cf::off::WCM_MadeEnd)==g.made+8);
}
void removes(){
    using S=cf::Creator::State;
    Game g;
    const auto placed=g.spawn(drone.npc,drone.think,drone.model,470,{});
    cf::Creator c,other;
    uintptr_t made[2]{};
    for(auto& chr:made){CHECK(c.request(g,drone,{},0));for(int n=0;!chr && n<20;++n){g.update();chr=c.poll(g,n);}CHECK(chr);}
    const auto before=g.fields();
    CHECK(!c.remove(g,0,0) && !c.remove(g,made[0]+8,0) && c.state()==S::Free);
    // The first one, though the game's own list holds only the second.
    CHECK(c.remove(g,made[0],100) && c.state()==S::Removing && !c.remove(g,made[1],100) && !c.request(g,drone,{},100));
    for(int n=0;c.state()==S::Removing && n<20;++n){CHECK(!other.request(g,drone,{},100+n));g.update();CHECK(!c.poll(g,100+n));}
    CHECK(c.state()==S::Free && g.removed==std::vector<uintptr_t>{made[0]} && g.fields()==before && everyone(g).size()==2);
    CHECK(cf::read(g,placed) && cf::read(g,made[1]) && !c.remove(g,made[0],200));
    // And the next one can be made, or removed by somebody else.
    CHECK(other.request(g,drone,{},200) && !c.request(g,drone,{},200) && !c.remove(g,made[1],200));
    uintptr_t third=0;
    for(int n=0;!third && n<20;++n){g.update();(void)c.poll(g,200+n);third=other.poll(g,200+n);}
    CHECK(third && c.remove(g,made[1],300));
    for(int n=0;c.state()==S::Removing && n<20;++n){g.update();(void)c.poll(g,300+n);}
    CHECK(c.state()==S::Free && g.removed.size()==2 && everyone(g).size()==2);
    // The game does not answer: never again, and nobody else either while it still has the fields.
    g.stuck=true;
    CHECK(c.remove(g,third,1000));
    for(uint64_t t=1000;t<=1000+cf::kTimeoutMs;t+=100){g.update();(void)c.poll(g,t);}
    CHECK(!c.poll(g,1001+cf::kTimeoutMs) && c.state()==S::Failed && !other.request(g,drone,{},99999));
    // The object that asked is gone with the map: the way is free.
    Game next;
    c={};
    CHECK(other.request(next,drone,{},0));
}
// Two users of the one creator, as with more enemies and a second AC: each gets what it has asked for, also when the
// one that comes first in an update is the other one.
void turns(){
    Game g;
    cf::Creator foes,acs;
    const cf::Kind second{3021,30201213,30200204};
    CHECK(foes.request(g,drone,{},0));
    uintptr_t a=0,b=0;bool asked=false;
    for(int n=0;(!a || !b) && n<60;++n){
        g.update();
        if(!asked) asked=acs.request(g,second,{},n);
        else if(!b) b=acs.poll(g,n);
        if(!a) a=foes.poll(g,n);
    }
    CHECK(a && b && a!=b && cf::read(g,a)->kind==drone && cf::read(g,b)->kind==second);
    // Another game in the same program has its own creator.
    {
        Game h;cf::Creator here,there,late;
        CHECK(here.request(g,drone,{},0) && !late.open(g) && !late.request(g,drone,{},0) && late.open(h) && there.request(h,drone,{},0) && !late.open(h));
    }
    // This PC stands still for 40 s in the middle of it: the character comes all the same.
    {
        Game h;cf::Creator c;uintptr_t made=0;h.slow=true;
        CHECK(c.request(h,drone,{},1000));
        for(uint64_t t=1016;t<3000;t+=16){h.update();CHECK(!c.poll(h,t));}
        h.slow=false;
        for(uint64_t t=43000;!made && t<44000;t+=16){made=c.poll(h,t);h.update();}
        CHECK(made && c.state()==cf::Creator::State::Free);
    }
}
void refuses(){
    using S=cf::Creator::State;
    Game g;
    cf::Creator c;
    const auto before=g.fields();
    auto no=[&](cf::Kind k,mem::Vec3 p={}){return !c.request(g,k,p,0) && c.state()==S::Free && !g.writes;};
    CHECK(no({-1,1,1}) && no({10000,1,1}) && no({3020,0,1}) && no({0,1,1}) && no({3020,1,1,5}) && no(drone,{NAN,0,0}));
    g.poke<int32_t>(g.creator+cf::off::Cr_State,1);
    CHECK(no(drone));
    g.poke<int32_t>(g.creator+cf::off::Cr_State,0);g.poke<uint64_t>(g.creator,5);
    CHECK(no(drone));
    g.poke<uint64_t>(g.creator,g.base()+cf::rva::CreatorVtable);
    g.refuse=g.creator+cf::off::Cr_Timer; // half written: all back, also the list
    CHECK(!c.request(g,drone,{},0) && g.fields()==before && g.peek<uint64_t>(g.wcm+cf::off::WCM_MadeEnd)==g.made);
}
void failsOnce(){
    using S=cf::Creator::State;
    for(int kind=0;kind<3;++kind){
        Game g;
        cf::Creator c;
        const auto before=g.fields();
        (kind==0?g.stuck:kind==1?g.missing:g.slow)=true;
        CHECK(c.request(g,drone,{},0));
        for(uint64_t t=0;t<=cf::kTimeoutMs;t+=100){g.update();CHECK(!c.poll(g,t) && c.state()==S::Busy);}
        CHECK(!c.poll(g,cf::kTimeoutMs+1) && c.state()==S::Failed);
        // Loading goes on: its fields stay until it is over.
        if(kind==2){CHECK(g.fields()!=before);g.slow=false;}
        for(int i=0;i<5;++i){g.update();CHECK(!c.poll(g,99999));}
        if(kind==1){ // idle again
            g.poke<uint8_t>(g.creator+cf::off::Cr_Idle,1);
            CHECK(!c.poll(g,99999));
        }
        if(kind) CHECK(g.fields()==before || kind==1);
        CHECK(c.state()==S::Failed && !c.request(g,drone,{},99999));
    }
    // The world is left while the game is still working.
    Game g;
    cf::Creator c;
    CHECK(c.request(g,drone,{},0));
    g.poke<uint64_t>(g.base()+mem::rva::WorldChrMan,0);
    const auto w=g.writes;
    CHECK(!c.poll(g,1) && c.state()==S::Failed && !c.poll(g,2) && g.writes==w);
}
void reinforces(){
    Game g;
    const auto a=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0});
    g.spawn(drone.npc,drone.think,drone.model,470,{100,0,0});
    g.update();g.update();
    cf::Reinforcements r;
    const auto wave=cf::enemies(g);
    CHECK(wave.size()==2 && r.done());
    CHECK(r.plan(g,wave,{3,1.3f,1.3f})==2 && !r.done());
    CHECK(r.plan(g,wave,{3,1.3f,1.3f})==0); // the same wave again: nothing
    for(unsigned n=0;n<200 && !r.done();++n){r.tick(g,n*16);g.update();}
    CHECK(r.done() && !r.failed() && r.replicas().size()==4 && g.count==6);
    g.update();
    const auto all=everyone(g);
    CHECK(all.size()==6 && cf::enemies(g).size()==2 && r.extra(g)==4);
    for(const auto& f:all) CHECK(f.ap==611 && f.apMax==611 && cf::StaggerRows::limit(g,f.chr)==486);
    for(size_t i=0;i<all.size();++i) for(size_t j=0;j<i;++j){
        const auto dx=all[i].position.x-all[j].position.x,dz=all[i].position.z-all[j].position.z;
        CHECK(dx*dx+dz*dz>9); // not inside each other
    }
    CHECK(r.replicas()[0].original==cf::read(g,a)->handle && r.replicas()[1].original==r.replicas()[0].original);
    CHECK(r.plan(g,all,{3,1.3f,1.3f})==0); // copies are never doubled
    CHECK(r.plan(g,{},{0,1,1})==0 && r.plan(g,all,{2,.5f,1})==0);
    g.poke<int32_t>(all[5].chr+0x20000+cf::off::Data_Ap,0);
    CHECK(r.extra(g)==3 && r.replicas().size()==4); // one of the copies is shot down

    Game broken;
    broken.spawn(drone.npc,drone.think,drone.model,470,{});
    broken.update();broken.update();broken.stuck=true;
    cf::Reinforcements f;
    CHECK(f.plan(broken,cf::enemies(broken),{2,1,1})==1);
    for(uint64_t t=0;t<20000;t+=100){f.tick(broken,t);broken.update();}
    CHECK(f.failed() && f.replicas().empty() && broken.count==1);
}
void player(Game& g,mem::Vec3 at={});
// Somebody clears a wreck away. Its place, and with it its handle, is free for the next that the creator makes.
void clear(Game& g,uintptr_t c){
    g.poke<uint64_t>(uintptr_t(g.peek<uint64_t>(c+cf::off::Chr_Place)),0);
    for(const auto off:{0ull,0x10000ull,0x20000ull,0x30000ull,0x40000ull,0x50000ull,0x60000ull,0x70000ull}) g.blocks.erase(c+off);
    g.removed.push_back(c);
}
// The AC of a friend, made in the first place of the creator's set; at the address of `c` or at a new one.
uintptr_t friendAt(Game& g,uintptr_t c){
    const auto count=g.count,makes=g.makes;
    if(c) g.count=unsigned((c-Game::first)/0x100000);
    g.makes=0;
    const auto ac=g.spawn(10801000,10801000,0,8000,{5,0,5},10800000,true);
    if(c){g.count=count;std::erase(g.removed,c);g.age[c]=0;}
    g.makes=makes;
    g.poke<int32_t>(ac+cf::off::Chr_Side,0);g.poke(ac+cf::off::Chr_Team,cf::Team::Host);
    g.update();g.update();
    return ac;
}
void gone(){
    for(const bool shot:{false,true}) for(const bool address:{false,true}){
        Game g;
        const auto a=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0});
        g.update();g.update();
        cf::Reinforcements r;
        uint64_t t=0;
        const auto run=[&](int n){for(;n>0;--n,t+=16){r.tick(g,t);g.update();}};
        CHECK(r.plan(g,cf::enemies(g),{2,1.3f,1.f})==1);
        run(40);
        CHECK(r.done() && r.replicas().size()==1);
        const auto copy=r.replicas()[0];
        const auto original=cf::read(g,a)->handle;
        if(shot){g.poke<int32_t>(copy.chr+0x20000+cf::off::Data_Ap,0);run(5);clear(g,copy.chr);}
        else r.dismiss(original);
        run(40);
        CHECK(g.removed==std::vector<uintptr_t>{copy.chr} && r.replicas()[0].handle==mem::kNoHandle && !r.replicas()[0].chr);
        const auto ac=friendAt(g,address?copy.chr:0);
        CHECK(cf::read(g,ac) && cf::read(g,ac)->handle==copy.handle && (ac==copy.chr)==address);
        run(5);
        CHECK(!r.stands(g,original) && !r.extra(g));
        g.poke(a+cf::off::Chr_Team,cf::Team::ThirdPower);
        r.sides(g,cf::enemies(g));
        CHECK(g.peek<cf::Team>(ac+cf::off::Chr_Team)==cf::Team::Host);
        r.dismiss(original);run(40);
        CHECK(cf::read(g,ac) && cf::read(g,ac)->ap==8000);
        // Its original comes back, and so does a copy of it.
        r.again(g,*cf::read(g,a),{2,1.3f,1.f});run(40);
        CHECK(r.stands(g,original) && r.extra(g)==1 && r.replicas().back().handle!=copy.handle && cf::read(g,ac)->ap==8000);
    }
    // Made a moment ago. Its place is not in the game's list yet: it is not gone. It goes before it has its AP: the AC that gets its
    // place is not made stronger for it.
    for(const bool goes:{false,true}){
        Game g;
        const auto a=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0});
        g.update();g.update();
        cf::Reinforcements r;
        uint64_t t=0;
        const auto run=[&](int n){for(;n>0;--n,t+=16){r.tick(g,t);g.update();}};
        r.plan(g,cf::enemies(g),{2,1.3f,1.f});
        for(int n=0;n<60 && r.replicas().empty();++n) run(1);
        const auto copy=r.replicas().at(0);
        const auto cell=uintptr_t(g.peek<uint64_t>(copy.chr+cf::off::Chr_Place));
        if(goes){
            g.poke<int32_t>(copy.chr+0x20000+cf::off::Data_ApBase,0);
            run(3);
            clear(g,copy.chr);
            run(1);
            const auto ac=friendAt(g,copy.chr);
            run(5);
            CHECK(cf::read(g,ac)->ap==8000 && cf::read(g,ac)->apMax==8000 && !r.extra(g));
        }else{
            g.poke<uint64_t>(cell,0);run(3);
            g.poke<uint64_t>(cell,copy.chr);run(10);
            CHECK(r.stands(g,cf::read(g,a)->handle) && r.extra(g)==1 && cf::read(g,copy.chr)->apMax==611);
        }
    }
    // One that is to go is shot down first, and the copy of another enemy gets its place: that one stays.
    Game g;
    const auto a=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0}),b=g.spawn(drone.npc,drone.think,drone.model,470,{90,0,0});
    g.update();g.update();
    cf::Reinforcements r;
    uint64_t t=0;
    const auto run=[&](int n){for(;n>0;--n,t+=16){r.tick(g,t);g.update();}};
    const auto one=*cf::read(g,a),two=*cf::read(g,b);
    r.plan(g,std::span(&one,1),{2,1,1});run(40);
    const auto copy=r.replicas().at(0);
    r.plan(g,std::span(&two,1),{2,1,1});run(1);
    CHECK(r.replicas().size()==1 && g.count==3 && !r.done());
    r.dismiss(one.handle);
    clear(g,copy.chr);g.removed.clear();g.count=2;g.makes=0;g.age[copy.chr]=0;
    run(60);
    CHECK(r.replicas().size()==2 && r.replicas()[1].chr==copy.chr && r.replicas()[1].handle==copy.handle && r.replicas()[1].original==two.handle);
    CHECK(g.removed.empty() && r.stands(g,two.handle) && !r.stands(g,one.handle) && r.done());
}
// The creator's set has 76 places, and one that is shot down keeps its own until it is taken off the map. The game gives a new one
// the first free place; when there is none, it must not be asked.
struct Places {
    Game& g;int room;unsigned least=999;
    Places(Game& game,int n):g(game),room(n){g.poke<int32_t>(Game::wcm+cf::off::WCM_CreatorSet+cf::off::Set_Capacity,n);}
    void update(){
        unsigned free=0;int first=-1;
        for(int i=0;i<room;++i) if(!g.peek<uint64_t>(Game::list+i*16ull)){++free;if(first<0) first=i;}
        CHECK(cf::freePlaces(g)==free);least=std::min(least,free);
        const auto before=g.count;
        if(first>=0) g.makes=unsigned(first);
        g.update();
        CHECK(g.count==before || first>=0);
    }
};
void switchOff(Game& g,uintptr_t c){const auto cell=uintptr_t(g.peek<uint64_t>(c+cf::off::Chr_Place));g.poke<uint8_t>(cell+cf::off::Place_Flags,uint8_t(g.peek<uint8_t>(cell+cf::off::Place_Flags)|1));}
void places(){
    {   // One that is shot down: its wreck stays, unless the game switches it off. One that is switched off whole is the script's.
        Game g;Places p(g,76);
        const auto a=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0});
        g.update();g.update();
        cf::Reinforcements r;
        uint64_t t=0;
        const auto run=[&](uint64_t ms){for(const auto end=t+ms;t<end;t+=16){r.tick(g,t);p.update();}};
        CHECK(r.plan(g,cf::enemies(g),{3,1.3f,1.f})==1);
        run(2000);CHECK(r.done() && r.replicas().size()==2 && cf::freePlaces(g)==74);
        const auto one=r.replicas()[0],two=r.replicas()[1];
        switchOff(g,two.chr);
        g.poke<int32_t>(one.chr+0x20000+cf::off::Data_Ap,0);
        run(60000);CHECK(g.removed.empty() && r.replicas()[0].handle==one.handle);
        switchOff(g,one.chr);
        run(2900);CHECK(g.removed.empty());
        run(1200);CHECK(g.removed==std::vector<uintptr_t>{one.chr} && !r.replicas()[0].chr && r.replicas()[1].chr==two.chr && cf::freePlaces(g)==75 && r.done());
        CHECK(cf::read(g,a)->ap==611 && r.stands(g,cf::read(g,a)->handle));
        // The next one gets its place, and with it its handle. It is another one: it stays.
        const auto b=g.spawn(drone.npc,drone.think,drone.model,470,{90,0,0});p.update();p.update();
        CHECK(r.plan(g,cf::enemies(g),{2,1.3f,1.f})==1);
        run(8000);CHECK(r.replicas().size()==3 && r.replicas()[2].handle==one.handle && r.stands(g,cf::read(g,b)->handle) && g.removed.size()==1);
    }
    {   // Sixty enemies with two more each, and every one of these is shot down soon after it has come. All of them come.
        Game g;Places p(g,76);
        for(int i=0;i<60;++i) g.spawn(drone.npc,drone.think,drone.model,470,{i*20.f,0,0});
        g.update();g.update();
        cf::Reinforcements r;
        uint64_t t=0;
        CHECK(r.plan(g,cf::enemies(g),{3,1,1})==60);
        for(;t<900000 && !r.done();t+=16){
            r.tick(g,t);p.update();
            if(t%1600==0) for(const auto& c:r.replicas()) if(c.chr) if(const auto f=cf::read(g,c.chr);f && f->ap>0 && f->apMax==f->apBase) g.poke<int32_t>(c.chr+0x20000+cf::off::Data_Ap,0);
        }
        CHECK(!r.failed() && r.done() && r.replicas().size()==120 && g.removed.size()>=120-76);
    }
    {   // All places are taken by others: nothing is asked for, and it goes on when one is free.
        Game g;Places p(g,2);
        g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0});
        g.makes=0;const auto x=g.spawn(10801000,10801000,0,8000,{5,0,5},10800000,true);g.spawn(10801000,10801000,0,8000,{9,0,5},10800000,true);
        g.update();g.update();
        cf::Reinforcements r;cf::Creator other;
        uint64_t t=0;
        const auto run=[&](uint64_t ms){for(const auto end=t+ms;t<end;t+=16){r.tick(g,t);p.update();}};
        CHECK(r.plan(g,cf::enemies(g),{2,1,1})==1 && !cf::freePlaces(g) && !other.open(g) && !other.request(g,drone,{},0));
        const auto writes=g.writes;
        run(20000);CHECK(g.writes==writes && !r.failed() && r.replicas().empty() && g.removed.empty());
        clear(g,x);
        CHECK(other.open(g));
        run(2000);CHECK(r.replicas().size()==1 && r.done());
    }
    {   // Places are short: the wreck goes when it has lain there for half a minute. A scene does not count.
        Game g;Places p(g,20);
        g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0});
        g.update();g.update();
        cf::Reinforcements r;
        uint64_t t=16;
        const auto run=[&](uint64_t ms){for(const auto end=t+ms;t<end;t+=16){r.tick(g,t);p.update();}};
        CHECK(r.plan(g,cf::enemies(g),{2,1,1})==1);
        run(2000);
        const auto one=r.replicas()[0].chr;
        g.poke<int32_t>(one+0x20000+cf::off::Data_Ap,0);
        run(10000);t+=60000;run(18000);CHECK(g.removed.empty());
        run(4000);CHECK(g.removed==std::vector<uintptr_t>{one});
    }
    {   // An AC. When it is switched off nothing is left of its AI.
        Game g;Places p(g,76);
        g.spawn(10801000,10801000,0,8000,{0,0,0},10800000);
        g.update();g.update();
        cf::Reinforcements r;
        uint64_t t=16;
        const auto run=[&](uint64_t ms){for(const auto end=t+ms;t<end;t+=16){r.tick(g,t);p.update();}};
        CHECK(r.plan(g,cf::enemies(g),{2,1,1})==1);
        run(4000);CHECK(r.done() && r.replicas().size()==1);
        const auto one=r.replicas()[0].chr;
        g.poke<int32_t>(one+0x20000+cf::off::Data_Ap,0);
        switchOff(g,one);g.poke<uint64_t>(one+cf::off::Ac_Ai,0);
        CHECK(!cf::read(g,one));
        run(2900);CHECK(g.removed.empty());
        run(1200);CHECK(g.removed==std::vector<uintptr_t>{one});
    }
}
// Forty places. The ones that wait for a place leave twelve of them free, and everybody gets a copy in the end.
void crowd(){
    Game g;Places p(g,40);
    for(int i=0;i<50;++i) g.spawn(drone.npc,drone.think,drone.model,470,{i*15.f,0,0});
    player(g);
    g.update();g.update();
    cf::Trial t(2);
    for(uint64_t now=1600;now<600000 && t.state().originals<50;now+=16){
        (void)t.step(g,now,true,7);p.update();
        if(now%800==0) for(const auto& c:t.copies()) if(c.chr) if(const auto f=cf::read(g,c.chr);f && f->ap>0 && f->apMax==f->apBase) g.poke<int32_t>(c.chr+0x20000+cf::off::Data_Ap,0);
    }
    CHECK(t.state().originals==50 && !t.state().stopped && p.least>=cf::Trial::kKept);
}
// It takes the game too long to make one, and then it comes all the same: nobody else has it. It falls.
void tooLate(){
    Game g;
    const auto a=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0});
    g.update();g.update();
    cf::Reinforcements r;
    r.plan(g,cf::enemies(g),{2,1,1});
    g.slow=true;
    uint64_t t=0;
    for(;t<12000;t+=16){r.tick(g,t);g.update();}
    CHECK(r.failed() && g.count==1);
    g.slow=false;
    for(int n=0;n<40;++n,t+=16){r.tick(g,t);g.update();}
    const auto late=Game::first+0x100000ull;
    CHECK(g.count==2 && r.failed() && r.replicas().empty() && !r.stands(g,cf::read(g,a)->handle));
    CHECK(g.down(late) && cf::read(g,late)->ap==0 && cf::read(g,a)->ap==470);
}
// The mission takes an enemy back and shows it again: whatever the moment, it has its two copies afterwards.
void takenBack(){
    for(int first=0;first<16;++first) for(int away=0;away<40;++away){
        Game g;
        const auto a=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0});
        g.update();g.update();
        cf::Reinforcements r;
        uint64_t ms=0;
        const auto run=[&](int frames){for(int n=0;n<frames;++n,ms+=16){r.tick(g,ms);g.update();}};
        CHECK(r.plan(g,cf::enemies(g),{3,1,1})==1);
        run(first<15?first:60);                                 // the copies are on their way, or both there
        const auto f=*cf::read(g,a);
        r.dismiss(f.handle);
        run(away);
        CHECK(!r.stands(g,f.handle));                           // none that counts, from the first moment on
        r.again(g,f,{3,1,1});
        CHECK(r.stands(g,f.handle));
        run(120);
        CHECK(r.done() && !r.failed() && r.extra(g)==2);
        std::vector<uint32_t> up;
        for(const auto& c:r.replicas()) if(const auto n=cf::read(g,c.chr);n && n->handle==c.handle && n->ap>0) up.push_back(c.number);
        CHECK((up==std::vector<uint32_t>{3,4}));
    }
}
// The add-on's trial: the enemies of a squad in a sortie of one.
void player(Game& g,mem::Vec3 at){
    const auto c=Game::first+0x8000000ull;
    g.block(c,0x400);g.block(c+0x10000,0x400);g.block(c+0x30000,0x100);
    g.poke<uint64_t>(c,g.base()+mem::rva::PlayerInsVtable);
    g.poke<uint64_t>(c+mem::off::Chr_Modules,c+0x10000);g.poke<uint64_t>(c+0x10000+mem::off::Mod_Physics,c+0x30000);
    g.poke(c+0x30000+mem::off::Phys_Position,at);
    g.poke<uint64_t>(Game::wcm+mem::off::WCM_LocalPlayer,c);
}
void trial(){
    const auto s2=cf::Trial::scaleFor(2),s3=cf::Trial::scaleFor(3),s4=cf::Trial::scaleFor(4);
    CHECK(!cf::Trial::scaleFor(1) && !cf::Trial::scaleFor(5) && s2 && s3 && s4);
    CHECK(s2->copies==2 && s2->durability==1.f && s3->copies==2 && s3->durability==1.3f && s3->stagger==1.3f && s4->copies==3 && s4->durability==1.f);
    Game g;
    g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0});
    const auto friendly=g.spawn(drone.npc,drone.think,drone.model,470,{50,0,0});
    g.poke(friendly+cf::off::Chr_Team,cf::Team::Support1); // an enemy by its kind, but on our side
    g.update();g.update();
    cf::Trial t(3);
    uint64_t now=1000;
    auto run=[&](uint64_t ms,bool playing,uint64_t mission){
        cf::Trial::Status s;
        for(const auto end=now+ms;now<end;now+=16){s=t.step(g,now,playing,mission);g.update();}
        return s;
    };
    CHECK(run(6000,true,7)==cf::Trial::Status{} && g.count==2);   // no player: nothing
    player(g);
    CHECK(run(6000,false,7)==cf::Trial::Status{} && g.count==2);  // a scene or a pause: nothing
    CHECK(run(2900,true,7)==cf::Trial::Status{} && g.count==2);   // the first seconds: nothing
    CHECK((run(3000,true,7)==cf::Trial::Status{1,1,false}) && g.count==3);
    CHECK(cf::read(g,Game::first)->apMax==611 && cf::read(g,Game::first+0x200000)->apMax==611 && cf::read(g,friendly)->apMax==470);
    g.spawn(drone.npc,drone.think,drone.model,470,{0,0,90}); // a later wave
    CHECK((run(3000,true,7)==cf::Trial::Status{2,2,false}) && g.count==5);
    CHECK((run(3000,true,8)==cf::Trial::Status{}) && g.count==5 && t.kept()==1);  // another map: from the start
    g.stuck=true;
    g.spawn(drone.npc,drone.think,drone.model,470,{0,0,200});
    CHECK(run(14000,true,8).stopped);
    const auto writes=g.writes;
    CHECK(run(3000,true,8).stopped && g.writes==writes);          // and nothing more is asked for
}
// A real squad: its size is known when a map is entered, and may change while it is played.
void squad(){
    Game g;
    g.spawn(drone.npc,drone.think,drone.model,470,{0,0,0});
    const auto worm=g.spawn(62500000,62501000,6250,9000,{500,0,0}),leg=g.spawn(61010000,61010000,6101,9000,{520,0,0});
    const auto missile=g.spawn(72221000,99801000,7222,9000,{30,0,0});
    player(g);g.update();g.update();
    cf::Trial t;
    uint64_t now=1000;
    auto run=[&](uint64_t ms,uint64_t mission){
        cf::Trial::Status s;
        for(const auto end=now+ms;now<end;now+=16){s=t.step(g,now,true,mission);g.update();}
        return s;
    };
    const auto writes=g.writes;
    CHECK(run(6000,1)==cf::Trial::Status{} && g.count==4 && g.writes==writes); // alone: the game as it is
    // The Ice Worm stays the only one, and as it is. A leg of c6100 is one, but as tough as for a squad of three. A
    // missile to be stopped is no enemy.
    t.squad(3);CHECK((run(6000,2)==cf::Trial::Status{1,1,false}) && g.count==5);
    CHECK(cf::read(g,Game::first)->apMax==611 && cf::read(g,worm)->apMax==9000 && cf::read(g,leg)->apMax==11700 && cf::read(g,missile)->apMax==9000);
    // Its legs, where c6100 is a boss, go with it: neither before it nor after it.
    {
        const std::array<int32_t,1> here{61000000};
        const cf::Kind legs{6101,61010000,61010000,-1},boss{6100,61000000,61000000,-1};
        const auto s4=*cf::Trial::scaleFor(4),s3=*cf::Trial::scaleFor(3);
        CHECK(cf::Trial::scaleOf(legs,s4,4,here).durability==6.f && cf::Trial::scaleOf(boss,s4,4,here).durability==6.f && cf::Trial::scaleOf(legs,s4,4).durability==1.f);
        CHECK(cf::Trial::scaleOf(legs,s3,3,here).copies==1 && cf::Trial::scaleOf(drone,s3,3,here).durability==1.3f && cf::Trial::scaleOf(drone,s3,3).stagger==1.f);
    }
    // Two of them leave: a later enemy of this map is still made for three. On the next map nothing is.
    t.squad(0);g.spawn(drone.npc,drone.think,drone.model,470,{0,0,90});
    CHECK((run(3000,2)==cf::Trial::Status{2,2,false}) && g.count==7);
    CHECK(run(6000,3)==cf::Trial::Status{} && g.count==7);
}
// The same mission once more, with more or fewer pilots: the AP is that for as many as there are now. The game has made the
// enemies anew under their old handles, or they are still there.
void otherSquad(){
    for(const bool only:{false,true}) for(const bool anew:{true,false}){
        Game g;
        player(g);
        const auto boss=g.spawn(42000000,42000000,4200,9000,{0,0,50}),small=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,30});
        g.update();g.update();
        cf::Trial t;
        uint64_t now=1000,mission=0;
        constexpr std::array<float,5> all{1,1,2.5f,4,6},alone{1,1,2,3,4},shared{1,1,1,1.3f,1};
        const auto play=[&](unsigned pilots){
            if(anew) for(const auto& [c,ap]:{std::pair{boss,9000},std::pair{small,470}})
                for(const auto at:{cf::off::Data_Ap,cf::off::Data_ApMax,cf::off::Data_ApBase}) g.poke<int32_t>(c+0x20000+at,ap);
            t.squad(pilots,only);
            ++mission;
            for(const auto end=now+6000;now<end;now+=16){(void)t.step(g,now,true,mission);(void)t.after(g,now);g.update();}
            const auto is=[&](uintptr_t c,int32_t base,float more){
                const auto f=cf::read(g,c);const auto want=int32_t(std::lround(float(base)*more));
                CHECK(f->ap==want && f->apMax==want && f->apBase==want && t.factor(*f)==float(want)/float(base) && !t.waits(*f));
            };
            is(boss,9000,all[pilots]);is(small,470,(only?alone:shared)[pilots]);
        };
        for(const unsigned pilots:{3u,2u,4u,1u,4u,0u,0u,3u,3u,1u,1u,2u}) play(pilots);
        if(anew) continue;
        // Alone, and one of them comes out only on the next map.
        const auto out=[&](bool yes){g.poke<uint32_t>(uintptr_t(g.peek<uint64_t>(small+cf::off::Chr_Place))+8,yes?0x404:0x30404);};
        play(3);
        out(false);t.squad(1,only);++mission;
        for(const auto end=now+6000;now<end;now+=16){(void)t.step(g,now,true,mission);g.update();}
        CHECK(cf::read(g,boss)->apMax==9000 && cf::read(g,small)->apMax>470);
        out(true);play(1);play(1);
        CHECK(!t.kept());
        ++mission;(void)t.step(g,now,true,mission);CHECK(!t.kept());   // and nothing of it goes on to the next map
        // One of them is not in the next mission at all: nobody waits for it to give anything back.
        play(3);
        const auto cell=uintptr_t(g.peek<uint64_t>(small+cf::off::Chr_Place));
        g.poke<uint64_t>(cell,0);t.squad(1,only);++mission;
        for(const auto end=now+6000;now<end;now+=16){(void)t.step(g,now,true,mission);g.update();}
        ++mission;(void)t.step(g,now,true,mission);CHECK(!t.kept());
        for(const auto at:{cf::off::Data_Ap,cf::off::Data_ApMax,cf::off::Data_ApBase}) g.poke<int32_t>(small+0x20000+at,470);
        g.poke<uint64_t>(cell,small);
        play(2);
        // One that has less left than it would lose keeps what it was given.
        g.poke<int32_t>(boss+0x20000+cf::off::Data_Ap,100);
        t.squad(3,only);++mission;
        for(const auto end=now+6000;now<end;now+=16){(void)t.step(g,now,true,mission);g.update();}
        CHECK(cf::read(g,boss)->apMax==36000);
        g.poke<int32_t>(boss+0x20000+cf::off::Data_Ap,100);
        t.squad(2,only);++mission;
        for(const auto end=now+6000;now<end;now+=16){(void)t.step(g,now,true,mission);g.update();}
        CHECK(cf::read(g,boss)->apMax==36000 && cf::read(g,boss)->ap==100);
    }
}
// A wreck is cleared away in a scene, and the AC of a friend that comes gets its handle: it is no copy in the first frame after.
void inScene(){
    for(const bool address:{false,true}){
        Game g;
        player(g);
        g.spawn(drone.npc,drone.think,drone.model,470,{0,0,30});
        g.update();g.update();
        cf::Trial t;
        t.squad(2);
        uint64_t now=1000;
        const auto run=[&](int n,bool play){for(;n>0;--n,now+=16){(void)t.step(g,now,play,1);(void)t.after(g,now);g.update();}};
        run(500,true);
        CHECK(t.copies().size()==1);
        const auto copy=t.copies()[0];
        g.poke<int32_t>(copy.chr+0x20000+cf::off::Data_Ap,0);
        run(5,true);run(5,false);
        clear(g,copy.chr);
        run(5,false);
        const auto ac=friendAt(g,address?copy.chr:0);
        CHECK(cf::read(g,ac)->handle==copy.handle);
        run(1,true);
        CHECK(t.copies().size()==1 && t.copies()[0].handle==mem::kNoHandle);
    }
}
// The map ends while a copy is being made. On the next one nobody gets copies: the AC of a friend can be made there.
void abandoned(){
    Game g;
    player(g);
    g.spawn(41000100,41000100,4100,470,{0,0,50});
    g.update();g.update();
    cf::Trial t;
    t.squad(2);g.slow=true;
    uint64_t now=1000;
    for(;now<7000;now+=16){(void)t.step(g,now,true,1);g.update();}
    cf::Creator acs;
    CHECK(!acs.open(g));
    t.squad(0);
    (void)t.step(g,now,true,2);
    g.slow=false;
    for(int n=0;n<20;++n,now+=16){g.update();(void)t.step(g,now,true,2);}
    CHECK(acs.open(g) && acs.request(g,drone,{},now));
}
// "Only stronger": as many as for one pilot, and each of them, near or far, has the user's numbers. Once, and once more only
// when the game has made it anew.
void stronger(){
    const std::array<std::array<float,2>,5> user{{{1,1},{1,1},{2.5f,2},{4,3},{6,4}}};   // a boss, anybody else
    for(unsigned crew=1;crew<=4;++crew){
        Game g;
        player(g);
        const auto close=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,50}),distant=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,4000});
        const auto twice=g.spawn(41000100,41000100,4100,9000,{0,0,90}),alone=g.spawn(42000000,42000000,4200,42020,{0,0,90});  // bosses, of both sorts
        const auto leg=g.spawn(61010000,61010000,6101,9000,{0,0,90}),ship=g.spawn(74001500,74001001,7400,2688,{0,0,90});
        const auto ac=g.spawn(11401000,11401040,0,10000,{0,0,5},11400000);
        // Not these: the worm, the helicopter, a missile, a friend, a helper that never falls, a dummy with one point.
        const std::array<uintptr_t,6> not_{g.spawn(62500000,62501000,6250,175000,{0,0,90}),g.spawn(51001000,51001002,5100,900,{0,0,90}),
            g.spawn(72221000,99801000,7222,9000,{0,0,90}),g.spawn(drone.npc,drone.think,drone.model,470,{0,0,60}),
            g.spawn(42100000,42100000,4210,9999999,{0,0,90}),g.spawn(drone.npc,drone.think,drone.model,1,{0,0,60})};
        g.poke(not_[3]+cf::off::Chr_Team,cf::Team::Support1);
        const auto hidden=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,20});
        const auto place=uintptr_t(g.peek<uint64_t>(hidden+cf::off::Chr_Place))+8;
        g.poke<uint32_t>(place,0x30404);
        g.update();g.update();
        std::vector<int32_t> was;
        for(const auto c:not_) was.push_back(cf::read(g,c)->apMax);
        const auto count=g.count;
        cf::Trial t;
        t.squad(crew,true);
        uint64_t now=1000;
        auto run=[&](uint64_t ms){
            for(const auto end=now+ms;now<end;now+=16){(void)t.step(g,now,true,1);(void)t.after(g,now);g.update();}
        };
        const auto is=[&](uintptr_t c,int32_t base,bool boss){
            const auto f=cf::read(g,c);const auto want=int32_t(std::lround(float(base)*user[crew][boss?0:1]));
            CHECK(f->apMax==want && f->ap==want && f->apBase==want);
        };
        const auto writes=g.writes;
        CHECK(t.waits(*cf::read(g,close))==(crew>1) && !t.waits(*cf::read(g,not_[0])) && !t.waits(*cf::read(g,not_[3])) && !t.waits(*cf::read(g,hidden)));
        run(300);
        for(const auto c:{close,distant}) is(c,470,false);
        is(twice,9000,true);is(alone,42020,true);is(leg,9000,true);is(ship,2688,false);
        // An AC has another AP until it has its parts: it gets its own when it has had the same one for 0.3 s, and the friends' hits wait for that.
        CHECK(cf::read(g,ac)->apMax==10000 && t.waits(*cf::read(g,ac))==(crew>1));
        run(300);is(ac,10000,false);CHECK(!t.waits(*cf::read(g,ac)));
        for(size_t i=0;i<not_.size();++i) CHECK(cf::read(g,not_[i])->apMax==was[i]);
        CHECK(cf::read(g,hidden)->apMax==470 && !t.waits(*cf::read(g,close)));
        CHECK(t.state().stronger==(crew>1?7u:0u) && t.state().originals==0 && t.copies().empty());
        CHECK(t.factor(*cf::read(g,alone))==user[crew][0] && t.factor(*cf::read(g,ac))==user[crew][1] && t.factor(*cf::read(g,not_[0]))==1.f);
        // Once, however long it takes, and never a second one of anybody.
        const auto once=g.writes;
        CHECK((once==writes)==(crew==1) && once-writes<=(crew>1?7u:0u));
        run(20000);
        CHECK(g.writes==once && g.count==count);
        is(close,470,false);is(alone,42020,true);
        // What the hits take off goes by who can fight now, up and down again and again, always from the table; the AP does not.
        constexpr std::array<float,5> attack{1,1,1.2f,1.4f,1.6f};
        for(const unsigned can:{crew,3u,2u,1u,2u,crew,1u,1u,crew}){
            const auto n=std::min(can,crew);
            t.standing(n);
            CHECK(t.attack().factor==attack[n] && t.attack().everybody==(crew>1));
            t.standing(0);run(50);                                  // not known for a while: as before
            CHECK(t.attack().factor==attack[n]);
        }
        CHECK(g.writes==once);
        if(crew==1) continue;
        // It is let out: at once. A later one that comes on, too.
        g.poke<uint32_t>(place,0x404);
        CHECK(t.waits(*cf::read(g,hidden)));
        run(200);is(hidden,470,false);CHECK(!t.waits(*cf::read(g,hidden)));
        const auto late=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,30});
        g.update();g.update();run(200);is(late,470,false);
        // Wounded, then made anew by the game under its old handle: all of it again, once.
        const auto d=close+0x20000;
        g.poke<int32_t>(d+cf::off::Data_Ap,100);run(500);
        CHECK(cf::read(g,close)->ap==100);
        for(const auto at:{cf::off::Data_Ap,cf::off::Data_ApMax,cf::off::Data_ApBase}) g.poke<int32_t>(d+at,470);
        CHECK(t.waits(*cf::read(g,close)));
        run(300);is(close,470,false);CHECK(t.state().again==1);
        // The number of a map does not change on the way.
        t.squad(1,false);const auto more=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,35});
        g.update();g.update();run(300);is(more,470,false);
    }
    // The mission of the Ice Worm is an event: as for a pilot alone, for any number of them.
    for(unsigned n=0;n<=4;++n) CHECK(cf::Trial::pilotsIn(3230,n)==std::min(n,1u) && cf::Trial::pilotsIn(3220,n)==n);
}
// An AC and a crowd come out together, at any moment between two looks: the AC is the nearest and gets its copies first, although it is waited for.
void together(){
    for(int at=0;at<10;++at){
        Game g;
        player(g,{0,0,0});
        std::vector<uintptr_t> all;
        for(int i=0;i<30;++i) all.push_back(g.spawn(drone.npc,drone.think,drone.model,470,{float(300-i*10),0,0}));
        all.push_back(g.spawn(10601001,10601003,0,10000,{0,0,5},10600000));
        const auto out=[&](bool yes){for(const auto c:all) g.poke<uint32_t>(uintptr_t(g.peek<uint64_t>(c+cf::off::Chr_Place))+8,yes?0x404:0x30404);};
        out(false);g.update();g.update();
        cf::Trial t(4);
        uint64_t now=1000;
        const auto run=[&](uint64_t ms){for(const auto end=now+ms;now<end;now+=16){(void)t.step(g,now,true,1);g.update();}};
        run(5000+100*at);
        CHECK(g.count==31);
        out(true);run(9000);
        std::vector<cf::Foe> made;
        for(const auto c:cf::charactersOf(g,cf::creatorSet(g))) if(const auto f=cf::read(g,c)) made.push_back(*f);
        CHECK(made.size()==40 && made[0].kind==(cf::Kind{0,10601001,10601003,10600000}) && made[1].kind==made[0].kind && made[2].kind==drone);
    }
}
// Only what is out and near, the nearest first, and never too many at a time.
void waits(){
    Game g;
    player(g,{0,0,0});
    for(int i=0;i<45;++i) g.spawn(drone.npc,drone.think,drone.model,470,{float(450-i*10),0,0});
    const auto hidden=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,20}),away=g.spawn(drone.npc,drone.think,drone.model,470,{0,0,1500});
    g.spawn(10601001,10601003,0,10000,{0,0,5},10600000);       // three numbers that belong together in the game
    const auto placeOf=[&](uintptr_t c){return g.peek<uint64_t>(c+cf::off::Chr_Place)+8;};
    g.poke<uint32_t>(placeOf(hidden),0x30404);
    g.update();g.update();
    cf::Trial t(4); // three of everything: 40 copies are 20 enemies
    uint64_t now=1000;
    auto run=[&](uint64_t ms){
        cf::Trial::Status s;
        for(const auto end=now+ms;now<end;now+=16){s=t.step(g,now,true,1);g.update();}
        return s;
    };
    const auto made=[&]{std::vector<cf::Foe> v;for(const auto c:cf::charactersOf(g,cf::creatorSet(g))) if(const auto f=cf::read(g,c)) v.push_back(*f);return v;};
    CHECK((run(12000)==cf::Trial::Status{20,40,false}) && g.count==48+40);
    // The AC stands nearest and comes first, as an AC. The crowd's far end waits.
    CHECK(made().size()==40 && made()[0].kind==(cf::Kind{0,10601001,10601003,10600000}) && made()[1].kind==made()[0].kind && made()[2].kind==drone);
    for(const auto& f:made()) CHECK(std::abs(f.position.x)<210);
    CHECK(run(5000).replicas==40);
    // Two are shot down: there is a place for the next enemy again, but a hidden one is not in the queue.
    for(int i=2;i<4;++i) g.poke<int32_t>(made()[size_t(i)].chr+0x20000+cf::off::Data_Ap,0);
    CHECK((run(5000)==cf::Trial::Status{21,42,false}) && std::abs(made()[40].position.x-200)<7);
    // It is let out, and is nearer than the crowd.
    g.poke<uint32_t>(placeOf(hidden),0x404);
    CHECK(run(3000).originals==21);
    for(int i=4;i<6;++i) g.poke<int32_t>(made()[size_t(i)].chr+0x20000+cf::off::Data_Ap,0);
    CHECK((run(5000)==cf::Trial::Status{22,44,false}) && made()[42].position.z>10);
    CHECK(cf::read(g,away)->active); // out, but too far
    CHECK(run(3000).originals==22);
    // A boss does not wait for a free place, and is the first in the queue however far.
    g.spawn(41000100,41000100,4100,9000,{0,0,900});
    CHECK((run(5000)==cf::Trial::Status{23,46,false}) && cf::charactersOf(g,cf::creatorSet(g)).size()==46);
}
// Bosses: the mission goes on when all of them are down, and a second form is there as often as the first.
void bosses(){
    CHECK(cf::isBoss({4100,41000100,41000100}) && cf::isBoss({0,10201000,10201000,10200000}) && !cf::isBoss({3300,33000000,33001001}) &&
          !cf::isBoss({6250,62501000,62500000}) && !cf::isBoss(drone));
    Game g;
    player(g);
    const auto boss=g.spawn(41000100,41000100,4100,9000,{0,0,50});
    g.update();g.update();
    cf::Trial t(3);
    uint64_t now=1000;
    auto run=[&](uint64_t ms,uint64_t step=16){
        cf::Trial::Status s;
        for(const auto end=now+ms;now<end;now+=step){s=t.step(g,now,true,1);g.update();}
        return s;
    };
    using S=cf::Trial::Status;
    const auto ap=[&](uintptr_t c){return g.peek<int32_t>(c+0x20000+cf::off::Data_Ap);};
    const auto held=[&](uintptr_t c){return (g.peek<uint8_t>(c+0x20000+revive::off::Data_Flags)&1)!=0;};
    const auto hit=[&](uintptr_t c){g.poke<int32_t>(c+0x20000+cf::off::Data_Ap,held(c)?1:0);}; // more than it can take
    const auto out=[&](uintptr_t c,bool yes){g.poke<uint32_t>(g.peek<uint64_t>(c+cf::off::Chr_Place)+8,yes?0x404:0x30404);};
    const auto copies=[&]{std::vector<uintptr_t> v;for(const auto c:cf::charactersOf(g,cf::creatorSet(g))) if(const auto f=cf::read(g,c);f && f->ap>0) v.push_back(c);return v;};
    CHECK((run(5000)==S{1,1}) && held(boss) && ap(boss)==11700 && copies().size()==1 && !held(copies()[0]));
    // The mission's own one is beaten first: it waits. Then the other one goes, and one more hit ends it.
    hit(boss);
    CHECK((run(60000)==S{1,1,false,1}) && ap(boss)==1 && held(boss));
    hit(copies()[0]);
    CHECK((run(100)==S{1,1}) && copies().empty() && !held(boss) && ap(boss)==1);
    hit(boss);
    CHECK((run(3000)==S{1,1}) && ap(boss)==0);
    // It comes back with new AP: the second form, twice again. This time the copy goes first.
    g.poke<int32_t>(boss+0x20000+cf::off::Data_Ap,11700);
    CHECK((run(3000)==S{1,2,false,0,1}) && held(boss) && copies().size()==1);
    hit(copies()[0]);
    CHECK((run(100)==S{1,2,false,0,1}) && !held(boss));
    hit(boss);
    CHECK((run(3000)==S{1,2,false,0,1}) && ap(boss)==0);
    // The mission takes an AC back: its copy goes with it, in the state the game made it in. It returns, and is two again.
    const auto ac=g.spawn(10201000,10201000,0,10000,{0,0,30},10200000);
    CHECK((run(3000)==S{2,3,false,0,1}) && held(ac) && copies().size()==1);
    unsigned gone=0;
    g.removing=[&](uintptr_t c){CHECK(g.peek<uint64_t>(c+0x40008)==Game::row && cf::kindOf(g,c)==(cf::Kind{0,10201000,10201000,10200000}));++gone;};
    out(ac,false);
    CHECK((run(2000)==S{2,3,false,0,1}) && !gone && held(ac)); // a short blink is nothing
    run(3000);
    CHECK(gone==1 && copies().empty() && !held(ac));
    out(ac,true);
    CHECK((run(3000)==S{2,4,false,0,2}) && held(ac) && copies().size()==1);
    // The copy is out of reach: after five minutes the one that waits may go all the same.
    hit(ac);
    CHECK((run(290000,100)==S{2,4,false,1,2}) && held(ac));
    CHECK((run(20000,100)==S{2,4,false,0,2}) && !held(ac) && ap(ac)==1);
    // The game does not make the copy: nobody waits for it.
    g.stuck=true;
    const auto last=g.spawn(40001100,40000100,4000,9000,{0,0,40});
    CHECK(!run(3000).stopped && held(last));
    CHECK(run(14000).stopped && !held(last));
    hit(last);
    CHECK((run(3000)==S{3,4,true,0,2}) && ap(last)==0);
}
// A test run: any enemy waits for its copy.
void rehearsal(){
    Game r;
    player(r);
    const auto one=r.spawn(drone.npc,drone.think,drone.model,470,{0,0,50});
    r.update();r.update();
    cf::Trial all(2);
    all.everyBoss(true);
    for(uint64_t ms=1000;ms<6000;ms+=16){(void)all.step(r,ms,true,1);r.update();}
    CHECK(r.count==2);
    CHECK(r.peek<uint8_t>(one+0x20000+revive::off::Data_Flags)&1);
}
}
int main(){
    everyMap();readsEnemies();durability();creates();removes();turns();refuses();failsOnce();takenBack();reinforces();gone();places();crowd();tooLate();otherSquad();inScene();abandoned();trial();squad();stronger();waits();together();bosses();rehearsal();
    std::puts("native foes: ok");
}
