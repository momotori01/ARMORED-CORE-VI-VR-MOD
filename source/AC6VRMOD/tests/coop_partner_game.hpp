#pragma once
// ACs with controllers on the fake game of coop_foes_game.hpp, for coop_partner_native.cpp and coop_squadron.cpp.
#include "coop_partner_native.hpp"
#include "coop_deathmark.hpp"
#include "coop_foes_game.hpp"
#include "coop_put_place.hpp"
#include <cmath>

namespace {
namespace cp=cooppartner;
namespace cp2=coopplace;
using Slot=cp::Parts::Slot;
const cp::Parts mine{{15020100,10020100,35120000,30120000,50000100,51080300,52060000,53120000,60070400,65010200,70010300,75010000}};
const cp::Parts stock{{5006600,15180000,30010000,25010000,50030000,51030000,52030000,53030000,60030000,65010000,70000000,75000000}};
int resets=0;
// Colours of a pilot. `n` makes them another's; the rows they name are 1 to 200 (material), 1 to 20 and 1 to 40.
cp::Paint colours(int n){
    cp::Paint p;
    for(size_t b=0;b<p.kBlocks;++b){
        auto* at=&p.raw[b*p.kBlock];at[0]=0xFF;at[4]=uint8_t(b%3);at[0x2C]=uint8_t(n%2?b:0);
        for(size_t i=8;i<0x20;++i) at[i]=uint8_t(n*31+b*7+i);
        for(size_t i=0;i<6;++i) at[0x20+i*2]=uint8_t(b+i);
    }
    return p;
}
const cp::Paint factory=colours(0);

// ACs, their controllers and the own equipment. Everything a puppet touches is real memory, because its update
// is called through the table like the game calls it.
struct World : Game {
    static constexpr uintptr_t man=0x7FF400700000,own=0x7FF400800000,entry2=0x7FF400900000,me=0x7FF4F0000000;
    struct Body { alignas(16) std::array<uint8_t,0x200> controller{}; alignas(16) std::array<uint8_t,0x1000> request{}; };
    std::map<uintptr_t,std::unique_ptr<Body>> bodies;
    World(){
        block(base()+cp::rva::GameDataMan,8);poke<uint64_t>(base()+cp::rva::GameDataMan,man);
        block(man,0x20);poke<uint64_t>(man+8,own);block(own,0x1400);poke(own+cp::Paint::kAt,colours(9).raw);
        table(cp::Paint::kMaterial,200);table(cp::Paint::kWeathering,20);table(cp::Paint::kPattern,40);
        for(size_t i=0;i<cp::Parts::Count;++i) poke(own+cp::Parts::kOwn[i],mine.id[i]);
        block(base()+cp::rva::AiControllerVt-8,cp::off::Vt_Size+8);
        for(uint32_t i=0;i<=cp::off::Vt_Size/8;++i) poke<uint64_t>(base()+cp::rva::AiControllerVt-8+i*8,0x9000+i);
        // The parameter file with the one row that is used.
        block(entry2,0x1000);
        poke<uint64_t>(repo+cp::kCharaParam*72ull+0x88,entry2);poke<uint64_t>(entry2+0x80,entry2+0x100);poke<uint64_t>(entry2+0x180,entry2+0x200);
        poke<uint16_t>(entry2+0x20A,1);poke<int32_t>(entry2+0x240,cp::kBody.chara);poke<int64_t>(entry2+0x248,0x100);
        for(size_t i=0;i<cp::Parts::Count;++i) poke(rowAt()+cp::Parts::kRow[i],stock.id[i]);
        poke<int32_t>(rowAt()+cp::Dress::kDesign,cp::kBody.chara);
        ac(me,0,cp::rva::GameDataMan);poke(me+cf::off::Chr_Team,cf::Team::Host);
        poke<uint64_t>(wcm+mem::off::WCM_LocalPlayer,me);
    }
    // A parameter file with the rows 1 to `last`.
    void table(uint32_t number,uint16_t last){
        const uintptr_t entry=0x7FF401000000+number*0x10000ull;
        block(entry,0x4000);poke<uint64_t>(repo+number*72ull+0x88,entry);poke<uint64_t>(entry+0x80,entry+0x100);poke<uint64_t>(entry+0x180,entry+0x200);poke<uint16_t>(entry+0x20A,last);
        for(uint16_t i=0;i<last;++i){poke<int32_t>(entry+0x240+i*24ull,i+1);poke<int64_t>(entry+0x248+i*24ull,0x2000);}
    }
    static uintptr_t pilotOf(uintptr_t c){return c==me?own:c+0x60000;}
    void paint(uintptr_t c,const cp::Paint& p){poke(pilotOf(c)+cp::Paint::kAt,p.raw);}
    cp::Paint painted(uintptr_t c) const {return *cp::Paint::at(*this,pilotOf(c));}
    static uintptr_t rowAt(){return entry2+0x300;}
    cp::Parts row() const {cp::Parts p;for(size_t i=0;i<p.id.size();++i) p.id[i]=peek<int32_t>(rowAt()+cp::Parts::kRow[i]);return p;}
    int32_t named() const {return peek<int32_t>(rowAt()+cp::Dress::kDesign);}
    // The parts of an AC that the game makes now (0x140480380): the design that the row names, and only without one the row's own.
    cp::Parts worn() const {return named()>0?stock:row();}
    // Makes the character at `c` an AC.
    void ac(uintptr_t c,int32_t side,uint32_t controllerType){
        auto& b=*(bodies[c]=std::make_unique<Body>());
        if(!at(c,8)){block(c,0x5000);block(c+0x10000,0x400);block(c+0x30000,0x300);poke<uint64_t>(c+mem::off::Chr_Modules,c+0x10000);poke<uint64_t>(c+0x10000+mem::off::Mod_Physics,c+0x30000);}
        block(c+0x50000,0x700);
        if(c!=me){block(c+0x60000,0x1400);paint(c,factory);}
        poke<uint64_t>(c+cp::off::Chr_Pilot,pilotOf(c));
        poke<uint64_t>(c,base()+mem::rva::PlayerInsVtable);poke(c+cf::off::Chr_Side,side);
        poke<uint64_t>(c+mem::off::Chr_ChrCtrl,c+0x50000);poke<uint64_t>(c+0x50000,base()+mem::rva::ChrCtrlVtable);poke<uint64_t>(c+0x50000+mem::off::Ctrl_Owner,c);
        poke<uint64_t>(c+0x50000+mem::off::Ctrl_MoveCtrl,reinterpret_cast<uintptr_t>(b.controller.data()));
        poke<uint64_t>(c+0x10000+cp::off::Mod_Request,reinterpret_cast<uintptr_t>(b.request.data()));
        real(b.controller.data())=base()+controllerType;real(b.request.data())=base()+cp::rva::RequestVt;
        poke(c+0x30000+coopplace::off::Now,peek<mem::Vec3>(c+0x30000+mem::off::Phys_Position));solid.erase(c);  // another one than the last at this address
        block(c+0x78000,0x100);poke<uint64_t>(c+0x10000+mem::off::Mod_Turn,c+0x78000);poke<uint64_t>(c+0x78000,base()+mem::rva::TurnVtable);
        // Who takes the marks of its motions (coop_deathmark.hpp). Nothing plays a motion here, so its table is never called.
        const auto table=base()+coopdown::DeathMark::kTable-8;
        if(!at(table,64)){block(table,64);for(uint32_t i=0;i<8;++i) poke<uint64_t>(table+i*8,0x9000);}
        block(c+0x7E000,0x100);block(c+0x7F000,0x30);poke<uint64_t>(c+0x10000+coopdown::DeathMark::Mod_TimeAct,c+0x7E000);
        poke<uint64_t>(c+0x7E000+coopdown::DeathMark::TimeAct_Marks,c+0x7F000);poke<uint64_t>(c+0x7F000,table+8);poke<uint64_t>(c+0x7F000+coopdown::DeathMark::Marks_Owner,c);
    }
    // The own AC is where the test puts it. For the others: the step of the physics, the hand-over of a jump, the turn.
    int taken=0;                                                // jumps
    std::map<uintptr_t,mem::Vec3> solid;                        // where the bodies of the physics are: only the marks move them
    void update(){
        for(const auto& [c,b]:bodies) if(c!=me && at(c+0x30000,0x300) && peek<uint16_t>(c+0x30000+coopplace::off::Marks)==0x0101) solid[c]=peek<mem::Vec3>(c+0x30000+coopplace::off::Now);  // before the one of Game takes the marks
        Game::update();
        for(const auto& [c,b]:bodies) if(c!=me && at(c+0x30000,0x300)){
            const auto body=c+0x30000,turn=c+0x78000;
            auto& stands=solid.try_emplace(c,peek<mem::Vec3>(body+coopplace::off::Now)).first->second;
            if(peek<uint16_t>(body+coopplace::off::Marks)==0x0101) stands=peek<mem::Vec3>(body+coopplace::off::Now);  // else a write to it is lost
            poke(body+coopplace::off::Now,stands);poke(body+mem::off::Phys_Position,stands);poke<uint16_t>(body+coopplace::off::Marks,0);
            taken+=peek<uint8_t>(body+coopplace::off::Jumped);poke<uint8_t>(body+coopplace::off::Jumped,0);poke<uint8_t>(body+coopplace::off::Fresh,0);
            if(!peek<uint8_t>(turn+mem::off::Turn_RequestOn)) continue;
            const float speed=peek<uint8_t>(turn+mem::off::Turn_OneShotOn)?peek<float>(turn+mem::off::Turn_OneShotSpeed):peek<float>(turn+mem::off::Turn_BaseSpeed);
            const float is=*coopplace::heading(*this,c),most=speed/57.29578f*.011f,by=std::clamp(std::remainder(peek<float>(turn+mem::off::Turn_Request+4)-is,6.2831853f),-most,most);
            poke(body+mem::off::Phys_Orientation,std::array<float,4>{0,std::sin((is+by)/2),0,std::cos((is+by)/2)});
            poke<uint8_t>(turn+mem::off::Turn_RequestOn,0);poke<uint8_t>(turn+mem::off::Turn_OneShotOn,0);
        }
    }
    static uint64_t& real(uint8_t* p){return *reinterpret_cast<uint64_t*>(p);}
    bool inBody(uintptr_t a,size_t n) const {
        for(const auto& [c,b]:bodies) if(a>=reinterpret_cast<uintptr_t>(b.get()) && a+n<=reinterpret_cast<uintptr_t>(b.get())+sizeof(Body)) return true;
        return false;
    }
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        if(inBody(a,n)){std::memcpy(out,reinterpret_cast<const void*>(a),n);return true;}
        return Game::read(a,out,n);
    }
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {
        if(inBody(a,n)){std::memcpy(reinterpret_cast<void*>(a),in,n);return true;}
        return Game::write(a,in,n);
    }
    // The game updates the controller of an AC through its table.
    void think(uintptr_t c){
        auto* ctl=bodies.at(c)->controller.data();
        if(real(ctl)==base()+cp::rva::AiControllerVt) return;    // let go of: its own AI, which is not here
        reinterpret_cast<void(**)(void*,float)>(real(ctl))[cp::off::Vt_Update/8](ctl,1/60.f);
    }
};
void reset(void* controller){
    ++resets;
    std::memset(static_cast<uint8_t*>(controller)+0x10,0,0x20);
}
// 0x140766880: what is pressed and what is let go, from now and before. In the game the reset hands on now to before.
int ended=0;float endedSeconds=0;
void requestEnds(void* request,const cp::Puppet::Seconds* t){
    auto* q=static_cast<uint64_t*>(request);
    for(size_t i=0;i<5;++i){q[12+i]=q[2+i]&~q[7+i];q[17+i]=q[7+i]&~q[2+i];}
    CHECK(t->type==0x140000000+cp::rva::SecondsVt);
    ++ended;endedSeconds=t->seconds;
}
}
