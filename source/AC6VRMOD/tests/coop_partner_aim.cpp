// What a pilot aims at, the rounds and the strain, from one PC to another (coop_partner_aim.hpp), each part on its own.
#include "coop_partner_stream.hpp"
#include "coop_fire_game.hpp"

namespace {
using cp::Aim;
bool nearly(const std::array<float,4>& a,cp::Float3 b){return std::fabs(a[0]-b[0])<.01f && std::fabs(a[1]-b[1])<.01f && std::fabs(a[2]-b[2])<.01f && a[3]==1;}
void aim(){
    static FireWorld a,b;                              // the shooter's PC and the one of the target
    // On both PCs an enemy of the map with the same number, some metres apart; the shooter's AC is `me` at a, `there` at b.
    const auto enemyA=a.foe({200,5,80}),enemyB=b.foe({210,5,80});
    CHECK(a.handle(enemyA)==b.handle(enemyB));
    const auto there=b.friendAt({12,5,0});a.poke(World::me+0x30000+mem::off::Phys_Position,mem::Vec3{10,5,0});
    a.poke(World::me+mem::off::Chr_LockTarget,a.handle(enemyA));a.poke(World::me+0x81000+ff::off::Shoot_Target,a.handle(enemyA));
    a.poke(World::me+cp::off::Chr_AimPoint,std::array<float,4>{203,6,81,1});a.poke(World::me+cp::off::Chr_LockOffset,std::array<float,4>{0,1.5f,0,0});
    cp::Found fa,fb;const auto nobody=[](uint64_t){return std::pair(uint64_t{},uintptr_t{});};
    const auto one=cp::aimOf(a,World::me,nobody,fa,1000);
    CHECK(one && one->at==Aim::At::Thing && one->who==a.handle(enemyA) && one->seeks && one->point==(cp::Float3{3,1,1}) && one->apart==(cp::Float3{190,0,80}) && !one->hasShot && !one->hasFlag && one->sane());
    // There: at the enemy's place on that PC, with the lead.
    CHECK(cp::aimAt(b,there,*one,{fb.get(b,one->who,1000),true}));
    const auto point=[&]{return b.peek<std::array<float,4>>(there+cp::off::Chr_AimPoint);};
    CHECK(nearly(point(),{213,6,81}) && b.lock(there)==b.handle(enemyB) && b.peek<uint64_t>(there+0x81000+ff::off::Shoot_Target)==b.handle(enemyB) && b.peek<float>(there+cp::off::Chr_LockOffset+4)==1.5f);
    // That pilot may not lock it there: the weapons still point at it, nothing seeks.
    CHECK(cp::aimAt(b,there,*one,{enemyB,false}) && nearly(point(),{213,6,81}) && b.lock(there)==mem::kNoHandle && b.peek<uint64_t>(there+0x81000+ff::off::Shoot_Target)==mem::kNoHandle);
    // It is not there (any more): where the shooter has it, from that AC.
    CHECK(cp::aimAt(b,there,*one,{0,true}) && nearly(point(),{205,6,81}) && b.lock(there)==mem::kNoHandle);
    // A pilot: named by the number on Steam.
    const auto mate=a.friendAt({50,5,50});a.poke(World::me+mem::off::Chr_LockTarget,a.handle(mate));
    const auto pilots=[&](uint64_t h){return h==a.handle(mate)?std::pair(uint64_t{77},mate):std::pair(uint64_t{},uintptr_t{});};
    const auto two=cp::aimOf(a,World::me,pilots,fa,1000);CHECK(two && two->at==Aim::At::Pilot && two->who==77 && !two->seeks);
    // Nothing locked: with the own AC. The points with a mark of their own.
    a.poke(World::me+mem::off::Chr_LockTarget,mem::kNoHandle);a.poke<uint8_t>(World::me+cp::off::Chr_HasPoint,1);a.poke(World::me+cp::off::Chr_ShotPoint,std::array<float,4>{11,5,9,1});
    a.poke<int32_t>(World::me+0x84000+cp::off::Flag_Bits,0x41);a.poke(World::me+0x84000+cp::off::Flag_Point,std::array<float,4>{10,5,300,1});
    const auto free=cp::aimOf(a,World::me,pilots,fa,1000);
    CHECK(free && free->at==Aim::At::Ahead && !free->who && !free->seeks && free->hasShot && free->hasFlag && free->shot==(cp::Float3{1,0,9}) && free->flag==(cp::Float3{0,0,300}));
    b.poke<int32_t>(there+0x84000+cp::off::Flag_Bits,1);
    CHECK(cp::aimAt(b,there,*free,{}) && nearly(point(),{205,6,81}) && b.peek<int32_t>(there+0x84000+cp::off::Flag_Bits)==0x41 && nearly(b.peek<std::array<float,4>>(there+0x84000+cp::off::Flag_Point),{12,5,300}) &&
          b.peek<uint8_t>(there+cp::off::Chr_HasPoint)==1 && nearly(b.peek<std::array<float,4>>(there+cp::off::Chr_ShotPoint),{13,5,9}));
    // Numbers of a broken game or packet are not taken.
    a.poke(World::me+cp::off::Chr_AimPoint,std::array<float,4>{NAN,6,81,1});CHECK(!cp::aimOf(a,World::me,pilots,fa,1000));
    for(auto bad:{Aim{.who=1},Aim{.at=Aim::At::Pilot},Aim{.who=mem::kNoHandle,.at=Aim::At::Thing},Aim{.point={NAN,0,0}},Aim{.apart={0,2e5f,0}},Aim{.who=3,.at=Aim::At(3)},Aim{.at=Aim::At::Ahead,.seeks=1},Aim{.hasShot=2}}) CHECK(!bad.sane());
    // Between two packets: the same target is followed, another one is not mixed in.
    auto x=*one,y=*one;y.point={5,1,1};CHECK(x.towards(y,.5f).point==(cp::Float3{4,1,1}));y.who=5;CHECK(x.towards(y,.5f)==x);
    // The number stays with the enemy; after it is gone nobody is found, and the list is not read every time.
    CHECK(fb.get(b,b.handle(enemyB),1100)==enemyB);
    const uint64_t none=b.handle(enemyB)+500;CHECK(!fb.get(b,none,2000) && !fb.get(b,0,2000) && !fb.get(b,mem::kNoHandle,2000));
    CHECK(!fb.get(b,b.handle(there),3000));            // made here: another number on every PC
}
void packet(){
    cp::Place p{{1,2,3},0,100,470,9100};p.ally=7;p.aim={.who=77,.point={1,2,3},.at=Aim::At::Pilot,.seeks=1};p.strain={10,60,50.5f,0,1};p.rounds.loaded={30,6,0,0};p.rounds.mode={0,1,-1,-1};
    CHECK(p.sane());cp::Recorder r;r.add(1000,{});r.add(1011,{});const auto bytes=r.packet(p);CHECK(bytes);
    const auto q=cp::motion::decode(*bytes);CHECK(q && q->place==p);
    auto bad=p;bad.rounds.mode[0]=9;CHECK(!bad.sane());bad=p;bad.strain.stagger=NAN;CHECK(!bad.sane());bad=p;bad.aim.who=0;CHECK(!bad.sane());
    std::printf("a packet of the movement: %zu bytes\n",bytes->size());
}
void rounds(){
    static FireWorld w;const auto c=w.friendAt({0,5,0});cp::RoundsKeeper k;
    auto told=cp::Rounds::of(w,c);CHECK(told.mode==(std::array<int8_t,4>{0,0,-1,-1}) && told.loaded[0]==30 && told.spare[0]==300 && told.sane());
    CHECK(!k.step(w,c,told,1000));
    told.loaded[0]=29;CHECK(!k.step(w,c,told,1100) && !k.step(w,c,told,1499) && w.loaded(c,0)==30 && k.step(w,c,told,1500)==1 && w.loaded(c,0)==29); // a shot on its way is given time
    told.loaded[0]=28;CHECK(!k.step(w,c,told,1600));w.poke<int32_t>(FireWorld::weapon(c,0)+cp::off::Weapon_Loaded,28);CHECK(!k.step(w,c,told,1700) && !k.step(w,c,told,9000));
    // Out of rounds there and not here, or the other way round: at once.
    told.loaded[0]=told.spare[0]=0;CHECK(k.step(w,c,told,9100)==1 && w.loaded(c,0)==0);
    told.loaded[0]=30;told.spare[0]=60;CHECK(k.step(w,c,told,9200)==1 && w.loaded(c,0)==30);
    // Endless; another mode of the weapon; no weapon there.
    w.poke<int32_t>(FireWorld::weapon(c,1)+cp::off::Weapon_Spare,-1);told=cp::Rounds::of(w,c);CHECK(told.spare[1]==-1);
    told.loaded[1]=2;(void)k.step(w,c,told,10000);CHECK(k.step(w,c,told,10500)==1 && w.peek<int32_t>(FireWorld::weapon(c,1)+cp::off::Weapon_Spare)==-1 && w.loaded(c,1)==2);
    told.loaded[1]=1;told.mode[1]=1;(void)k.step(w,c,told,11000);CHECK(!k.step(w,c,told,20000) && w.loaded(c,1)==2);
    // Strain: only what is different is written, nothing odd is read.
    const cp::Strain s{10,60,50.5f,1.5f,1};s.put(w,c);CHECK(cp::Strain::of(w,c)==s);w.poke<float>(c+0x80000+cp::off::Gauge_Stagger,-.01f);CHECK(cp::Strain::of(w,c).stagger==0);
    w.poke<float>(c+0x80000+cp::off::Gauge_Stagger,NAN);CHECK(cp::Strain::of(w,c)==cp::Strain{});
}
}  // namespace
int main(){
    aim();packet();rounds();
    std::puts("partner aim: enemies, pilots, open space, the lead, rounds and strain ok");
    return 0;
}
