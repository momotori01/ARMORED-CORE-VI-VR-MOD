// The way out of the garage (coop_sortie_native.hpp) against a stand-in for the game's code bytes and GameMan.
#include "coop_sortie_native.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"sortie line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
using namespace ac6;
using namespace ac6::coopsortie;
struct Game : mem::Memory {
    static constexpr uintptr_t image=0x140000000,man=0x7FF400000000;
    mutable std::map<uintptr_t,std::vector<uint8_t>> blocks;
    uint8_t* at(uintptr_t a,size_t n) const {
        auto i=blocks.upper_bound(a);
        if(i==blocks.begin()) return nullptr;
        --i;
        return a+n<=i->first+i->second.size()?i->second.data()+(a-i->first):nullptr;
    }
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {const auto* p=at(a,n);if(p) std::memcpy(out,p,n);return p!=nullptr;}
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {auto* p=at(a,n);if(p) std::memcpy(p,in,n);return p!=nullptr;}
    uintptr_t base() const noexcept override {return image;}
    void code(uint32_t rva,std::vector<uint8_t> b){blocks[image+rva]=std::move(b);}
    template<class T> void poke(uintptr_t a,T v) const {CHECK(write(a,&v,sizeof(v)));}
    Game(){
        for(const auto& s:mem::kSignatures) code(s.rva,{s.bytes.begin(),s.bytes.begin()+s.size});
        code(coopsortie::rva::Confirmed,{0x48,0x83,0xEC,0x58,0x48,0x8B,0x05,0x65,0x44,0x05,0x04,0x48,0x33,0xC4,0x48,0x89,0x44,0x24,0x40,
            0x8B,0x09,0x48,0x8D,0x54,0x24,0x30,0x33,0xC0,0x45,0x33,0xC0,0x48,0x89,0x44,0x24,0x20,0x83,0xC8,0xFF,0xF2,0x0F,0x10,0x44,0x24,0x20,
            0x66,0x89,0x44,0x24,0x28,0x8B,0x44,0x24,0x28,0x89,0x44,0x24,0x38,0xF2,0x0F,0x11,0x44,0x24,0x30,0xE8,0x9B,0x9C,0xDB,0xFF});
        code(coopsortie::rva::Prepared,{0x40,0x53,0x48,0x83,0xEC,0x20,0x48,0x8B,0xD9,0x8B,0x49,0x08,0xE8,0xEF,0x9D,0xE3,0xFF,0x33,0xC9,0xE8,0x58,0x9C,0xE3,0xFF,
            0x80,0x7B,0x0C,0x01,0x0F,0x94,0xC1,0xE8,0xCC,0x98,0xE3,0xFF,0x0F,0xB6,0x4B,0x0D,0x48,0x83,0xC4,0x20,0x5B,0xE9,0xBE,0x97,0xE3,0xFF});
        code(coopsortie::rva::Current,{0x48,0x8B,0x05,0xE9,0x35,0x28,0x04,0x89,0x48,0x1C,0xC3});
        blocks[image+coopsortie::rva::GameMan]=std::vector<uint8_t>(8);blocks[man]=std::vector<uint8_t>(0x1000);
        poke<int32_t>(man+coopsortie::off::Game_Mission,9001);
        poke<uint64_t>(image+coopsortie::rva::GameMan,man);poke<int32_t>(man+coopsortie::off::Game_Request,-1);
    }
};
Game* game;
int calls,prepares;
bool deaf;
Choice last;
void prepared(Choice* c){++prepares;last=*c;game->poke<int32_t>(Game::man+0x1C,c->mission);game->poke<uint8_t>(Game::man+0x20,0);game->poke<uint8_t>(Game::man+0xEBE,c->other==1);game->poke<uint8_t>(Game::man+0xEBF,c->replay);}
void confirmed(const int32_t* mission){++calls;CHECK(prepares==calls && last.mission==*mission);if(!deaf) game->poke<int32_t>(Game::man+coopsortie::off::Game_Request,*mission);}
struct Run {
    Game g;
    Trip trip{{&prepared,&confirmed}};
    uint64_t ms=1000;
    Run(){game=&g;calls=prepares=0;deaf=false;last={};stand(true,1000);}
    void stand(std::optional<bool> garage,int for_){for(;for_>0;for_-=10){ms+=10;trip.watch(garage,ms);}}
    int32_t mission() const {int32_t v{};CHECK(g.read(Game::man+coopsortie::off::Game_Mission,&v,4));return v;}
    void request(int32_t v){g.poke<int32_t>(Game::man+coopsortie::off::Game_Request,v);}
};
}
int main(){
    {   // Only the game this was written for.
        Game g;
        const auto start=gameStart(g);
        CHECK(start && start.yes==reinterpret_cast<Confirmed>(Game::image+coopsortie::rva::Confirmed) && start.prepare==reinterpret_cast<Prepared>(Game::image+coopsortie::rva::Prepared));
        for(const uint32_t at:{0u,0x14u,0x41u}){Game other;*other.at(Game::image+coopsortie::rva::Confirmed+at,1)^=1;CHECK(!gameStart(other));}
        for(const uint32_t at:{0u,0xDu,0x1Au,0x27u}){Game other;*other.at(Game::image+coopsortie::rva::Prepared+at,1)^=1;CHECK(!gameStart(other));}
        {Game other;*other.at(Game::image+coopsortie::rva::Current+9,1)^=4;CHECK(!gameStart(other));}
        Trip none(Start{});
        for(uint64_t ms=0;ms<2000;ms+=10) none.watch(true,ms);
        CHECK(none.where()==Where::Garage && !none.ask(9100) && none.where()==Where::Garage);
        CHECK((none.tell()==Trip::Told{0,0,-1,-1,true}));
    }
    {   // Out and back.
        Run r;
        CHECK(r.trip.where()==Where::Garage);
        r.trip.work(r.g);
        CHECK(!calls && !r.trip.ask(0) && r.trip.ask(9100) && !r.trip.ask(9100) && r.trip.where()==Where::Asked && !calls);
        CHECK((r.trip.tell()==Trip::Told{1,9100,-1,-1,true}));        // the second time it was asked for on the way
        r.trip.work(r.g);r.trip.work(r.g);
        CHECK((r.trip.tell()==Trip::Told{1,9100,1,-1,true}));
        CHECK(calls==1 && r.trip.where()==Where::Away && !r.trip.ask(9100) && r.mission()==9100 && !last.replay && !last.other);
        r.stand(true,1500);                    // the menu fades out: still the garage, but on the way
        CHECK(r.trip.where()==Where::Away);
        r.request(-1);r.stand(false,60000);
        CHECK(r.trip.where()==Where::Away && !r.trip.ask(9100));
        r.stand({},5000);r.stand(true,200);    // not sure yet
        CHECK(r.trip.where()==Where::Away);
        r.stand(true,200);
        CHECK(r.trip.where()==Where::Garage && r.trip.ask(7970));
        r.trip.work(r.g);CHECK(calls==2 && r.trip.where()==Where::Away);
    }
    {   // One odd reading on the way out does not count as gone and back.
        Run r;
        CHECK(r.trip.ask(7970));r.trip.work(r.g);
        r.stand(false,50);r.stand(true,1000);
        CHECK(r.trip.where()==Where::Away);
        r.stand(true,30000);                   // never left: the garage has it again
        CHECK(r.trip.where()==Where::Garage);
    }
    {   // A sortie of the player's own is on its way, or the game does not take it.
        Run r;
        r.request(7920);CHECK(r.trip.ask(7970));r.trip.work(r.g);
        CHECK(!calls && !prepares && r.trip.where()==Where::Garage && r.mission()==9001);
        CHECK((r.trip.tell()==Trip::Told{1,7970,2,7920,false}));
        const auto byte=[&](uint32_t at){uint8_t v{};CHECK(r.g.read(Game::man+at,&v,1));return v;};
        r.g.poke<uint8_t>(Game::man+0x20,1);r.g.poke<uint8_t>(Game::man+0xEBE,1);
        r.request(-1);deaf=true;CHECK(r.trip.ask(7970));r.trip.work(r.g);
        CHECK(calls==1 && last.replay && r.trip.where()==Where::Garage && r.mission()==9001 && byte(0x20)==1 && byte(0xEBE)==1 && !byte(0xEBF));   // as before: it is still the garage
        r.g.blocks.erase(Game::image+coopsortie::rva::GameMan);CHECK(r.trip.ask(7970));r.trip.work(r.g);
        CHECK(calls==1 && r.trip.where()==Where::Garage);
        CHECK((r.trip.tell()==Trip::Told{3,7970,3,-2,false}));
    }
    {   // The AC does not stand there to do it: given up, and not done later.
        Run r;
        CHECK(r.trip.ask(7970));r.stand(true,2900);CHECK(r.trip.where()==Where::Asked);
        r.stand(true,200);CHECK(r.trip.where()==Where::Garage);
        r.trip.work(r.g);CHECK(!calls);
    }
    {   // Not in the garage.
        Run r;
        r.stand(false,1000);CHECK(r.trip.where()==Where::Away && !r.trip.ask(7970));
    }
    {   // What the save says about its missions.
        Game g;
        const uintptr_t table=0x7FF410000000,rows=0x7FF420000000;
        CHECK(!Marks::read(g));                // not there yet
        g.blocks[Game::image+Marks::kTable]=std::vector<uint8_t>(8);CHECK(!Marks::read(g));
        g.blocks[table]=std::vector<uint8_t>(12);g.blocks[rows]=std::vector<uint8_t>(40);
        g.poke<uint64_t>(Game::image+Marks::kTable,table);CHECK(!Marks::read(g));
        g.poke<uint64_t>(table,rows);g.poke<uint32_t>(table+8,5);
        const Marks::Row is[5]{{3,{},7920},{1,{},7970},{0,{},8000},{1,{},0},{5,{},7980}};   // the fourth row is an empty one; the last is open and shut by the story
        CHECK(g.write(rows,is,sizeof(is)));
        const auto m=Marks::read(g);
        CHECK(m && m->rows.size()==5 && m->has(7920,Marks::kOpen) && m->has(7920,Marks::kDone) && m->has(7970,Marks::kOpen) && !m->has(7970,Marks::kDone));
        CHECK(!m->has(8000,Marks::kOpen) && !m->has(8010,Marks::kOpen) && m->count(Marks::kOpen)==3 && m->next(7970) && !m->next(7920) && !m->next(7980) && !m->next(8000) && m->count(Marks::kDone)==1);
        // The own story: only an open mission that is not done. The rest, and an unknown save, as a replay.
        CHECK(!asReplay(m,7970) && asReplay(m,7920) && asReplay(m,8000) && asReplay(m,8010) && asReplay(m,7980) && asReplay({},7970) && !asReplay({},kAcTest) && !asReplay(m,kAcTest));
        Run r;for(const auto& [a,b]:g.blocks) if(a==table || a==rows || a==Game::image+Marks::kTable) r.g.blocks[a]=b;
        CHECK(r.trip.ask(7920));r.trip.work(r.g);CHECK(last.mission==7920 && last.replay==1 && !last.other && reinterpret_cast<const uint8_t*>(&last)[0xD]==1);
        r.request(-1);r.stand(false,1000);r.stand(true,1000);CHECK(r.trip.ask(7970));r.trip.work(r.g);CHECK(calls==2 && last.mission==7970 && !last.replay);
        for(const uint32_t n:{0u,6u,5000u}){g.poke<uint32_t>(table+8,n);CHECK(!Marks::read(g));}   // nothing, more than there is, nonsense
    }
    std::puts("sortie: the game's own call, once, only from the garage, out and back ok");
}
