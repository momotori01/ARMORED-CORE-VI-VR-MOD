#pragma once
// Shots on the fake game of coop_partner_game.hpp: teams, the two tables, the lock, weapons, bullets, seekers and hits, played as
// the instructions of the game read (docs/coop_game_link.md chapter 4).
#include "coop_friendly_fire.hpp"
#include "coop_partner_aim.hpp"
#include "coop_partner_game.hpp"
#include "coop_revive_memory.hpp"

namespace {
namespace ff=coopfire;
struct Bullet {uintptr_t at;mem::Vec3 pos,speed;uint64_t born;bool seeks;};
int glances=0;
void glance(void*,void*,void*){++glances;}

struct FireWorld;
// The two tables of the teams, as coopfire::GameTables writes them: the same check, on the memory of one fake game.
struct FakeTables final : mem::Memory {
    const FireWorld& w;
    explicit FakeTables(const FireWorld& w):w(w){}
    bool read(uintptr_t a,void* out,size_t n) const noexcept override;
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override;
    uintptr_t base() const noexcept override {return 0x140000000;}
};
struct FireWorld : World {
    FakeTables tables{*this};
    static constexpr uintptr_t man=0x7FF403000000;
    static constexpr float kSpeed=300,kStep=.011f;
    static constexpr int kHurt=100;
    std::vector<Bullet> flying;unsigned fired=0;
    std::map<uintptr_t,int> took;             // hits the game has worked out on each AC
    std::map<uintptr_t,mem::Vec3> before;     // for the lead
    std::map<uintptr_t,uint64_t> trigger;
    uint64_t want=0,ms=0;                     // the character the own pilot looks at
    mem::Vec3 hand{0,1,100};                  // where the pilot aims without a lock, from the own AC
    uint64_t rel(uint32_t r) const {return base()+r;}
    FireWorld(){
        block(rel(ff::rva::Friend),0x20);
        for(const auto t:{ff::rva::Attack,ff::rva::Opponent}){block(rel(t),34*34*8);for(int c=0;c<34*34;++c) poke<uint64_t>(rel(t)+c*8,rel(ff::rva::Nothing));}
        const auto put=[&](uint32_t t,int a,int b,uint32_t r){poke<uint64_t>(rel(t)+(a*34+b)*8ull,rel(r));};
        for(const auto t:{ff::rva::Attack,ff::rva::Opponent}) for(int a=1;a<15;++a) for(int b=1;b<15;++b)
            put(t,a,b,a<5&&b<5||a>8&&b>8?ff::rva::Friend:a<5||b<5?ff::rva::Enemy:ff::rva::Both);
        block(rel(ff::rva::DamageVt)-8,32*8);for(int i=0;i<32;++i) poke<uint64_t>(rel(ff::rva::DamageVt)-8+i*8,0xA000+i);
        poke<uint64_t>(rel(ff::rva::DamageVt)+7*8,rel(ff::rva::Receive));
        block(rel(ff::rva::BulletMan),8);block(man,0x40);poke<uint64_t>(rel(ff::rva::BulletMan),man);
        block(me+0x20000,0x400);poke<uint64_t>(me+0x10000+mem::off::Mod_Data,me+0x20000);
        poke<int32_t>(me+0x20000+revive::off::Data_Hp,9000);poke<int32_t>(me+0x20000+revive::off::Data_MaxHp,9000);
        poke(me+0x30000+mem::off::Phys_Orientation,std::array<float,4>{0,1,0,0});
        poke<uint64_t>(me+cf::off::Chr_Handle,0xFFFFFFFF15000000ull);   // the own AC has the same number on every PC
        fit(me);
    }
    // What the parts of this test touch of an AC.
    void fit(uintptr_t c){
        block(c+0x80000,0x400);block(c+0x81000,0x1000);block(c+0x82000,0x1400);block(c+0x84000,0x600);
        poke<uint64_t>(c+0x80000,rel(ff::rva::DamageVt));
        for(const auto& [slot,to]:{std::pair{ff::off::Mod_Damage,0x80000u},{mem::off::Mod_Shoot,0x81000u},{mem::off::Mod_Weapon,0x82000u},{mem::off::Mod_ActionFlag,0x84000u}})
            poke<uint64_t>(c+0x10000+slot,c+to);
        poke<uint64_t>(c+mem::off::Chr_LockTarget,mem::kNoHandle);poke<uint64_t>(c+0x81000+ff::off::Shoot_Target,mem::kNoHandle);
        for(size_t i=0;i<2;++i){const auto w=weapon(c,i);poke<int32_t>(w+cp::off::Weapon_Modes,1);poke<int32_t>(w+cp::off::Weapon_Loaded,i?6:30);poke<int32_t>(w+cp::off::Weapon_Spare,i?60:300);}
    }
    // An enemy of the map, and an AC of the creator with everything of this test.
    uintptr_t foe(mem::Vec3 p){return spawn(30000000,30000000,3000,1000,p);}
    uintptr_t friendAt(mem::Vec3 p){const auto c=spawn(0,0,0,9000,p,1,true);ac(c,5,cp::rva::AiControllerVt);fit(c);poke<int32_t>(c+0x20000+revive::off::Data_MaxHp,9000);poke<int32_t>(c+0x20000+revive::off::Data_Hp,9000);return c;}
    static uintptr_t weapon(uintptr_t c,size_t i){return c+0x82000+cp::off::Weapon_First+i*cp::off::Weapon_Size;}
    int32_t loaded(uintptr_t c,size_t i) const {return peek<int32_t>(weapon(c,i)+cp::off::Weapon_Loaded);}
    int32_t ap(uintptr_t c) const {return peek<int32_t>(c+0x20000+revive::off::Data_Hp);}
    int32_t strain(uintptr_t c) const {return peek<int32_t>(c+0x80000+cp::off::Gauge_Strain);}
    uint64_t handle(uintptr_t c) const {return peek<uint64_t>(c+cf::off::Chr_Handle);}
    uint64_t lock(uintptr_t c) const {return peek<uint64_t>(c+mem::off::Chr_LockTarget);}
    int team(uintptr_t c) const {return peek<uint8_t>(c+cf::off::Chr_Team);}
    bool foe(uint32_t table,uintptr_t a,uintptr_t b) const {return peek<uint64_t>(rel(table)+(team(a)*34+team(b))*8ull)==rel(ff::rva::Enemy);}
    mem::Vec3 at(uintptr_t c) const {return peek<mem::Vec3>(c+0x30000+mem::off::Phys_Position);}
    std::vector<uintptr_t> all() const {std::vector<uintptr_t> v;for(const auto& [c,b]:bodies) if(std::find(removed.begin(),removed.end(),c)==removed.end()) v.push_back(c);return v;}
    uintptr_t who(uint64_t h) const {for(const auto c:all()) if(handle(c)==h) return c;return 0;}
    static mem::Vec3 add(mem::Vec3 a,mem::Vec3 b,float k){return {a.x+b.x*k,a.y+b.y*k,a.z+b.z*k};}
    static float span(mem::Vec3 a,mem::Vec3 b){return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);}
    // A weapon goes off: 0 a gun at the aim point, 1 a missile at the target of the lock.
    void shoot(uintptr_t c,size_t i){
        const auto w=weapon(c,i)+cp::off::Weapon_Loaded;const auto n=peek<int32_t>(w);
        if(n<=0) return;
        poke<int32_t>(w,n-1);
        const auto from=add(at(c),{0,1,0},1);const auto p=peek<mem::Vec3>(c+cp::off::Chr_AimPoint);const float d=std::max(span(p,from),.1f);
        const uintptr_t b=man+0x10000+fired++%512*0x2000;
        if(!Game::at(b,8)) block(b,0x1700);
        const auto target=i?peek<uint64_t>(c+0x81000+ff::off::Shoot_Target):mem::kNoHandle;
        poke<uint8_t>(b+ff::off::Bullet_Flags,9);poke<uint64_t>(b+ff::off::Bullet_Owner,handle(c));poke<uint64_t>(b+ff::off::Bullet_Target,target);
        flying.push_back({b,from,{(p.x-from.x)/d*kSpeed,(p.y-from.y)/d*kSpeed,(p.z-from.z)/d*kSpeed},ms,i==1});
    }
    bool follows(const Bullet& b) const {return b.seeks && (peek<uint8_t>(b.at+ff::off::Bullet_Flags)&8) && who(peek<uint64_t>(b.at+ff::off::Bullet_Target));}
    void hurt(uintptr_t c,uintptr_t from){
        uint64_t type=peek<uint64_t>(c+0x80000);
        if(type!=rel(ff::rva::DamageVt)){reinterpret_cast<ff::Shell::Hit*>(type)[7](reinterpret_cast<void*>(c+0x80000),reinterpret_cast<void*>(from),nullptr);return;}
        ++took[c];poke<int32_t>(c+0x20000+revive::off::Data_Hp,std::max(ap(c)-kHurt,1));
        poke<int32_t>(c+0x80000+cp::off::Gauge_Strain,strain(c)+50);poke<int32_t>(c+0x80000+cp::off::Gauge_Quick,strain(c));
    }
    // After the controllers of this update: the lock and the aim of the own AC, then weapons, bullets, hits. `pulls(c)`: the
    // requests of an AC say that it shoots now (bit 0 the gun, bit 1 the missiles).
    void fight(uint64_t now){
        ms=now;
        const auto t=want?who(want):0;const bool can=t && foe(ff::rva::Opponent,me,t);
        poke<uint64_t>(me+mem::off::Chr_LockTarget,can?want:mem::kNoHandle);poke<uint64_t>(me+0x81000+ff::off::Shoot_Target,can?want:mem::kNoHandle);
        auto aim=add(at(me),hand,1);
        if(can){const auto p=at(t);const auto v=before.contains(t)?mem::Vec3{p.x-before[t].x,0,p.z-before[t].z}:mem::Vec3{};aim=add(p,{0,1,0},1);for(int k=0;k<4;++k) aim=add(add(p,{0,1,0},1),v,span(aim,at(me))/kSpeed/kStep);}
        poke(me+cp::off::Chr_AimPoint,std::array<float,4>{aim.x,aim.y,aim.z,1});
        for(const auto c:all()) before[c]=at(c);
        for(const auto c:all()){
            const auto r=cp::intent(*this,c)->request[2];const auto fresh=r&~trigger[c];trigger[c]=r;
            for(size_t i=0;i<2;++i) if(fresh&(1ull<<i)) shoot(c,i);
        }
        std::erase_if(flying,[&](Bullet& b){
            if(follows(b)){const auto p=add(at(who(peek<uint64_t>(b.at+ff::off::Bullet_Target))),{0,1,0},1);const float d=std::max(span(p,b.pos),.1f);b.speed={(p.x-b.pos.x)/d*kSpeed,(p.y-b.pos.y)/d*kSpeed,(p.z-b.pos.z)/d*kSpeed};}
            const auto from=who(peek<uint64_t>(b.at+ff::off::Bullet_Owner));
            for(int k=0;k<4;++k){
                b.pos=add(b.pos,b.speed,kStep/4);
                for(const auto c:all()) if(c!=from && from && foe(ff::rva::Attack,from,c) && span(b.pos,add(at(c),{0,1,0},1))<2){hurt(c,from);return true;}
            }
            return now-b.born>2500;
        });
        // The game's list.
        uintptr_t next=0;for(const auto& b:flying){poke<uint64_t>(b.at+ff::off::Bullet_Next,next);next=b.at;}
        poke<uint64_t>(man+ff::off::Man_First,next);
    }
};
inline bool FakeTables::read(uintptr_t a,void* out,size_t n) const noexcept {return w.read(a,out,n);}
inline bool FakeTables::write(uintptr_t a,const void* in,size_t n) const noexcept {
    auto* p=ff::Teams::cell(base(),a,in,n)?w.Game::at(a,n):nullptr;
    if(p) std::memcpy(p,in,n);
    return p!=nullptr;
}
}
