// AP restore and the NoDead hold of coop_revive_memory.hpp on a fake address
// space. Nothing here touches a process.
#include "coop_revive_memory.hpp"
#include <cstdio>
#include <cstdlib>
#include <map>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"revive line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
using namespace ac6;
struct Fake final : mem::Memory {
    static constexpr uintptr_t chr=0x7FF400600000,modules=0x7FF400610000,data=0x7FF400720000;
    mutable std::map<uintptr_t,uint8_t> bytes;
    mutable unsigned writes=0;
    bool readOnly=false;
    bool read(uintptr_t address,void* out,size_t size) const noexcept override {
        auto* to=static_cast<uint8_t*>(out);
        for(size_t i=0;i<size;++i){
            auto it=bytes.find(address+i);
            if(it==bytes.end()) return false;
            to[i]=it->second;
        }
        return true;
    }
    bool write(uintptr_t address,const void* in,size_t size) const noexcept override {
        if(readOnly) return false;
        for(size_t i=0;i<size;++i) if(!bytes.count(address+i)) return false;
        auto* from=static_cast<const uint8_t*>(in);
        for(size_t i=0;i<size;++i) bytes[address+i]=from[i];
        ++writes;
        return true;
    }
    uintptr_t base() const noexcept override {return 0x140000000;}
    template<class T> void poke(uintptr_t address,const T& value){
        auto* from=reinterpret_cast<const uint8_t*>(&value);
        for(size_t i=0;i<sizeof(T);++i) bytes[address+i]=from[i];
    }
    template<class T> T peek(uintptr_t address) const {
        T v{};
        auto* to=reinterpret_cast<uint8_t*>(&v);
        for(size_t i=0;i<sizeof(T);++i) to[i]=bytes.at(address+i);
        return v;
    }
    Fake(int ap,int max,uint8_t flags=0x40){
        poke<uint64_t>(chr+mem::off::Chr_Modules,modules);
        poke<uint64_t>(modules+mem::off::Mod_Data,data);
        poke<int32_t>(data+revive::off::Data_Hp,ap);
        poke<int32_t>(data+revive::off::Data_BaseMaxHp,max);
        poke<int32_t>(data+revive::off::Data_MaxHp,max);
        poke<uint8_t>(data+revive::off::Data_Flags,flags);
    }
    int ap() const {return peek<int32_t>(data+revive::off::Data_Hp);}
    uint8_t flags() const {return peek<uint8_t>(data+revive::off::Data_Flags);}
};

void restore(){
    using R=revive::Restore::Result;
    static_assert(revive::halfOf(8900)==4450 && revive::halfOf(8901)==4451 && revive::halfOf(1)==1 &&
                  revive::halfOf(0)==0);
    Fake f(0,8900);
    revive::Restore r;
    CHECK(r.apply(f,Fake::chr)==R::Idle && f.writes==0); // nothing requested
    r.request(1);
    CHECK(r.pending()==1);
    CHECK(r.apply(f,Fake::chr)==R::Written && f.ap()==4450 && f.writes==1);
    CHECK(r.apply(f,Fake::chr)==R::Idle && f.writes==1); // once per restart
    r.request(1);
    CHECK(r.apply(f,Fake::chr)==R::Idle); // duplicate of the same shutdown
    // Second shutdown: AP was already raised (a kit, or the game): never lower.
    f.poke<int32_t>(Fake::data+revive::off::Data_Hp,6000);
    r.request(2);
    CHECK(r.apply(f,Fake::chr)==R::Kept && f.ap()==6000 && f.writes==1);
    // A stale lower number after a newer one is ignored.
    r.request(1);
    CHECK(!r.pending());
    // Unreadable / implausible / unwritable: wait, do not write, keep pending.
    f.poke<int32_t>(Fake::data+revive::off::Data_Hp,0);
    r.request(3);
    CHECK(r.apply(f,0)==R::Waiting && r.pending()==3);
    f.poke<int32_t>(Fake::data+revive::off::Data_MaxHp,0);
    CHECK(r.apply(f,Fake::chr)==R::Waiting && f.ap()==0);
    f.poke<int32_t>(Fake::data+revive::off::Data_MaxHp,-5);
    CHECK(r.apply(f,Fake::chr)==R::Waiting);
    f.poke<int32_t>(Fake::data+revive::off::Data_MaxHp,8900);
    f.poke<int32_t>(Fake::data+revive::off::Data_Hp,9000); // above max
    CHECK(r.apply(f,Fake::chr)==R::Waiting && f.ap()==9000);
    f.poke<int32_t>(Fake::data+revive::off::Data_Hp,-100); // overkill below zero is plausible
    f.readOnly=true;
    CHECK(r.apply(f,Fake::chr)==R::Waiting && f.ap()==-100);
    f.readOnly=false;
    CHECK(r.apply(f,Fake::chr)==R::Written && f.ap()==4450 && !r.pending());
    // A misaligned or missing module table is not followed.
    Fake bad(0,8900);
    bad.poke<uint64_t>(Fake::chr+mem::off::Chr_Modules,Fake::modules+3);
    revive::Restore q;
    q.request(1);
    CHECK(q.apply(bad,Fake::chr)==R::Waiting && bad.writes==0);
    q.reset();
    CHECK(!q.pending() && q.apply(bad,Fake::chr)==R::Idle);
    std::puts("PASS AP restore: half of max once per restart, never lowered, waits on bad state");
}

void survive(){
    // Not verified on 1.09: never written.
    {
        Fake f(100,8900);
        revive::Survive s;
        CHECK(!s.hold(f,Fake::chr,true) && f.writes==0 && f.flags()==0x40);
    }
    // Verified: set while coop runs, put back after.
    {
        Fake f(100,8900);
        revive::Survive s;
        CHECK(s.hold(f,Fake::chr,true,true) && f.flags()==0x41 && s.held());
        CHECK(s.hold(f,Fake::chr,true,true) && f.writes==1);
        f.poke<uint8_t>(Fake::data+revive::off::Data_Flags,0x40); // the game cleared it
        CHECK(s.hold(f,Fake::chr,true,true) && f.flags()==0x41 && f.writes==2);
        CHECK(!s.hold(f,Fake::chr,false,true) && f.flags()==0x40 && !s.held());
        CHECK(!s.hold(f,Fake::chr,false,true) && f.writes==3);
    }
    // Already set by someone else: held, never cleared by us.
    {
        Fake f(100,8900,0x41);
        revive::Survive s;
        CHECK(s.hold(f,Fake::chr,true,true) && f.writes==0);
        s.release(f);
        CHECK(f.flags()==0x41 && f.writes==0);
    }
    // The local AC changed (new data module): the old one is released first.
    {
        Fake f(100,8900);
        revive::Survive s;
        CHECK(s.hold(f,Fake::chr,true,true));
        constexpr uintptr_t other=0x7FF400800000;
        f.poke<uint64_t>(Fake::modules+mem::off::Mod_Data,other);
        f.poke<uint8_t>(other+revive::off::Data_Flags,0);
        CHECK(!s.hold(f,Fake::chr,true,true) && f.flags()==0x40);
        CHECK(s.hold(f,Fake::chr,true,true) && f.peek<uint8_t>(other+revive::off::Data_Flags)==1);
        s.release(f);
        CHECK(f.peek<uint8_t>(other+revive::off::Data_Flags)==0);
    }
    std::puts("PASS NoDead hold: off until verified, set during coop only, restores only its own bit");
}
} // namespace

int main(){
    restore();
    survive();
}
