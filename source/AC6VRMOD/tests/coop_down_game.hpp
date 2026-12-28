#pragma once
// A fake game that treats AP the way exe+0x82C6A0 does: with the bit it stops at 1. Its shot-down motions carry the
// mark that destroys the AC with or without the bit (type 0, number 12), from the update after their begin. For coop_down_native.cpp and
// coop_squad_down.cpp.
#include "coop_down_native.hpp"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

#ifndef CHECK
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"%s line %d: %s\n",kTest,__LINE__,#x);std::exit(1);}}while(0)
#endif

namespace {
using namespace ac6;
struct Game final : mem::Memory {
    static constexpr uintptr_t a=0x7FF400100000,b=0x7FF400900000;
    mutable std::map<uintptr_t,std::vector<uint8_t>> blocks;
    uint8_t* at(uintptr_t p,size_t n) const {
        auto it=blocks.upper_bound(p);
        if(it==blocks.begin()) return nullptr;
        --it;
        return p+n<=it->first+it->second.size()?it->second.data()+(p-it->first):nullptr;
    }
    bool read(uintptr_t p,void* out,size_t n) const noexcept override {const auto* f=at(p,n);if(f) std::memcpy(out,f,n);return f;}
    bool write(uintptr_t p,const void* in,size_t n) const noexcept override {auto* t=at(p,n);if(t) std::memcpy(t,in,n);return t;}
    uintptr_t base() const noexcept override {return mem::kPreferredBase;}
    template<class T> void poke(uintptr_t p,const T& v){CHECK(write(p,&v,sizeof v));}
    template<class T> T peek(uintptr_t p) const {T v{};CHECK(read(p,&v,sizeof v));return v;}
    // A character with the modules that are used, at 0x10000 steps behind it.
    void character(uintptr_t c,int32_t ap,mem::Vec3 where){
        blocks[c].assign(0x1000,0);poke<uint64_t>(c+mem::off::Chr_Modules,c+0x10000);
        blocks[c+0x10000].assign(0x400,0);
        const auto module=[&](uint32_t slot,uintptr_t to,size_t size){blocks[to].assign(size,0);poke<uint64_t>(c+0x10000+slot,to);};
        module(mem::off::Mod_Data,data(c),0x400);module(mem::off::Mod_Physics,c+0x30000,0x100);
        module(downed::off::Mod_Event,c+0x40000,0x50);module(mem::off::Mod_AimTurn,c+0x50000,0x3C000);
        poke(data(c)+revive::off::Data_Hp,ap);poke(data(c)+revive::off::Data_MaxHp,ap);
        poke(c+0x30000+mem::off::Phys_Position,where);
        poke<uint64_t>(c+0x40000,base()+downed::rva::EventVtable);poke<uint64_t>(c+0x40000+downed::off::Mod_Owner,c);
        poke<int32_t>(c+0x40000+downed::off::Event_Motion,-1);
        blocks[c+0x90000].assign(0x700,0);blocks[c+0xA0000].assign(0x400,0);module(cooppartner::off::Mod_Request,c+0xB0000,0x80);
        poke<uint64_t>(c+0xB0000,base()+cooppartner::rva::RequestVt);poke<uint64_t>(c,base()+mem::rva::PlayerInsVtable);
        poke<uint64_t>(c+mem::off::Chr_ChrCtrl,c+0x90000);poke<uint64_t>(c+0x90000,base()+mem::rva::ChrCtrlVtable);
        poke<uint64_t>(c+0x90000+mem::off::Ctrl_Owner,c);poke<uint64_t>(c+0x90000+mem::off::Ctrl_MoveCtrl,c+0xA0000);
        blocks[c+0xC0000].assign(0x40,0);poke<uint64_t>(c+0x90000+0xC8,c+0xC0000);
        // Who takes the marks of its motions, with the table of the exe.
        constexpr auto stock=mem::kPreferredBase+coopdown::DeathMark::kTable-8;
        blocks[stock].assign(64,0);poke<uint64_t>(stock+8+8*coopdown::DeathMark::kGeneral,uint64_t(reinterpret_cast<uintptr_t>(&general)));
        poke<uint64_t>(stock+8+8*coopdown::DeathMark::kSpecial,uint64_t(reinterpret_cast<uintptr_t>(&special)));
        module(0x18,c+0xD0000,0x100);blocks[c+0xE0000].assign(0x30,0);poke<uint64_t>(c+0xD0000+0x18,c+0xE0000);
        poke<uint64_t>(c+0xE0000,stock+8);poke<uint64_t>(c+0xE0000+0x10,c);
        press(c);
    }
    // What the pilot asks for in this update.
    void press(uintptr_t c){
        poke<float>(c+0xA0000+cooppartner::off::Ctl_Move+8,-1.f);poke<float>(c+0xA0000+cooppartner::off::Ctl_Turn,1.f);
        poke<uint64_t>(c+0xB0000+cooppartner::off::Req_Now+32,0x1000);
    }
    bool pressed(uintptr_t c) const {
        const auto i=cooppartner::intent(*this,c);
        CHECK(i && (i->move[2]!=0)==(i->request[4]!=0) && (i->turn[0]!=0)==(i->request[4]!=0));
        return i->move[2]!=0;
    }
    static uintptr_t data(uintptr_t c){return c+0x20000;}
    int32_t ap(uintptr_t c) const {return peek<int32_t>(data(c)+revive::off::Data_Hp);}
    bool bit(uintptr_t c) const {return peek<uint8_t>(data(c)+revive::off::Data_Flags)&1;}
    // What the update of an AC near the pilot does with it (exe+0x746B30): AP is not looked at, only the mark.
    bool gone(uintptr_t c){
        if(peek<uint8_t>(c+0x366)&1){CHECK(ap(c)==0 && !bit(c));poke<uint32_t>(c+0xC0000+0x28,1);poke<uint8_t>(c+0x366,0);}
        return peek<uint32_t>(c+0xC0000+0x28)&1;
    }
    bool destroyed{};
    void hit(uintptr_t c,int32_t damage){
        auto left=ap(c)-damage;
        if(left<=0){left=bit(c)?1:0;destroyed|=!left;}
        poke(data(c)+revive::off::Data_Hp,left);
    }
    // exe+0x778E80: the marks of type 0. Number 12 writes AP 0 past the bit, and the AC counts as destroyed.
    static inline Game* running{};
    static inline int others{};
    // Native destruction can discard either hand before the AP death mark arrives.
    std::map<uintptr_t,unsigned> dropped;
    unsigned otherSpecial{};
    static void general(void* self,const coopdown::DeathMark::Mark* k){
        if(k->type!=0 || *k->data!=12){++others;return;}
        const auto c=running->peek<uint64_t>(reinterpret_cast<uintptr_t>(self)+0x10);
        running->poke<int32_t>(data(c)+revive::off::Data_Hp,0);running->poke<uint32_t>(c+0xC0000+0x28,1);running->destroyed=true;
    }
    // exe+0x777710: number 49 of type 0 sets "no target". With a version from 0x19 on it would read a condition.
    static void special(void* self,const coopdown::DeathMark::Mark* k){
        if(k->type==728 && k->flag && k->data && (*k->data==0 || *k->data==1)) {
            const auto c=running->peek<uint64_t>(reinterpret_cast<uintptr_t>(self)+0x10);
            running->dropped[c]|=1u<<*k->data;
        }
        if(k->type!=0 || *k->data!=49){++running->otherSpecial;return;}
        CHECK(k->version<0x19);
        const auto bits=running->peek<uint64_t>(reinterpret_cast<uintptr_t>(self)+0x10)+0xC0000+0x18;
        running->poke<uint32_t>(bits,running->peek<uint32_t>(bits)|0x800);
    }
    // One motion update (exe+0x706130): the bits of the last one go, then the marks come, here one of another kind.
    // Would an enemy that looks after it leave this AC out?
    bool unseen(uintptr_t c){
        poke<uint32_t>(c+0xC0000+0x18,0);hand(c,16,0);
        return peek<uint32_t>(c+0xC0000+0x18)&0x800;
    }
    void hand(uintptr_t c,int32_t type,int32_t number){ // through the table of the object, as the game does
        const auto table=peek<uint64_t>(c+0xE0000);const bool stock=table==base()+coopdown::DeathMark::kTable;
        const coopdown::DeathMark::Mark k{type,0,&number,0,1};running=this;
        for(const int e:{coopdown::DeathMark::kSpecial,coopdown::DeathMark::kGeneral}){ // both get every mark: exe+0x7832B0
            const auto f=stock?peek<uint64_t>(table+8*e):reinterpret_cast<const uint64_t*>(uintptr_t(table))[e];
            reinterpret_cast<coopdown::DeathMark::Take>(uintptr_t(f))(reinterpret_cast<void*>(c+0xE0000),&k);
        }
    }
    int motion(uintptr_t c){ // the event module hands the request on once per update
        const auto playing=peek<int32_t>(c+0x50000+downed::off::Action_Motion);
        if(playing>=10000 && playing<=10134) {
            hand(c,728,1);hand(c,728,0);
            hand(c,0,12);
        }
        const auto wanted=peek<int32_t>(c+0x40000+downed::off::Event_Motion);
        if(wanted!=-1){poke(c+0x50000+downed::off::Action_Motion,wanted);poke<int32_t>(c+0x40000+downed::off::Event_Motion,-1);}
        return peek<int32_t>(c+0x50000+downed::off::Action_Motion);
    }
};
}  // namespace
