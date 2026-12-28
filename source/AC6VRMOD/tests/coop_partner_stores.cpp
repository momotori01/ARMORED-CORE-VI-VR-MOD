// The weapon bay of a friend's AC: the parts of coop_partner_stores.hpp alone, and through the packet and the squadron.
#include "coop_squadron.hpp"
#include "coop_fire_game.hpp"

namespace {
using namespace ac6;
struct Fake final : mem::Memory {
    static constexpr uintptr_t image=0x140000000,chr=0x7FF400600000,modules=0x7FF400610000,data=0x7FF400720000,wm=0x7FF400800000;
    mutable std::map<uintptr_t,uint8_t> bytes;
    bool read(uintptr_t address,void* out,size_t size) const noexcept override {
        auto* to=static_cast<uint8_t*>(out);
        for(size_t i=0;i<size;++i){
            auto it=bytes.find(address+i);
            if(it==bytes.end()) return false;
            to[i]=it->second;
        }
        return true;
    }
    bool write(uintptr_t,const void*,size_t) const noexcept override {return false;}   // stores.hpp never writes
    uintptr_t base() const noexcept override {return image;}
    template<class T> void poke(uintptr_t address,const T& value){
        auto* from=reinterpret_cast<const uint8_t*>(&value);
        for(size_t i=0;i<sizeof(T);++i) bytes[address+i]=from[i];
    }
    void code(const mem::Signature& s){for(size_t i=0;i<s.size;++i) bytes[image+s.rva+i]=s.bytes[i];}
    Fake(){
        for(const auto& s:mem::kSignatures) code(s);
        code(coopstores::kSetHp); code(coopstores::kNoDead); code(coopstores::kSlotOf);
        code(coopstores::kBayStep); code(coopstores::kBaySwap);
        poke<uint64_t>(chr+mem::off::Chr_Modules,modules);
        poke<uint64_t>(modules+mem::off::Mod_Data,data);
        poke<uint64_t>(modules+mem::off::Mod_Weapon,wm);
        poke<uint64_t>(modules+coopstores::off::Mod_Barrier,0);
        poke<int32_t>(data+coopstores::off::Data_Hp,8900);
        poke<int32_t>(data+coopstores::off::Data_BaseMaxHp,8900);
        poke<uint8_t>(data+coopstores::off::Data_Flags,0);
        map(0,1,2,3);
    }
    void map(uint8_t a,uint8_t b,uint8_t c,uint8_t d){
        const uint8_t v[4]{a,b,c,d};
        for(int i=0;i<4;++i) poke<uint8_t>(wm+coopstores::off::Weapon_SlotMap+i,v[i]);
    }
};
Fake* g_fake=nullptr;
unsigned g_calls=0;
bool g_works=true;
// The game's swap as far as the bytes go: the hand and its shoulder change places.
void swapLikeGame(uintptr_t wm,uint8_t hand){
    ++g_calls;
    CHECK(wm==Fake::wm && hand<2);
    if(!g_works) return;
    const auto at=wm+coopstores::off::Weapon_SlotMap;
    std::swap(g_fake->bytes[at+hand],g_fake->bytes[at+hand+2]);
}
int run(coopstores::BayFix& f,const Fake& m,const coopstores::Hands& want,int updates){
    int called=0;
    for(int i=0;i<updates;++i) called+=f.step(m,Fake::chr,want,swapLikeGame);
    return called;
}

void parts(){
    using namespace coopstores;
    Fake m; g_fake=&m;
    CHECK(known(m) && bayKnown(m));
    {   // readers
        const auto g=guard(m,Fake::chr);
        CHECK(g && g->ap==8900 && !g->noDead() && !g->heldAtOne() && !g->barrierUp());
        m.poke<int32_t>(Fake::data+off::Data_Hp,1); m.poke<uint8_t>(Fake::data+off::Data_Flags,off::NoDeadBit);
        const auto h=guard(m,Fake::chr);
        CHECK(h && h->heldAtOne() && h->noDead());
        const auto b=bay(m,Fake::chr);
        CHECK(b && b->slot[0]==0 && b->slot[3]==3);
        CHECK((hands(m,Fake::chr)==Hands{{0,1}}));
        CHECK(!guard(m,0) && !bay(m,0));
    }
    {   // the same bytes: never a call
        BayFix f;
        CHECK(run(f,m,Hands{{0,1}},500)==0 && g_calls==0);
    }
    {   // a short difference (the swap motion is still on its way here): no call
        BayFix f;
        CHECK(run(f,m,Hands{{2,1}},BayFix::kSettle)==0 && g_calls==0);
        m.map(2,1,0,3);
        CHECK(run(f,m,Hands{{2,1}},500)==0 && g_calls==0);
        m.map(0,1,2,3);
    }
    {   // a missed swap of the right hand: one call, then the bytes agree and nothing more happens
        BayFix f; g_calls=0;
        CHECK(run(f,m,Hands{{2,1}},BayFix::kSettle+1)==1 && g_calls==1 && f.mark().before==255 && f.mark().after==255);
        CHECK((hands(m,Fake::chr)==Hands{{2,1}}));
        CHECK(run(f,m,Hands{{2,1}},500)==0 && g_calls==1);
        // and back, on both sides in one update
        g_calls=0; m.map(2,3,0,1);
        CHECK(run(f,m,Hands{{0,1}},BayFix::kSettle+1)==1 && g_calls==2);
        CHECK((hands(m,Fake::chr)==Hands{{0,1}}));
    }
    {   // a difference one swap cannot make, or a byte out of range: left alone
        BayFix f; g_calls=0;
        CHECK(run(f,m,Hands{{5,1}},500)==0 && run(f,m,Hands{{0x20,1}},500)==0 && g_calls==0);
    }
    {   // the game refuses (weapon purged, motion busy): two tries, then quiet until the bytes change
        BayFix f; g_calls=0; g_works=false;
        CHECK(run(f,m,Hands{{2,1}},2000)==BayFix::kTries && g_calls==unsigned(BayFix::kTries));
        g_works=true;
        CHECK(run(f,m,Hands{{0,1}},10)==0);
        CHECK(run(f,m,Hands{{2,1}},BayFix::kSettle+1)==1);
        m.map(0,1,2,3);
    }
    {   // another version of the game: no call
        BayFix f; g_calls=0;
        m.bytes[Fake::image+kBayStep.rva]^=0xFF;
        CHECK(!bayKnown(m) && run(f,m,Hands{{2,1}},500)==0 && g_calls==0);
        m.bytes[Fake::image+kBayStep.rva]^=0xFF;
    }
    {   // no weapon module, no function: no call
        BayFix f; g_calls=0;
        CHECK(run(f,m,Hands{{2,1}},10)==0);
        for(int i=0;i<500;++i) CHECK(!f.step(m,Fake::chr,Hands{{2,1}},nullptr));
        CHECK(!f.step(m,0,Hands{{2,1}},swapLikeGame) && g_calls==0);
    }
}
// What the own AC holds goes out, and what a friend holds comes to its AC here.
uint64_t ticks=1000;
uint64_t clockNow(){return ticks;}
bool burst(const mem::Memory&,downed::Burst){return true;}
FireWorld* g_world=nullptr;
unsigned g_swaps=0;
void swapInWorld(uintptr_t wm,uint8_t hand){
    ++g_swaps;
    const auto at=wm+coopstores::off::Weapon_SlotMap;
    const auto a=g_world->peek<uint8_t>(at+hand),b=g_world->peek<uint8_t>(at+hand+2);
    g_world->poke<uint8_t>(at+hand,b);g_world->poke<uint8_t>(at+hand+2,a);
}
void flying(){
    using Two=std::array<uint8_t,2>;using Four=std::array<uint8_t,4>;
    static FireWorld w;static allylock::Board allies;static cp::Squadron s{w,reset,clockNow,burst};
    g_world=&w;
    const auto code=[&](const mem::Signature& c){w.block(w.base()+c.rva,c.size);for(size_t i=0;i<c.size;++i) w.poke<uint8_t>(w.base()+c.rva+i,c.bytes[i]);};
    for(const auto& c:mem::kSignatures) code(c);
    for(const auto& c:{coopstores::kSetHp,coopstores::kNoDead,coopstores::kSlotOf,coopstores::kBayStep,coopstores::kBaySwap}) code(c);
    CHECK(coopstores::bayKnown(w));
    // The weapon module of an AC as large as these bytes need it.
    const auto bay=[&](uintptr_t c,Four slots){
        if(!w.Game::at(c+0x90000,8)) w.block(c+0x90000,0x9100);
        w.poke<uint64_t>(c+0x10000+mem::off::Mod_Weapon,c+0x90000);w.poke(c+0x90000+coopstores::off::Weapon_SlotMap,slots);
    };
    s.arms(1,allies,glance,w.tables);s.onGameThread();s.swaps(swapInWorld);
    const std::array<cp::Squadron::Pilot,1> pilot{{{22,mine}}};CHECK(s.begin(pilot));
    int32_t ap=9000;Two holds{255,255},sent{77,77};unsigned known=0;cp::Recorder other;
    const auto run=[&](uint64_t ms){
        for(const auto end=ticks+ms;ticks<end;){
            ticks+=11;s.step(true,1,9100);s.work();w.update();
            for(;known<w.count;++known){const auto c=Game::first+known*0x100000ull;w.ac(c,5,cp::rva::AiControllerVt);w.fit(c);w.poke<int32_t>(c+0x20000+revive::off::Data_MaxHp,9000);}
            if(const auto c=s.character(22)) w.think(c);
            if(const auto b=s.packet()) if(const auto p=cp::motion::decode(*b)) sent=p->place.hands;
            other.add(uint32_t(ticks),{});
            cp::Place p{};p.at={60,5,50};p.ap=ap;p.full=9000;p.mission=9100;p.hands=holds;
            if(const auto b=other.packet(p)) CHECK(s.hear(22,*b));
        }
    };
    run(9000);
    const auto c=s.character(22);CHECK(c);
    CHECK((sent==Two{255,255}));                               // a module that is not there or does not hold together
    bay(World::me,{0,1,2,3});run(200);CHECK((sent==Two{0,1}));
    bay(World::me,{2,1,0,3});run(200);CHECK((sent==Two{2,1}));
    bay(World::me,{2,1,0,40});run(200);CHECK((sent==Two{255,255}));
    const auto is=[&]{return w.peek<Four>(c+0x90000+coopstores::off::Weapon_SlotMap);};
    bay(c,{0,1,2,3});w.poke<uint8_t>(c+0x90000+coopstores::off::Weapon_Swapping,1);run(1500);CHECK(!g_swaps);                 // the friend has not told
    holds={0,1};run(1500);CHECK(!g_swaps);                      // the same
    holds={2,1};run(300);CHECK(!g_swaps);run(1000);             // missed: only after a while, once
    CHECK(g_swaps==1 && s.swapped().first==1 && s.swapped().second==0x0101 && (is()==Four{2,1,0,3}));run(3000);CHECK(g_swaps==1);
    ap=0;holds={0,1};run(3000);CHECK(g_swaps==1);               // a wreck holds what it held
    // Restarted, it lies there for Rest::kLies more and holds what it held; it changes them a while after it stands.
    const auto lying=uint64_t(coopdown::Rest::kLies*1000);
    ap=4500;run(lying-100);CHECK(g_swaps==1 && (is()==Four{2,1,0,3}));run(1600);CHECK(g_swaps==2 && (is()==Four{0,1,2,3}));
    s.swaps(nullptr);holds={0,3};run(3000);CHECK(g_swaps==2);   // switched off
    s.swaps(swapInWorld);run(1500);CHECK(g_swaps==3 && (is()==Four{0,3,2,1}));
    holds={0,9};run(3000);CHECK(g_swaps==3);                    // a weapon that is not on that side
    s.end();
}
}  // namespace
int main(){
    parts();
    flying();
    std::puts("stores: the bay of a friend, alone and through the squadron ok");
    return 0;
}
